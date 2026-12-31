---
id: arch-orchestrator
title: Orchestrator model
status: current
updated: 2026-12-22
related: [ADR-0005, ADR-0008, arch-native-agents, arch-persistence]
---

# Orchestrator model

The orchestrator is **deterministic**: queue, task graph, worktrees, merge and policies are code. Decomposing, implementing and reviewing is the work of **native agents** (INV-01). The data model largely already exists in the `zabot.db` schema (`or_*`, `ws_*`, `id_*`, `po_*`, `ex_*`, `me_*`); the current rebuild does not use it yet.

## 1. Entities

| Entity | Table | State | Notes |
|---|---|---|---|
| Project | `pj_projects` | exists (dev mode, ADR-0022) | Git root, remote, default branch, GitHub repository and account. `.zabot/project.toml` is planned. |
| Run | `or_runs` | planned: F1 | Top-level request. Source: `chat`, `routine`, `ci`, `channel`, `cli`, `acp` or `room`. Has a budget and a `correlation_id`. May have an associated room. |
| Task | `or_run_board` (exists) + `or_task_specs`, `or_task_deps` | planned: F1 | DAG node: prompt, role, agent/model/mode, workspace, verification, attempts, priority, budget. |
| Principal | `id_principals` (exists) | F1 | Identity of the agent's session in the task: token, scope, `depth ≤ 3`, `boot_epoch`, revocation. |
| Workspace | `ws_workspaces`, `ws_checkpoints`, `ws_merge_ops` (exist) | F1 | One worktree per task in a run; project folder or reusable copy in a dev session (ADR-0023). |
| Session and turns | `ex_transcript`, `ex_snapshots`, `ex_effects`, `te_turn_metrics` (exist) | F1 | ACP transcript, intended effects and metrics. |
| Run memory | `me_board`, `me_artifacts`, `me_results` (exist, FTS5) | F1 | Board and artifacts shared among the run's agents. |
| Idempotency | `or_idempotency` (exists) | F1 | A `task_create` repeated after resumption does not duplicate children. |

## 2. Task lifecycle

`status` follows the existing CHECK on `or_run_board`. `queued`, `running`, `waiting_children` and `integrating` are `substatus` values within `working`.

```mermaid
stateDiagram-v2
  [*] --> queued: task_create / workflow template
  queued --> running: dependencies met + scheduler slot
  running --> input_required: ask_user / pending approval
  input_required --> running: owner's reply
  running --> waiting_children: delegated subtasks
  waiting_children --> running: children completed
  running --> integrating: final turn completed
  integrating --> completed: verification ok + CAS merge ok
  integrating --> running: test failed (fix loop, max. N)
  integrating --> input_required: conflict / human review
  running --> interrupted: zabotd restarted (epoch changed)
  interrupted --> queued: resume
  running --> cancelled: cascading cancellation
  running --> failed: error / budget exhausted
```

## 3. Delegation between agents

- **Who decomposes:** the "Orquestrador" (Orchestrator) persona, a native bot in plan mode with a read-only workspace, whose only write power is the hub's `task_*` tools.
- **Workflow templates:** `.zabot/workflows/*.toml` for repeatable flows (e.g. plan → implement N in parallel → verify → review with another vendor → integrate → PR).
- **Tools:** contract in [hub-tools](../protocol/hub-tools.md). The main ones are `task_create`, `task_wait`, `task_result`, `task_cancel`, `board_*`, `artifact_*`, `message_agent` and `handoff`.
- **Limits:**
  - maximum depth of 3 (`id_principals.depth`);
  - the child's budget does not exceed what the parent has left;
  - `idempotency_key` is mandatory in `task_create`.
