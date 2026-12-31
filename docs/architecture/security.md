---
id: arch-security
title: Enterprise security
status: current
updated: 2026-12-22
related: [ADR-0003, ADR-0009, ADR-0021, ADR-0023, ADR-0025, ADR-0026, INV-07, INV-08, INV-09]
---

# Security

Premise: **ACP permission is cooperative**. The agent may be in "approve everything" mode or use internal tools that ask for nothing. That is why the boundary is the kernel (INV-08).

## 1. Layers

| Layer | Guarantees | Can the agent bypass it? | Phase |
|---|---|---|---|
| Policies + ACP approval | Intent, UX, record | **Yes** | F1 |
| Mediation (`fs/*`, `terminal/*`, hub tools) | Path, command and tool checked in `zabotd` | Only with its own tools; then the lower layers hold | F1 |
| Sandbox: bwrap (mount/pid/ipc/uts namespaces), Landlock, seccomp, `no_new_privs`, `--new-session` | What is visible and writable; syscalls | No (kernel) | F1 (Landlock), F2 (bwrap) |
| Network: netns + proxy with allowlist | Reachable hosts | No; whatever bypasses the proxy fails closed | F2 |
| cgroup (systemd scope per task) | CPU, memory, PIDs; killing the whole tree | No | F1 |
| Identity: token per principal, `depth ≤ 3`, revocation at the end | Scope of the hub tools | No | F1 |

## 2. Sandbox profile per task (`zabot-sandbox`)

| Resource | Access |
|---|---|
| `/usr`, `/lib*`, agent runtimes | Read-only |
| `/etc` | Selective: certificates, `resolv.conf`, `passwd`/`group`, `localtime` |
| Folder that `/etc/resolv.conf` links to | Read-only, when the task has network: Codex reads the name servers by itself |
| Task worktree | Read and write |
| The repository's common `.git` | Read and write (objects and refs are needed), with `config` and `hooks` remounted **read-only** on top. `zabotd` rejects refs changed outside `refs/heads/zabot/*` and `refs/zabot/*` |
| Agent account directory (`CLAUDE_CONFIG_DIR`, `CODEX_HOME`…) | Read and write, only the task's account |
| Toolchain caches (`~/.cache/pnpm`, `~/.cargo/registry`, `~/.m2`…) | Read and write, per policy |
| `~/.gitconfig` | Read-only |
| `~/.ssh`, `~/.gnupg`, other repositories, Zabot data directory | **Invisible** |
| `/tmp` | Private tmpfs |
| Network | `open` (default in the MVP), `restricted` (netns + proxy) or `offline` |

- **Restricted network:** an HTTP CONNECT proxy in `zabotd` on a Unix socket mounted into the sandbox, with local forwarding on `127.0.0.1:3128` inside the netns and `HTTPS_PROXY` in the environment. Whatever bypasses the proxy fails closed. Landlock ABI ≥ 4 restricts TCP ports, not hosts; hence the proxy.
- **Gotchas:**
  - Ubuntu 24.04+ restricts unprivileged user namespaces, so the package installs an AppArmor profile with `userns` for `zabot-sandbox`;
  - the agents' own sandboxes (Claude Code uses bubblewrap; Codex uses Landlock/seccomp) may fail when nested. With the Zabot sandbox active, turn off the agent's sandbox or allow nested userns, validating it in the test matrix.

## 3. Policy engine (`PolicyEngine`)

**Actions:**
- `fs.read`, `fs.write` (path glob)
- `exec` (command pattern, e.g. `git *`, `rm -rf *`)
- `net.connect` (host)
- `mcp.call:<server>/<tool>`
- `git.push`, `git.merge`, `pr.create`, `pr.merge` (denied by default)
- `secret.use:<name>`, `channel.send:<platform>`, `browser.navigate`

**Precedence (at the same level, `deny` wins):**
1. Managed policy `/etc/zabot-orq/policy.d/*.toml`, from the administrator, with `[locks]` that the user cannot override.
2. Project: `.zabot/policy.toml`, reviewed in the repository.
3. Agent: `bot.permissions` (existing contract in `PermissionsPage`).
4. Session: answers given during the run.

**ACP answers → rules:**

| ACP option | Effect |
|---|---|
| `allow_once` | No rule; records `po_approvals` |
| `allow_always` | `allow` rule scoped to `workspace` (project). A global `always` only if the user explicitly chooses it |
| `reject_once` | Denies this request |
| `reject_always` | `deny` rule |

- **Tool pinning:** if the definition of an MCP tool changes (hash ≠ `po_tool_definitions.approved_sha256`), it requires a new approval.
- **Remote approval** (WhatsApp/Telegram/Discord): by default only low-risk actions; `git.push`, `pr.merge` and `secret.use` require the app.

### 3.1 Connector gate (ADR-0021)

Every connector call of a chat agent passes `ConnectorGate` (`src/core/policy/ConnectorGate.h`) before it reaches the app:

| The connector's manifest says | Bot approves by itself (`auto`) | Bot asks (`ask`) | Bot refuses (`deny`) |
|---|---|---|---|
| `allow` | runs | runs | runs |
| `ask` | runs | card | refused |
| `ask_always`, unknown mode or no rule | card | card | refused |
| `deny` | refused | refused | refused |

- **Read-only access** refuses every tool that writes, and every tool the manifest does not know.
- `deny` wins over `ask_always`, which wins over the rest, wherever they are in the list.
- **The card** shows the full arguments. Characters that hide or reorder text appear as `[U+202E]`.
- **One approval, one execution.** Nothing is remembered. An identical pending request does not open a second card.
- After 45 s the agent is told to end its turn; the card stays, up to the bot's approval deadline, and the result arrives as
  a new message. Stopping the turn withdraws the request. Access and connection are checked again on approval.
- **Agents never receive a connector server or its credentials** (ADR-0009): they get the `hub`, with a token per conversation.
- **Zabot does not serve its own data over ACP.** `fs/read_text_file` and `fs/write_text_file` refuse the data directory
  (connector secrets and access, approval settings, other agents), except the agent's own folder and account.
- **Known limit:** the chat's agents run as the user and without a sandbox. One that has a shell can read
  `connectors/secrets.json` and call the app by itself. The gate stops the tools Zabot offers, not that path; closing it is
  part of SM-1 in [`docs/plan/social-media.md`](../plan/social-media.md).

### 3.2 GitHub in dev mode (ADR-0025)

| Request | Decision |
|---|---|
| Read in the project's repository | runs |
| Write in the project's repository | card, or runs when the owner chose "Sempre neste repositório" |
| Anything in another repository | card, reads included |
| Merge, deletion, repository creation, unknown command or tool | card, always |
| Credentials, settings, or files of the computer (`gh auth`, `gh config`, `clone`, `--body-file x`) | refused |

- **The token never leaves the core.** It is read from `gh` before each use and goes in the environment of one `git` or `gh`
  process, or in the header of one request. The session has no GitHub credential, and `git push` from it fails.
- The commit of a delivery is built, pushed and checked by the core, outside the sandbox and with hooks turned off.

### 3.3 Folders and logins in dev mode (ADR-0023, ADR-0026)

- In the project folder the sandbox shows `.git` with `config` and `hooks` read-only. Without the policy rule given when the
  project is added, the folder is read-only and the work goes to a temporary copy.
- Zabot's data directory is invisible to the agents, except the session's copy, the build caches and the account in use.
- A space of the `home` kind has its own home folder, D-Bus and keyring. The key of that keyring stays in `SecretVault`.
- Over ACP, chat agents are refused every file of Zabot's data directories, the one of 0.6.x included, except their own.
- **Known limit:** build caches are shared by the projects, so a malicious task could leave something there for another one.
  `Limpar caches` empties them.

Managed policy example:

```toml
# /etc/zabot-orq/policy.d/10-company.toml
[[rule]]
effect = "deny"
action = "net.connect"
target = "*"
except = ["api.anthropic.com", "*.openai.com", "github.com", "*.github.com"]

[[rule]]
effect = "ask"
action = "git.push"
target = "refs/heads/main"

[locks]
"sandbox.network"  = "restricted"
"telemetry"    = "off"
"agents.allowed" = ["claude-code", "codex", "opencode"]
```

## 4. Credential vault (`SecretVault`)

| Backend | When |
|---|---|
| Secret Service (libsecret: GNOME Keyring, KWallet, KeePassXC) | Desktop (default) |
| `systemd-creds` | Devbox or headless server |
| 0600 file | Only with explicit opt-in; this is the current behavior of `connectors/secrets.json` |

- **One-time migration (F2):** `connectors/secrets.json` → vault, then secure deletion of the file.
- **Just-in-time injection:** the agent process's env or an MCP header. Never in the worktree.
- **Redaction** in logs, transcripts and events: known values + high-entropy patterns.
- **The agents' own credentials** stay in the account directories that the CLIs manage; the sandbox exposes only the task's account.

## 5. Audit

- `ev_events` is insert-only and gains `prev_hash`/`hash` (SHA-256 chain over canonical JSON, `events` module v5).
- `zabotctl audit verify` checks the chain. Export to JSONL, journald/syslog and OTLP (F3: SIEM).
- **Records:**
  - who: principal or user;
  - what: action and target;
  - decision: rule or person (`po_approvals.decided_by_rule_id`);
  - effects: checkpoint diffs, commands via `terminal/*`, proxy log;
  - cost: `te_task_usage`.

## 6. On-prem and offline (F3)

- Allowlist of vendors and endpoints (e.g. only corporate endpoints or local models).
- Local models (Ollama, LM Studio, already detected in `Runtimes`) through native agents that accept a local provider (e.g. OpenCode). It is still a native agent (INV-01).
- Internal APT/RPM mirrors, telemetry locked off, corporate proxy and CA (`HTTPS_PROXY` + system CA).
- Retention: purge of transcripts and blobs after N days, per policy.
