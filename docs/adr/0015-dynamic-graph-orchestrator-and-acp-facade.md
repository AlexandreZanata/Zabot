---
id: ADR-0015
title: Dynamic graph orchestrator and single-agent ACP facade brought forward from F1/F2
status: accepted
date: 2026-12-20
related: [arch-orchestrator, arch-native-agents, arch-continuous-goals, ADR-0003, ADR-0004, ADR-0005, ADR-0008, ADR-0009, ADR-0010, ADR-0012, ADR-0013, ADR-0014, INV-01, INV-07, INV-09, INV-10, INV-12, INV-14]
supersedes: null
---

# ADR-0015 — Dynamic graph orchestrator and single-agent ACP facade

> Brings forward F1's deterministic multi-agent graph orchestrator (`router`, `pool`, `bus`, `workspace`,
> `orchestrator`, hub tools) and F2's `zabotctl acp` single-agent facade as QtCore-only modules, without
> waiting for the F0 monolith refactor (`src/core/store/`, `CoreApi`). Also amends ADR-0010 with optional
> monitor `graph_patch` proposals and step-budgeted turns (`resilience.max_tool_calls`).

## Context
- `zabotctl goal` (`src/core/goals/`, ADR-0010..0014) runs a static DAG declared in `goal.json`. It has been
  verified end to end with the fake ACP agent and six benchmark rounds with OpenCode.
- The product owner asked to continue the orchestration stage and expose **a single programming agent** that
  coordinates multiple different native AIs in graph format to pursue and achieve a goal, while strictly
  preserving INV-01 (no direct LLM API calls; native agents over ACP only).
- Live probing on 2026-12-20 showed an important capability difference among real CLIs:
  - `@agentclientprotocol/claude-agent-acp` (0.118.1) advertises `mcpCapabilities: {http, sse, acp}`;
  - `opencode acp` (2.5.1) advertises `mcpCapabilities: {http: true, sse: false}` (no `acp` transport).
- Therefore, an MCP hub that supports only MCP-over-ACP cannot serve `opencode acp`. Supporting MCP-over-ACP
  alongside a loopback HTTP endpoint and a Unix-socket bridge (`zabotctl hub-bridge`) lets every native agent
  participate in the same dynamic task graph.
- Pending items from ADR-0010 and the round-6 benchmark report also belong in this step:
  - `goal_status` / `goal_stop` hub tools (in both the orchestrator hub and `Chat.cpp`);
  - owner-readable alerts for `goals.stalled` and `goals.node_salvaged`;
  - step-budgeted turns (`resilience.max_tool_calls`) so runaway turns trigger salvage instead of burning
    the full timeout;
  - live verification with Claude Code (Haiku 5.5) alongside OpenCode.

