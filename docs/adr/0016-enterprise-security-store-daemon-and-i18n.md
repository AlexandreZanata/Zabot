---
id: ADR-0016
title: Enterprise security, transactional SQLite store, zabotd daemon, and PT/EN i18n
status: accepted
date: 2026-12-20
related: [ADR-0001, ADR-0002, ADR-0003, ADR-0006, ADR-0007, ADR-0009, ADR-0011, ADR-0015, INV-04, INV-05, INV-06, INV-07, INV-08, INV-09, INV-11, INV-12, INV-13, INV-14, INV-15]
supersedes: null
---

# ADR-0016 — Enterprise security, transactional SQLite store, `zabotd` daemon, and PT/EN i18n

> Amends ADR-0011 (product messages gain PT-BR and EN runtime i18n; documentation, code identifiers, comments,
> events, and tables remain English). Delivers the kernel sandbox, layered policy engine, secret vault +
> redaction, immutable audit hash chain, SQLite single-writer store, `CoreApi` / ultra-light `ClientStore`,
> and headless `zabotd` daemon ahead of the full QML monolith extraction, leaving SCM/PR/CI, EXT-1/EXT-2 UI
> screens, packaging installers, and enterprise F3 extras as planned.

## Context
- After ADR-0015, Zabot has a working dynamic multi-AI graph orchestrator (`zabotorch`) and single-agent ACP
  facade (`zabotctl acp`).
- The product owner requested implementing **strictly** two pillars end to end (leaving everything else as
  planned), plus **PT/EN i18n** and an **ultra-lightweight client** designed for indefinite multi-day
  continuous workflows:
  1. **Kernel security, policy, and audit:** complete `zabot-sandbox` (Landlock, seccomp, `no_new_privs`,
     cgroups/systemd scope, netns + HTTP CONNECT allowlist proxy), full ACP mediation (`terminal/*` and
     policy-gated `fs/*`), real layered `PolicyEngine` (`managed > project > agent > session`, `po_rules`,
     `git.push`/`pr.merge` gates, MCP tool hash pinning), `SecretVault` (Secret Service via `secret-tool`,
     `systemd-creds`, explicit opt-in file, migration from `connectors/secrets.json`, automatic redaction),
     and immutable SHA-256 audit hash chain (`ev_events`, `zabotctl audit verify`, retention/purge, JSONL,
     journald, and OTLP export).
  2. **Production reliability (`F0` -> `F2`):** transactional SQLite store with FTS5 (`StoreWriter` single
     writer, outbox, backup, expand/contract per-module migrations, `zabotctl import-legacy` read-only),
     `CoreApi` boundary + `InProcessCore` + `RemoteCore` + bounded `ClientStore`, and `zabotd` daemon under
     `systemd --user` (`core.sock` with `SO_PEERCRED`, `Type=notify` + watchdog, suspend inhibition, `seq`
     reconnection, draining/rollback).
- On the current build host, Qt 6.8.3 provides `qtbase` only (`Qt6Qml` / `Qt6WebEngineQuick` are absent).
  Therefore, all new core/security/store/daemon/client code compiles strictly with `Qt6::Core` (plus
  `sqlite3`, `libcrypto`, and optional `libsystemd`) under `-Wall -Wextra -Wpedantic -Werror`. The 140 QML
  files remain frozen (`INV-02`).

## Decision
1. **PT/EN i18n (`src/core/i18n/Translator.*`):**
   - Amends ADR-0011 item 2: user-facing CLI, daemon, sandbox, policy, audit, store, and vault messages
     support both **PT-BR** (`pt`, default for compatibility) and **EN** (`en`).
   - Selected via `--lang pt|en`, `ZABOT_LANG`, `LC_ALL`/`LANG`, or `core/hello` / `core/set_lang`.
   - Repository documentation, code identifiers, code comments, commit messages, events, and tables stay in
     English.
