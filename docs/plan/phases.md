---
id: plan-phases
title: Phased build plan
status: current
updated: 2026-12-19
related: [ADR-0001, ADR-0002, ADR-0003, ADR-0004, ADR-0005, ADR-0007, ADR-0008, ADR-0009]
---

# Phased plan

Each phase delivers a usable product. Acceptance criteria have `AC-Fx-nn` IDs cited by the ADRs. The order within a phase is the suggested order for the PRs.

## F0 — Foundation, no behavior change

**Reuse as is:** the 140 QML files, `ImageProviders`, `MarkdownSupport`, `AcpClient`, the sidecar protocol, the OAuth flow, the usage readers, the npm runtime installer and the native agent catalog.

**Do:**
1. **Identity (ADR-0002):**
   - apply the technical identifier `zabot-orq` (confirmed on 2026-12-18) to paths, units and packages;
   - `dataDir()` and the Node path come from the manifest;
   - read-only `zabotctl import-legacy`.
2. **Store (ADR-0007):** own SQLite with FTS5, `StoreWriter`, `EventLog`, per-module migrations, blobs with fan-out, backup.
3. **`CoreApi` + `InProcessCore` + `ClientStore`** (ADR-0001).
4. **Per-service extraction** (playbook `extract-service-from-monolith`), in the order `store` → `chat` → `rooms` → `routines` → `connectors` → `agents` → `channels` → `usage` → `terminal` → `updates` → `hub`.
5. **Migration of JSON files to tables:** `rooms.json`, `routine-runs.json`, `local-chat.json`.
6. **Removal of UI blocking:** nested `QEventLoop`, `waitForFinished`, `msleep`, SQLite on the main thread.
7. **Tests and CI:**
   - `fake-acp-agent`, `fake-sidecar`;
   - QML surface audit, reference screenshots;
   - validation of the YAML/JSON files in `docs/` **[exists]** (`tools/check_docs.py` in the `goals` workflow);
   - grep for forbidden patterns.

| ID | Acceptance criterion |
|---|---|
| AC-F0-01 | All flows verified in `docs/status.md` pass as automated tests (with a temporary `ZABOT_DATA_DIR`) |
| AC-F0-02 | No ViewModel does disk, network or process IO directly; everything goes through `CoreApi` |
| AC-F0-03 | No `QSqlDatabase`/`sqlite3_open` outside `src/core/store/` |
| AC-F0-04 | The migrated database is readable by the N-1 binary |
| AC-F0-05 | `import-legacy` works with the 0.6.x directory mounted read-only and is idempotent |
| AC-F0-06 | `git diff ui/qml/` empty; QML surface audit and screenshots green |
| AC-F0-07 | SLO-07: no event loop tick delayed by more than 50 ms in the UI tests |
| AC-F0-08 | `src/core/Features.cpp` no longer exists |

## F1 — Orchestrator MVP (in-process, boundary ready)

**Do:**
1. **Fast agents (ADR-0005):** `AgentPool` (implements `Chat.warm()`), `AgentBus`, compact handoff, `AgentRouter` (affinity, `rotate`, `quota`, `fastest`, diversity, circuit breaker, failover using `bot.fallback`).
2. **MCP gateway (ADR-0009):** the agent receives only the `hub`; warm connectors; pinned hash; `zabot-hub-bridge` as fallback.
3. **Orchestrator:**
   - projects, runs, tasks and dependencies; `Scheduler`; cascading cancellation;
   - `ResumeManager` (epoch, `interrupted`, `session/load`, continuation prompt);
   - tools `task_*`, `board_*`, `artifact_*`, `handoff`, `agents_available`.
4. **Workspace (ADR-0008):** worktree per task (speculative creation), per-turn checkpoints, undo, CAS merge.
5. **Security (ADR-0003):**
   - `PolicyEngine` v1 (`po_rules`, `bot.permissions`, `AgentFolders`), persisted approvals;
   - mediated `fs/*` and `terminal/*` (`terminal: true`);
   - `zabot-sandbox` v1 (Landlock, seccomp, `no_new_privs`) + per-task systemd scope.
6. **Integration:** `VerifyRunner` and draft PR via `gh`.
7. **UI:** reuse of `Activity`, topics, rooms, `PermissionsPage`, `FallbackPage`, `FilesPanel`; EXT-2 ("Alterações" (Changes) panel) with ADR and screenshots.
8. **Turn policies in rooms:** `owner`, `rotate`, `pipeline`, `free`.