- **Across vendors:** a Claude Code parent can delegate to a Codex child. The router picks the agent (see [rotation](native-agents-and-rotation.md#7-agentrouter-rotation-planned-f1)).

## 4. Scheduler

- **Ready queue:** tasks with satisfied dependencies, ordered by priority and then by run age.
- **Slots:**
  - global, default `min(cores/2, 4)`;
  - per account/vendor, according to the `Usage` windows;
  - per project (maximum number of worktrees);
  - memory pressure (PSI).
- **Fast dispatch:** when a dependency becomes ready, the task's agent is already warm (pre-warmed at planning time). Dispatch is a `session/prompt` (SLO-03).
- **CPU priority:** foreground tasks (the user is watching) get a higher `CPUWeight` in `zabot-tasks.slice`.
- **Cascading cancellation:** `session/cancel` → 10 s grace period → `SIGTERM` to the group → stop of the systemd scope (kills the whole tree via the cgroup) → `cancelled`. The worktree is preserved until the cleanup TTL.

## 5. Resumption after restart

1. On startup, `zabotd` generates a new `boot_epoch`. `working` tasks from a previous epoch become `interrupted`; `ex_effects` in `intended` become `unknown` for reconciliation.
2. The `ResumeManager` decides per task (`auto_resume`):
   - if the agent advertises `loadSession` and the worktree matches the last checkpoint → `session/load`;
   - otherwise, a new session with a **continuation prompt**: summary of `ex_transcript`, `git diff base..HEAD`, latest plan and pending items.
3. Dirty worktree → checkpoint before resuming.
4. `or_idempotency` prevents duplicate children when the agent repeats `task_create`.

## 6. Worktrees, checkpoints and merge (ADR-0008)

- **Creation:** `git worktree add -b zabot/<run>/<slug> <data>/workspaces/<project>/<task> <base_ref>`, recorded in `ws_workspaces`. It is speculative: it happens when the task is planned, not when it is dispatched.
- **Per-turn checkpoint, without touching the user's index:** temporary `GIT_INDEX_FILE` → `git add -A` → `write-tree` → `commit-tree` → ref `<run or session prefix>/cp/<task>/<turn>` (`ws_checkpoints`). Allows per-turn undo.
- **Child → parent branch integration** with CAS:
  1. `git merge-tree --write-tree` (git ≥ 2.38) computes the merge without a worktree;
  2. if clean, `git update-ref <ref> <new> <expected>` (`ws_merge_ops.expected_target_rev`);
  3. conflict → resolution task or `input_required`.
- **Hooks:** internal operations run with `-c core.hooksPath=/dev/null`. Repository hooks only run inside the sandbox, if policy allows.
- **Disk:** shared toolchain caches (pnpm, npm, cargo, maven) and, on btrfs/XFS, a reflink copy of `node_modules`/`target` from the main checkout.
- **Cleanup [exists]:** `zabotctl run clean <run>` removes the run's worktrees without `--force`. What no commit or ref has goes to `refs/zabot/rescue/*` first, and unknown ignored files go to the holding area. A dev session cleans itself after the receipt (ADR-0023).

### 6.1 Dev sessions [exists] (ADR-0022, ADR-0023)

| Mode | Folder | When |
|---|---|---|
| `project` | The project folder, one session at a time (lease) | Default, when the owner allowed writing there |
| `temporary` | Reusable detached copy, at most 2 per project by default | Second session of the project, or on request |
| `readonly` | The project folder, read-only | Questions and reviews |

- Tasks that write inside a session take their own copy when the session's folder is busy, and their result is merged back
  file by file (`FolderSync`), with a three-way merge when both changed the same file.
- A snapshot is taken before the first message and after each turn, in `refs/zabot/dev/<session>/`. "Desfazer" goes back to
  one of them and keeps what it undid in another ref.

## 7. Verification, review, PR and CI

| Stage | How | State |
|---|---|---|
| Verification | `VerifyRunner` runs `[verify]` from `.zabot/project.toml` in the sandbox, without secrets; reads JUnit when available; failures go back to the agent in a bounded loop (N=3) | F1 |
| Automatic review | Review task with **another vendor**; local findings; posts to the PR if policy allows | F2 |
| Human review | PR comments become tasks | F2 |
| PR | `git push` by `zabotd`, outside the sandbox and after the policy check (`git.push` is "ask" by default); then `gh pr create --draft` (GitLab: `glab` or REST) | F1 (draft) |
| CI | Polling with backoff (`gh pr checks`, `gh run view --log-failed`); a failure emits `scm.check_failed`, which triggers an event-driven routine and creates the fix task | F2 |

Example `.zabot/project.toml`:

```toml
[verify]
setup  = ["pnpm install --frozen-lockfile"]
checks = [
  { name = "lint", run = "pnpm lint" },
  { name = "test", run = "pnpm test -- --run" },
]

[sandbox]
network = "restricted"
allow_hosts = ["registry.npmjs.org", "github.com"]
```

## 8. What comes from ACP and MCP

| Need | Mechanism | State today |
|---|---|---|
| Session in the worktree; resumption | `session/new` (cwd = worktree), `session/load` | Exists; `load` varies by agent |
| Plan → execute | `session/set_mode`, `plan` updates | Exists (`AcpClient::planUpdated`); per-task plan UI missing |
| Approval | `session/request_permission` → `PolicyEngine` | Exists; rules are a stub |
| Mediated files | `fs/read_text_file`, `fs/write_text_file` with path checks | Exists, no policy |
| Mediated commands | `terminal/create`, `output`, `wait_for_exit`, `kill`, `release` on the sandbox PTY | **Missing** (`terminal: false` in `src/core/AcpClient.cpp:74`) |
| Hub tools | MCP-over-ACP; `zabot-hub-bridge` fallback | MCP-over-ACP only |
| Connectors | MCP gateway + `call_tool` with pinned hash | Exists, without hash pinning |
| Zabot as an agent for editors | `zabotctl acp` (Zed, JetBrains, Neovim) | F2 |

## 9. Where it appears in the current UI

| Concept | Existing contract | QML change? |
|---|---|---|
| Run | Room (`Rooms` → `ChannelPage`): members = agents; handoffs, mail and files already exist | No |
| Task | Topic of the responsible bot (`Chat.topics`, `TopicTab`, `Chat.activeSessions`) | No |
| Execution panel | `Activity.items` (`kind="topic"`, `waiting` = `input_required`, `stopTopic` = cancel) | No |
| Rules | `bot.permissions` (`PermissionsPage`) + `Approvals` | No |
| Worktree | `FilesPanel` and `TerminalPanel` with cwd in the worktree | No |
| Failover | `bot.fallback` (`FallbackPage`, "Modelos de reserva" (backup models)) | No |
| Diff, checkpoints, undo | `ui/qml/features/tasks/DiffPanel.qml` | EXT-2 (F1) |
| Task graph, PR/CI | `ui/qml/features/tasks/TasksPage.qml` | EXT-1 (F2) |