2. **Kernel sandbox (`src/tools/zabot-sandbox/`, `src/core/sandbox/`):**
   - `zabot-sandbox` applies `PR_SET_NO_NEW_PRIVS`, Landlock filesystem rules (ABI >= 1 detected at runtime),
     and a BPF seccomp filter blocking high-risk syscalls (`ptrace`, `bpf`, `kexec_load`, `mount`, `umount2`,
     `reboot`, `init_module`, `finit_module`, `swapon`, `swapoff`, `perf_event_open`, `add_key`, `keyctl`,
     `request_key`, `userfaultfd`), then `execvp`s the target.
   - `NetProxy`: non-blocking POSIX + `QSocketNotifier` HTTP CONNECT allowlist proxy (fail-closed for hosts
     outside `allow_hosts`), wired for `restricted` network mode.
   - `SystemdScope`: runs tasks in transient `zabot-tasks.slice` scopes via `systemd-run --user --scope`
     with `MemoryMax`, `CPUWeight`, and `TasksMax`, falling back gracefully when no systemd user bus exists
     (P-09).
   - Integrated into `SandboxPolicy` alongside `bwrap`.
3. **Full ACP mediation (`src/core/acp/AcpTerminalHost.*`, `src/core/AcpClient.*`):**
   - Adds mediated `terminal/create`, `terminal/output`, `terminal/wait_for_exit`, `terminal/kill`, and
     `terminal/release`, running commands inside `zabot-sandbox` after `PolicyEngine::evaluate("exec", ...)`.
   - Mediated `fs/read_text_file` and `fs/write_text_file` enforce root confinement **and**
     `PolicyEngine::evaluate("fs.read" / "fs.write", ...)`.
   - `terminal` capability defaults to `false` for backward compatibility and becomes `true` automatically
     when a `AcpTerminalHost` is attached (`enableMediatedTerminal()`).
4. **Layered `PolicyEngine` (`src/core/policy/PolicyEngine.*`):**
   - Precedence: `managed` (`/etc/zabot-orq/policy.d/*.toml`, including `[locks]`) > `project`
     (`.zabot/policy.toml`) > `agent` > `session`. At the same precedence level, `deny` wins.
   - Default guardrails: `git.push` and `pr.merge` return `ask` (never auto-allowed).
   - Persists rules (`po_rules`), approval decisions (`po_approvals`), and MCP tool hash pins
     (`po_tool_definitions.approved_sha256`).
   - Wired into `ApprovalsViewModel::reloadRules()`/`removeRule()` in `src/core/Features.cpp`.
5. **Secret vault and redaction (`src/core/secrets/SecretVault.*`):**
   - Backends: Secret Service via `secret-tool` (desktop), `systemd-creds` (headless/devbox), and explicit
     opt-in `0600` file only when `ZABOT_ALLOW_PLAINTEXT_VAULT=1`.
   - Migrates `connectors/secrets.json` into the active vault and securely overwrites/removes the source file
     only after verified storage.
   - `Redactor` strips known secret values and common high-entropy API key/token patterns from logs,
     transcripts, and events (`INV-09`).
6. **Transactional SQLite store (`src/core/store/`):**
   - Direct `sqlite3` C API (FTS5 + online backup API, no `QtSql`).
   - WAL, `synchronous=NORMAL`, `foreign_keys=ON`, `busy_timeout=5000`, `temp_store=MEMORY`; detects NFS
     mounts and enables `locking_mode=EXCLUSIVE`.
   - Single dedicated `StoreWriter` thread batching commits (<= 5 ms or 64 ops), writing `ev_events`,
     projections, and outbox rows in the same transaction (`INV-06`), with SHA-256 hash chaining (`prev_hash`,
     `hash`).
   - Per-module expand/contract migrations registered in `ev_migrations`, preceded by an automatic
     `sqlite3_backup` snapshot into `<data>/backups/pre-migration-<ts>.db` (`INV-11`).
   - `BlobStore` with `blobs/ab/cd/<sha256>` fan-out and mark-and-sweep GC via `ev_blob_refs`.
   - `LegacyImporter` (`zabotctl import-legacy`) opens `~/.local/share/zabot/zabot.db` strictly with
     `SQLITE_OPEN_READONLY` (`INV-12`) and upserts idempotently.
   - `GoalEngine` and `OrchestratorEngine` optionally attach to `StoreWriter` (default `<data>/zabot.db`) so
     `goals.*` and `orchestration.*` events/projections persist atomically alongside legacy JSONL.
7. **Immutable audit (`src/core/audit/AuditLog.*`):**
   - Verifies the full SHA-256 chain (`verifyChain()`) and pinpoints the exact tampered `seq`.
   - Retention purge removes expired high-volume rows (`ex_snapshots`, `te_turn_metrics`, old blobs) and
     records an anchor event without breaking chain verification.
   - Exports audit streams to JSONL, `journald` (`sd_journal_send`), and OTLP/HTTP JSON payloads.