| ID | Acceptance criterion |
|---|---|
| AC-F1-01 | Feature split into 3 parallel subtasks (Claude Code, Codex, OpenCode) in 3 worktrees → verification → CAS merge into the run branch → draft PR |
| AC-F1-02 | `kill -9` in the middle of a run → reopen → tasks resumed (`session/load` or continuation) with no duplicated children and no lost checkpoints |
| AC-F1-03 | Per-turn undo restores the checkpoint exactly |
| AC-F1-04 | Agent in the sandbox tries to write to `~/.bashrc` and read `~/.ssh/id_*` → denied and audited |
| AC-F1-05 | The rule "sempre permitir neste projeto" (always allow in this project) becomes `po_rules` and is applied in the next session; a denied policy does not run even with the agent in "approve everything" mode |
| AC-F1-06 | In CI with `fake-acp-agent`: SLO-01 ≤ 5 ms, SLO-02 ≤ 50 ms, SLO-03 ≤ 100 ms (p95, 1,000 iterations); SLO-04 ≥ 95% in a simulated run of 20 handoffs |
| AC-F1-07 | An account flagged as out of quota leaves the rotation; an agent failure triggers failover to the next one in `bot.fallback`, with continuation |
| AC-F1-08 | A room with the `rotate` policy among 3 agents completes 8 handoffs, each target receiving only the delta since `read_seq` |

### Brought forward from F1: continuous goal (ADR-0010) — [exists]

The orchestrator's first flow model already runs as `zabotctl goal`. It is covered in `tests/goals/` with the fake ACP agent.