## Decision
1. **QtCore-only library `zabotorch`** (linked by `zabotctl` and available to `zabotd` in F2) containing the
   target F1 modules from `docs/ai/modules.yaml`:
   - `src/core/router/` (`AgentRouter`): role candidate filtering, circuit breaker, quota headroom, diversity
     (reviewer != implementer provider), affinity, warm tie-break, and strategies (`rotate`, `least_loaded`,
     `fastest`, `quota`, `cost`, `spread`, `failover`).
   - `src/core/pool/` (`AgentPool`): warm ACP session pool keyed by `(sessionKey, profileId, cwd, sandbox)`,
     LRU/idle eviction, pre-warming, strict model pinning, `fs/*` root confinement, `bwrap` sandbox wrapping
     (reusing `zabot::goals::sandbox`), and optional `maxToolCalls` step budget.
   - `src/core/bus/` (`AgentBus`, `HandoffComposer`): in-memory event-driven push delivery with dedupe,
     priority queues for busy targets, zero polling (INV-10), latency measurement (`latency_us`), and compact
     PT-BR handoff prompts (`read_seq` deltas).
   - `src/core/workspace/` (`WorktreeManager`, `CheckpointService`, `MergeService`): hardened git worktrees
     per task, per-turn checkpoints via temporary `GIT_INDEX_FILE` (`refs/zabot/cp/<run>/<task>/<turn>`),
     undo to checkpoint, and three-way CAS merge (`git merge-tree --write-tree` + `git update-ref`).
   - `src/core/hub/` (`HubServer`): MCP tool server exposing `task_create`, `task_status`, `task_wait`
     (event-driven, max 60 s, no polling), `task_result`, `task_cancel`, `handoff`, `board_read`,
     `board_write` (CAS via `expected_version`), `artifact_put`, `artifact_get`, `agents_available`,
     `message_agent`, `goal_status`, and `goal_stop`, scoped per principal token. Three transports share the
     same handler:
     - in-process MCP-over-ACP (`type: "acp"`) when the agent supports it (preferred, SLO-01);
     - loopback HTTP (`127.0.0.1:0/mcp` with `Authorization: Bearer <token>`) when the agent advertises
       `mcpCapabilities.http` (used by `opencode acp`);
     - Unix socket (`$runDir/hub.sock`) paired with `zabotctl hub-bridge` (`type: "stdio"`) as fallback.
     Tokens live only in memory, are passed just in time via MCP headers or `ACP_HUB_TOKEN`, and are never
     written to `run.json`, `journal.jsonl`, or any worktree (INV-09).
   - `src/core/orchestrator/` (`TaskGraph`, `OrchestratorStore`, `OrchestratorEngine`): dynamic DAG with
     cycle detection, depth limit (`<= 3`), idempotency keys (`or_idempotency`), ready queue, verification
     loop, CAS integration into `refs/heads/zabot/run/<run_id>/head`, optional metric-driven outer loop
     until goal met, and `boot_epoch` crash/stop resumption.
2. **State before F0 SQLite store:**
   - Orchestrator runs persist atomically to `<data>/runs/<run_id>/` (`run.json`, `journal.jsonl` using event
     types from `docs/ai/events.yaml`, `blobs/<sha256>`, `artifacts/`, `workspaces/`), using the same
     `dataRoot()` guard as ADR-0010 (never `~/.local/share/zabot`, INV-12).
   - In F0, `StoreWriter` imports both `<data>/goals/*/journal.jsonl` and `<data>/runs/*/journal.jsonl` into
     `ev_events`.
3. **Single-agent ACP facade (`zabotctl acp`):**
   - Speaks ACP v1 (NDJSON JSON-RPC 2.0 over stdio) as a single agent to editors or CLI clients:
     `initialize`, `session/new`, `session/load`, `session/prompt`, `session/cancel`.
   - Delegates planning and execution entirely to `OrchestratorEngine` running a native Orchestrator agent
     and worker agents over ACP (INV-01).
   - Streams `session/update` notifications: `plan` (live DAG tasks), `agent_message_chunk`,
     `agent_thought_chunk`, `tool_call`, and `tool_call_update`.
4. **`zabotctl run` and `zabotctl hub-bridge`:**
   - `zabotctl run start|resume|stop|status|list|clean` manages headless dynamic-graph runs.
   - `zabotctl hub-bridge --socket <path>` forwards stdio MCP JSON-RPC calls to `hub.sock` using the
     `ACP_HUB_TOKEN` environment variable.
5. **Continuous-goal enhancements (amends ADR-0010):**
   - `resilience.max_tool_calls` (default `0`, unlimited): cuts a turn cleanly when tool calls reach the
     limit so `salvage_on_timeout` can immediately measure partial work (`step_budget_exceeded: true` on
     `goals.turn_finished`).
   - `monitor.allow_graph_patch` (default `false`): lets the monitor return an optional `graph_patch`
     (`role_assign`, `add_nodes`, `add_edges`, `remove_nodes`) validated with the exact same DAG safety rules
     (acyclic, no concurrent writers, valid `continue` ancestor, valid roles, max 16 nodes). The monitor
     still cannot stop the loop or alter `goal`, `metric`, `verify`, or `workspace.protected`.
   - Alerts (`goals.stalled`, `goals.node_salvaged`) are appended to `<data>/goals/alerts.jsonl` and surfaced
     in `zabotctl goal status` and the `goal_status` hub tool.
   - `goal_status` and `goal_stop` are exposed in both `HubServer` and `src/core/Chat.cpp` via shared
     `zabot::goals` control helpers.