8. **`CoreApi`, ultra-light `ClientStore`, and `zabotd` (`src/core/CoreApi.h`, `src/client/`, `src/daemon/`):**
   - `CoreApi` implements `core-rpc v1` (`core/hello`, `core/ping`, `core/set_lang`, `core/drain`,
     `state/snapshot`, `events/subscribe`, `runs/*`, `goals/*`, `policy/*`, `audit/*`, `secrets/*`).
   - `ClientStore` uses bounded in-memory ring buffers (configurable caps, default 500 events / 200 log
     lines), incremental `seq` catch-up, zero polling, and zero SQLite handles so client RSS stays flat over
     multi-day continuous workflows.
   - `AgentBus` bounds dedupe sets (`m_seenIds`/`m_seenDedupe`) with FIFO eviction for multi-day stability.
   - `zabotd` listens on `$XDG_RUNTIME_DIR/zabot-orq/core.sock` (0700 dir, 0600 socket, `SO_PEERCRED` same
     UID), supports systemd socket activation (`sd_listen_fds`), `sd_notify` + watchdog (`libsystemd`),
     suspend inhibition (`systemd-inhibit`), 8 MiB per-client output queue backpressure (`-32070 overloaded`),
     33 ms ephemeral coalescing, periodic `PRAGMA optimize` + passive WAL checkpoint, draining, and
     `update-rollback.json` crash-loop tracking.
   - Ships unit templates in `packaging/systemd/` (`zabotd.socket`, `zabotd.service`, `zabot.slice`,
     `zabot-tasks.slice`).
9. **Monolith extraction status (honest boundary):**
   - Because `Qt6Qml`/`Qt6WebEngineQuick` are not installed on this build host, `Features.cpp` and `Chat.cpp`
     are NOT blindly rewritten in full; instead, `zabotcore` delivers the clean `CoreApi` / `StoreWriter` /
     `PolicyEngine` / `SecretVault` / `AuditLog` boundary, `ApprovalsViewModel` connects to `PolicyEngine`,
     and `src/core/store/`, `src/client/`, `src/daemon/`, `src/core/policy/`, `src/core/secrets/`,
     `src/core/audit/`, `src/core/sandbox/`, and `src/tools/` strictly obey `INV-04` and `INV-05` (verified
     by grep checks and tests). Full extraction of the remaining QML ViewModels completes once a full Qt6Qml
     CI runner is available.

## Consequences
- **Gains:** kernel-enforced isolation (Landlock + seccomp + `no_new_privs` + bwrap + proxy + cgroups),
  real layered policy and MCP hash pinning, secret vault + redaction, tamper-evident audit chain, single-writer
  SQLite/FTS5 persistence, PT/EN i18n, and a lightweight `zabotd` + `ClientStore` built for multi-day runs.
- **Costs:** adds `libsqlite3`, `libcrypto`, and optional `libsystemd` dependencies to `zabotcore`/`zabotd`;
  full QML build remains pending Qt6Qml/WebEngine availability.

## Verification
- `tst_enterprise`: unit tests covering `Translator` (PT/EN), `Redactor` + `SecretVault`, `Database`/NFS/
  `Migrator`/backup/`StoreWriter` batching/`BlobStore` GC/`LegacyImporter` (`mode=ro`), `AuditLog` chain
  verification/tamper detection/purge/export, `PolicyEngine` layered TOML + locks + tool pinning,
  `NetProxy` allowlist fail-closed, `AcpTerminalHost`, `ClientStore` bounded memory & `seq` resume.
- `test_sandbox_and_daemon_e2e.py`: executes real `zabot-sandbox` (verifying Landlock denies outside writes
  and seccomp blocks `ptrace`), `zabotd` over `core.sock` (handshake, `SO_PEERCRED`, `events/subscribe`
  reconnect by `seq`, `core/drain`, `core/set_lang`, `audit/verify`, `policy/check`), and `zabotctl`
  (`audit`, `backup`, `restore`, `import-legacy`, `policy`, `secret`, `sandbox-test`, `--lang en|pt`).
- Existing `goals_unit`, `orchestrator_unit`, `goals_e2e`, `orchestrator_e2e`, `bench_probe`, and
  `tools/check_docs.py` remain green.
