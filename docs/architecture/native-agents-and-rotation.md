---
id: arch-native-agents
title: Native agents, rotation and fast agent-to-agent interaction
status: current
updated: 2026-12-18
related: [ADR-0004, ADR-0005, ADR-0009, SLO-01, SLO-02, SLO-03, SLO-04, INV-01, INV-10]
---

# Native agents, rotation and fast interaction

Product guideline: **always native agents**, with **rotation** among them and **extremely fast agent↔agent interaction**. This document explains how.

## 1. Targets (SLO)

They measure only **coordination**; model time (TTFT) belongs to the vendor and is used as a routing signal.

| ID | Metric | Target |
|---|---|---|
| SLO-01 | Hub overhead per MCP call (agent → `zabotd` → response, excluding the tool's own work) | p95 ≤ 5 ms |
| SLO-02 | Warm handoff: end of A's turn, or `message_agent`, until the `session/prompt` reaches an idle, warm B | p95 ≤ 50 ms |
| SLO-03 | Dispatch of a ready task with a pre-warmed agent: dependencies met → `session/prompt` | p95 ≤ 100 ms |
| SLO-04 | Share of warm handoffs during an active run | ≥ 95% |

Verification: the `fake-acp-agent` (zero model latency) measures pure overhead in CI, with 1,000 iterations per target. Production records `te_handoffs` (see [persistence](persistence.md)).

## 2. Native agents (ADR-0004)

- **Catalog [exists]:** 15 agents in `src/core/Bots.cpp` (`claude-code`, `codex`, `gemini`, `opencode`, `cursor`, `copilot`, `cline`, `qwen`, `grok`, `kimi`, `devin`, `mistral`, `hermes`, `antigravity`, `freebuff`).
- **Execution [exists]:** managed runtime (`runtimes/lock.json`, embedded npm) or a command from PATH/`npx`. The account variables (`CLAUDE_CONFIG_DIR`, `CODEX_HOME`, `GEMINI_CLI_HOME`, `QWEN_HOME`) point to the account directory.
- **Dev mode [exists]:** all of the catalog except `hermes` (not in the ACP registry) and `freebuff`. Freebuff 0.2.39 has no ACP
  mode, and by the reports in [its repository](https://github.com/CodebuffAI/freebuff/issues/1799) its service refuses other clients; it can enter when an official `--acp` exists.
- **Claude Code version [exists]:** the adapter brings its own Claude Code. When the one on the computer is newer, dev mode points the adapter to it (`CLAUDE_CODE_EXECUTABLE`), because the list of models comes from there.
- **Models listed apart [exists]:** Gemini CLI answers `session/new` with `models` and changes them with `session/set_model`. `AcpClient` shows them as the usual `model` option.
- **Native features used instead of reimplemented:** modes (`session/set_mode`), model and effort options (`session/set_config_option`), plans (`plan`), resumption (`session/load`) and each agent's built-in tools (edit, shell, search).
- **Capabilities:** the `initialize` result is cached per agent and version in `ag_profiles` (existing table). The router filters by them (`loadSession`, MCP-over-ACP, modes).
- **The orchestrator is native too:** the "Orquestrador" (Orchestrator) persona is a bot running, for example, Claude Code in plan mode, whose only write power is the hub's `task_*` tools. The `zabotd` engine is deterministic (queue, graph, merge, policies) and does not think.

## 3. Where latency comes from and who removes it

| Source | When | Mitigation | Module |
|---|---|---|---|
| Spawning the agent process (Node/binary) | Session start | Warm pool; never on the critical path | `core/pool` |
| `initialize` handshake | Start | Cached capabilities (`ag_profiles`); the handshake runs during warm-up | `core/acp` |
| `session/new` + the agent's MCP servers | Session start | MCP gateway: the agent only receives the `hub` server (MCP-over-ACP, no extra process) | `core/hub` |
| `git worktree add` | New task | Speculative creation when the task is planned, in parallel with the spawn | `core/workspace` |
| Delivery between agents | Handoff | In-memory `AgentBus`, immediate push | `core/bus` |
| Persistence | Every event | WAL with `synchronous=NORMAL` and grouped commits; no fsync per message | `core/store` |
| Handoff prompt size | Handoff | Delta since `read_seq` + context by reference (blob/board/commit) | `core/bus`, `core/rooms` |
| Model TTFT | Every turn | Out of our control: measured per agent+model (moving average) and used in routing; long sessions keep the vendor's prompt cache warm | `core/router` |
| UI rendering | Streaming | Deltas aggregated every 33 ms, incremental model | `ui/viewmodels` |

## 4. AgentPool: warm sessions [planned: F1]

Implements the existing `Chat.warm()` / `Chat.warming` contract (currently a stub in `src/core/Chat.cpp:1945`).

- **Pool key:** `(agent, account, sandbox profile)`. The profile includes the worktree, because bwrap mounts the worktree at spawn.
- **Several sessions per process:** ACP allows several `session/new` calls on one connection. Zabot only reuses a process across sessions with the **same sandbox profile** (e.g. read-only reviewers in the integration worktree). Otherwise, one process per task.

```mermaid
stateDiagram-v2
  [*] --> spawning
  spawning --> initialized: initialize ok (capabilities in ag_profiles)
  initialized --> ready: session/new (cwd = worktree, mcp = hub)
  ready --> busy: session/prompt
  busy --> ready: end of turn
  ready --> evicted: idle > TTL · memory pressure · account out of quota
  initialized --> evicted
  busy --> failed: crash or error
  failed --> [*]
  evicted --> [*]
```

**Pre-warm triggers:**
1. The user opens a bot in the UI → `Chat.warm()`.
2. `task_create` with pending dependencies → creates the worktree and warms the chosen agent while waiting.
3. Active room or run → members are kept warm; in rotation, the next 1–2 in the queue are warmed.
4. Scheduled routine → warms a few seconds before `next_fire_ms` (`bt_routines`).
5. Resumption after restart → re-warms `interrupted` tasks with `auto_resume`.

**Limits (configurable in `[pool]`):**
- `max_warm` (default 6) and `idle_s` (default 600).
- LRU eviction when memory pressure (`/proc/pressure/memory`, `some avg10`) exceeds 20%.
- Never warms an account without quota (`Usage`).

## 5. AgentBus: push delivery [planned: F1]

In-memory bus in `zabotd`. Replaces today's ad hoc delivery (`ChatViewModel::deliverToOrigin`, `flushDeliveries`).

**Envelope:**

```json
{
  "id": "01JFZ8Q7R5W3K2M9N4P6T8V0XY",
  "run_id": "run_…",
  "from": "principal:…",
  "to": "principal:… | bot:<id> | role:review | room:<id>",
  "kind": "ask | inform | handoff | result | cancel",
  "body": "short text (≤ 4 KiB)",
  "refs": [
    {"type": "blob", "sha256": "…"},
    {"type": "board", "key": "plano"},
    {"type": "commit", "rev": "…"}
  ],
  "reply_to": null,
  "priority": 0,
  "deadline_ms": 0
}
```

**Delivery semantics:**
- **Idle, warm target:** immediate `session/prompt` (SLO-02).
- **Busy target:** per-recipient queue (priority, then arrival), delivered on `promptFinished`. If the agent supports in-turn injection, it is delivered right away (the `Chat.steerable` contract already exists; currently `false`).
- **Cold target:** the router asks the pool; counts as a cold handoff (SLO-04).
- **`role:` or `room:`:** the router resolves the member.
- **Guarantees:**
  - at least once, with dedupe by `id`;
  - order preserved per (source, target) pair;
  - `agents.message_sent` is persisted before the ack to the sender and `agents.message_delivered` on delivery (WAL commit, no dedicated fsync).
- **Event-driven waits:** `task_wait` wakes on the first relevant event (timeout ≤ 300 s). No polling (INV-10).

## 6. Compact handoff

Instead of the full transcript, the target receives a short prompt (engine output, so its text stays in PT-BR): a header, a summary, the expected next step, references, and what is new since the member's last turn:

```
[handoff de <source> para <target> · run "<title>" · tarefa <id>]
Resumo: <≤ 1,200 characters>
Próximo passo esperado: <one sentence>
Referências: diff base..HEAD (blob sha256:…), quadro: plano, riscos
Novidades desde sua última vez: <room entries after read_seq>
```

- The delta uses `rm_members.read_seq` (existing table): the member only receives what it has not seen yet.
- Large content goes **by reference** (`artifact_get`, `board_read`), on demand. Fewer input tokens mean lower TTFT.
- Handoff limit per run/room: `maxHandoffs` (default 8 today in `RoomsViewModel`).

## 7. AgentRouter: rotation [planned: F1]

**Rotation dimensions:**
1. **Turn:** who speaks next in a room or run.
2. **Vendor and account:** who takes the next task.
3. **Role:** who implements and who reviews (diversity).
4. **Failover:** who takes over when an agent fails or runs out of quota.

**Selection pipeline:**
1. **Candidates** = agents for the role (the project's `[agents]` or the room members) ∩ allowed by policy ∩ installed and authenticated (`Setup.status`).
2. **Filters:**
   - health: the circuit breaker opens after 3 consecutive failures (`bt_bots.consecutive_failures`) and goes half-open after 60 s;
   - quota: `Usage` window above `quota_limit` → out;
   - required capability (e.g. `loadSession` for long tasks);
   - diversity: reviewer ≠ implementer's vendor.
3. **Affinity:** if the task already has a live session, keep the agent and account. Switch only on failure.
4. **Scoring** by strategy, combinable with weights:

| Strategy | Criterion |
|---|---|
| `rotate` | Next in the role's circular queue |
| `least_loaded` | Fewest busy sessions |
| `fastest` | Lowest moving average of TTFT and turn duration (agent + model) |
| `quota` | Most headroom in the account's usage window |
| `cost` | Lowest estimated cost (`te_task_usage`) |

5. **Tie-break:** warm beats cold.
6. **Failover:** quota, rate-limit or process error → next candidate, with a continuation prompt (summary + diff + plan). Records `agents.failed_over`. The bot's `FallbackPage.qml` screen already exists to configure the order.

**Per-project configuration (`.zabot/project.toml`):**

```toml
[agents]
orchestrator = ["claude-code"]
implement    = ["claude-code", "codex", "opencode"]
review       = ["codex", "gemini"]      # never the same vendor that implemented
test         = ["opencode"]

[rotation]
strategy    = "quota+fastest"           # in-task affinity always applies
quota_limit = 0.85
failover    = true

[pool]
max_warm = 6
idle_s   = 600
```

## 8. Turn policies in rooms

Uses the existing columns `rm_rooms.queue`, `turn_holder` and `handoffs`.

| Policy | Who speaks next | Use |
|---|---|---|
| `owner` [exists] | Queue in the order of the owner's @mentions | Guided conversation |
| `rotate` | Next member in the circular list | Brainstorming or review round |
| `pipeline` | Fixed order by role (plan → implement → test → review) | Delivery |
| `free` | Whoever calls `room_handoff` | Autonomous collaboration, limited by `maxHandoffs` |

## 9. MCP gateway (ADR-0009)

The agent receives **one** MCP server: `hub` (MCP-over-ACP, or `zabot-hub-bridge` as a fallback).
- **In the core:** the user's connectors (GitHub, Obsidian, custom MCP) stay warm in `zabotd`, with persistent connections and a `tools/list` cache (already exists in `ChatViewModel::m_mcpToolCache`). They are exposed through `find_tools`/`call_tool`, with hash pinning (`po_tool_definitions`).
- **Promoted tools:** a bot's most-used tools appear directly in the hub's `tools/list`, skipping the round trip to `find_tools`.
- **Gain:** faster `session/new` (no N stdio servers per session), fewer processes, centralized policy and audit.
- **Cost:** the agent does not see the connectors as first-class tools, which costs an extra call to `find_tools`; promoted tools mitigate this.

## 10. Measurement

- `te_handoffs` (new) records each handoff with `warm`, `requested_at_us`, `delivered_at_us`; `te_turn_metrics` (exists) records TTFT and duration.
- OpenTelemetry spans: run → task → turn → tool call → handoff.
- The `Activity` screen shows who is warm and the time since the last turn (current roles `since`, `activity`, `waiting`).
- In CI, the latency tests with `fake-acp-agent` fail if SLO-01, SLO-02 or SLO-03 is exceeded.

## 11. Trade-offs

| Choice | Gain | Cost |
|---|---|---|
| Warm pool | Handoffs in milliseconds | Memory (each Node CLI takes tens to hundreds of MB), hence the limits and eviction |
| Process per sandbox profile | Per-task isolation | Less process reuse across tasks |
| Compact handoff | Fewer tokens, lower TTFT | The target may need to fetch context on demand (`artifact_get`) |
| Affinity always on | Vendor prompt cache stays warm, no rework | Rotation only between tasks, never in the middle of one (except failover) |
| MCP gateway | Faster sessions, central policy | One extra call to discover tools |