6. **Sandbox boundary (INV-07, INV-08):**
   - Worker agents and verification commands run inside `bwrap` when installed (`sandbox.mode: auto`).
   - `sandbox.mode: none` or missing `bwrap` requires `--accept-unsandboxed`.
   - Agents never touch the owner's main checkout; each write task gets its own worktree and branch.

## Consequences
- **Gains:**
  - A single programmable ACP agent (`zabotctl acp` or `zabotctl run`) can dynamically decompose a goal into a
    multi-AI task DAG, coordinate heterogeneous native CLIs (Claude Code, OpenCode, Codex, Gemini CLI) in
    parallel isolated worktrees, verify, CAS-merge, and resume across stops.
  - Zero new Qt dependencies beyond `Qt6::Core` (POSIX sockets + `QSocketNotifier` handle `hub.sock` and
    loopback HTTP); CI remains qtbase-only with `-DZABOT_WARNINGS_AS_ERRORS=ON`.
  - No polling on the agent-to-agent or `task_wait` paths (INV-10).
- **Costs:**
  - Loopback HTTP MCP (`127.0.0.1`) is available to processes sharing the host network namespace; bearer
    tokens are 256-bit CSPRNG secrets checked in constant time on every request, scoped per principal, and
    never written to disk.
  - Until F0's `StoreWriter` lands, orchestrator state lives in JSON/JSONL files under `<data>/runs/`.
  - `src/core/hub/` and `src/core/Chat.cpp` coexist until F0 extracts the chat hub into `HubServer`.

## Alternatives considered
| Alternative | Why not |
|---|---|
| Wait for F0 (`StoreWriter`, `CoreApi`, extracting `Features.cpp`) | Delays dynamic multi-agent graph orchestration behind a large monolith refactor; ADR-0010 already proved headless QtCore modules migrate cleanly later. |
| Direct LLM planner in C++ | Violates INV-01 / ADR-0004. |
| MCP-over-ACP only | `opencode acp` 2.5.1 does not advertise `mcpCapabilities.acp`; it advertises `mcpCapabilities.http`. |
| Link `Qt6::Network` for the HTTP MCP endpoint | Adds an extra module dependency when `QSocketNotifier` + POSIX loopback sockets cover it cleanly with zero polling. |

## Verification
- `tst_goalspec` (unit tests for new optional spec fields and graph-patch validation).
- `tst_orchestrator` (unit tests for `TaskGraph`, `AgentRouter`, `AgentBus`, `CheckpointService`, `MergeService`, `HubServer` auth/scopes, `ResumeManager`).
- `test_goal_loop.py` (all existing 26 scenarios plus step-budget salvage, monitor `graph_patch`, and alerts).
- `test_orchestrator_e2e.py` (end-to-end tests of `zabotctl run` and `zabotctl acp` with a fake orchestrator ACP agent calling `task_create`/`task_wait`/`task_result`/`board_*`/`artifact_*`/`handoff`/`agents_available`/`goal_status`/`goal_stop` over ACP, HTTP, and `hub-bridge`, parallel worktrees, verification fix loop, CAS merge, conflict handling, stop/resume idempotency, and `bwrap` sandbox).
- Live multi-CLI verification using Claude Code Haiku 5.5 and OpenCode (DeepSeek V4.1 Flash 1214 and free models only).
- `python3 tools/check_docs.py` clean.

## Amendments
- **2026-12-22, [ADR-0023](0023-disposable-workspaces-and-cleanup.md):** checkpoints moved from `refs/zabot/cp/<run>/<task>/<turn>`
  to `refs/zabot/run/<run>/cp/<task>/<turn>`. `zabotctl run clean --all` removes both. The engine gained the role `heavy`,
  conversations that go on between requests and a mode that works in the project folder (ADR-0022).