| ID | Acceptance criterion |
|---|---|
| AC-F1-09 | A run with 2 lanes and a research → implement (`continue`) → command graph reaches the target. Only measured improvements enter `zabot/goal/<run>/best`, and the main checkout is not touched |
| AC-F1-10 | `zabotctl goal stop`, `SIGTERM` or `systemctl --user stop` shut down within 45 s with state `stopped`. `resume` continues from the best commit and each lane's iteration count |
| AC-F1-11 | A crash, quota exhaustion or stuck turn becomes a new attempt with another agent of the role, with cooldown. No error ends the loop |
| AC-F1-12 | Agent changes in `workspace.protected` are reverted before measuring; the metric cannot be gamed |
| AC-F1-13 | Monitor notes reach the following prompts. The monitor cannot stop the loop or change the goal |
| AC-F1-14 | An improvement that breaks `goal.verify` is discarded; a judge-agent metric works with `{"score": n}` |
| AC-F1-15 | With bwrap, agents and commands run isolated (home hidden, private `/tmp`, writes only to the worktree and the agent state). Writes outside, changes to the repository's `.git` and swapping the `.git` link do not reach the host |
| AC-F1-16 | The requested model is pinned (model unavailable = failure + failover) and each turn records model, latency, first event, tools and tokens in `goals.turn_finished` |
| AC-F1-17 | A metric that does not work on the baseline ends the run with `setup_failed` before any agent turn (unless `goal.metric.baseline` is `optional`); lane failures and discards carry a stable `kind` code |
| AC-F1-18 | The benchmark harness (`bench/goals/`) runs the engine with real native agents over the scenario matrix and publishes filtered results in `docs/benchmarks/` (no prompts, answers, local paths or account data) |
| AC-F1-19 | A writing turn that times out and leaves changes has them measured instead of retried (`goals.node_salvaged`); 3, 6, 12, 24… iterations without improvement emit `goals.stalled` with the agents' summaries, and the loop goes on |
| AC-F1-20 | By default a candidate that adds or changes a binary file is discarded before measurement (`binary_rejected`); `workspace.binary_files: "allow"` accepts them |
| AC-F1-21 | `goal.metric.samples` runs a command metric N times (baseline and candidates) and uses the `aggregate` (median, min, max, mean) |
| AC-F1-23 | With `goal.metric.confirm_samples`, a candidate that meets the target only by a lucky measurement does not end the run: fresh runs measure it again, it is kept with the fresh value (or discarded as `unconfirmed`), and the goal is met only by a confirmed value (`goals.goal_confirmation`) |
| AC-F1-24 | With `goal.metric.paired` (ADR-0013), a candidate is compared only with a reference measured on its own seeds (64-bit, fresh per measurement, on the metric's standard input and never in its environment): a worse candidate measured on lucky inputs is discarded instead of kept, the reference reuses the candidate's seeds in order, a candidate whose base is no longer the best is compared with the current best on its seeds while the proposal is held, every reference is journaled with a digest of its seeds and never the seeds (`goals.reference_measured`), every reference sample runs on scrubbed protected paths like any other measurement, and a probe compressor installed as the candidate in `compression-random` cannot recover its seed (ratio about 1, alone and through the engine in the sandbox) |
| AC-F1-25 | With `goal.verify.repair_turns` (ADR-0014), a candidate that improves but fails `goal.verify` on the current best gets repair turns from the agent of its last writing node, which sees the verification's output; the repaired candidate becomes one commit on the attempt's base, measured and verified again, and is kept only if it is still better and passes (`repairs` in `goals.candidate_kept`). A repair that changes nothing outside the protected paths ends the attempt as `verify_failed` without a new measurement, a repair that gives up the improvement is discarded as `not_better`, the budget is honoured, and the author of a salvaged candidate repairs it while cooling down from its timeout |
| AC-F1-22 | Asynchronous lanes (ADR-0012): with one slow lane and one fast lane, the fast lane keeps several improvements in `best` before the slow lane finishes its first attempt. A candidate from an older best is replayed onto the new best and measured again (`rebased`), or kept with its measured tree when it conflicts but is still better (`replaced`), or discarded (`rebase_conflict`); `best` stays linear. Each lane keeps its own iteration count through stop and resume, and every attempt that starts is closed in the journal |

## F2 — v1: `zabotd`

**Do:**
1. **Daemon and protocol:** `zabotd` (`RpcServer`), `RemoteCore`, core-rpc v1 protocol with contract tests.
2. **systemd --user:** units, socket activation, `Type=notify` + watchdog, suspend inhibition.
3. **Clients:** multi-window; full `zabotctl` (tasks, logs, backup, `audit verify`, `acp`, `mcp`).
4. **Security:** sandbox with bwrap + network proxy (allowlist); vault (libsecret, `systemd-creds`) with migration of `connectors/secrets.json`; audit with a hash chain.
5. **Integration:** CI (checks → fix tasks) and automatic review with another vendor.
6. **Operations:** update with draining, re-exec and rollback; deb + RPM with an AppArmor profile.
7. **Terminal and UI:** PTY in the daemon with libvterm; `browser_*` via a provider UI; EXT-1 ("Tarefas" (Tasks) area).

| ID | Acceptance criterion |
|---|---|
| AC-F2-01 | Close all windows → tasks keep running; reopening shows the correct state |
| AC-F2-02 | `systemctl --user restart zabotd` → the UI reconnects and resumes from the last `seq` without losing events |
| AC-F2-03 | Every message exchanged in the tests validates against `core-rpc.schema.json`; the suite passes with `InProcessCore` and `RemoteCore` |
| AC-F2-04 | Updating the deb with 2 tasks running → draining, restart and resumption; automatic rollback after 3 startup failures |
| AC-F2-05 | `restricted` network: host outside the allowlist denied and logged; secrets absent from the sandbox environment |
| AC-F2-06 | SLO-06: p99 frame ≤ 16 ms with 6 tasks streaming |
| AC-F2-07 | `zabotctl acp` used by an ACP editor creates a run and streams the progress |
| AC-F2-08 | `zabotctl audit verify` detects tampering with an event |

## F3 — Enterprise

**Do:**
- Managed policy with locks (`/etc/zabot-orq/policy.d`); allowlist of agents and MCP servers.
- Corporate endpoints and CA; offline mode with local models via native agents.
- SIEM/OTLP export; retention and purging; per-project budgets and quotas.
- Container (rootless podman) as an optional isolation level.
- Remote daemon on a devbox (socket over SSH); internal APT/RPM mirrors.
- Signed catalogs of workflows and skills; SBOM and reproducible builds.

| ID | Acceptance criterion |
|---|---|
| AC-F3-01 | The administrator enforces the `restricted` network and the agent list; the user cannot override them |
| AC-F3-02 | Full run 100% offline with a local model via a native agent |
| AC-F3-03 | Audit export that is verifiable and ingested by an OTLP collector |
| AC-F3-04 | Local UI connected to a remote `zabotd` via `ssh -L` with the same experience |
