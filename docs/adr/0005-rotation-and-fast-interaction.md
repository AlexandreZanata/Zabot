---
id: ADR-0005
title: Rotation and fast interaction between agents
status: accepted
date: 2026-12-18
related: [arch-native-agents, ADR-0004, ADR-0009, INV-10, SLO-01, SLO-02, SLO-03, SLO-04]
supersedes: null
---

# ADR-0005 — Rotation and fast interaction between agents

## Context
- Product directive: **rotation** between agents and **extremely fast interaction** between them.
- Today each session is created on demand: CLI spawn + `initialize` + `session/new`, plus each agent's MCP servers. `Chat.warm()` is a stub (`src/core/Chat.cpp:1945`).
- Deliveries between agents are ad hoc (`deliverToOrigin`, `flushDeliveries`).
- Rotation in rooms exists (queue by @mentions, `maxHandoffs` = 8), but there is no routing by quota, latency or diversity.

## Decision
1. **AgentPool** keeps warm ACP sessions per `(agent, account, sandbox profile)`, with pre-warming:
   - when the bot is opened;
   - when tasks are planned;
   - for the active members and the next ones in the rotation;
   - before routines;
   - on resume.
   Limits: `max_warm` (max warm sessions), idle TTL, memory PSI, quota.
2. **AgentBus** delivers messages between agents **by push**, in memory, with a per-recipient queue and dedupe by `id`. Waits are event-driven (INV-10).
3. **Compact handoff:** summary + next step + references + delta since `read_seq`, instead of the transcript.
4. **AgentRouter:** candidates → filters (health, quota, capability, diversity) → affinity → scoring (`rotate`, `least_loaded`, `fastest`, `quota`, `cost`) → warm beats cold → failover.
5. **Turn policies in rooms:** `owner` (current), `rotate` (rotation), `pipeline`, `free`.
6. **Measured targets:** SLO-01 to SLO-04 in `te_handoffs`, with a CI gate using the fake ACP agent.

## Consequences
- **Benefits:** coordination takes milliseconds; the remaining time is the model's. Quota is spread across accounts and vendors, and cross-review comes automatically.
- **Costs:**
  - memory of the warm processes;
  - complexity of the pool, bus and router;
  - affinity prevents switching agents in the middle of a task (except for failover).

## Alternatives considered
| Alternative | Why not |
|---|---|
| Spawn per message | Seconds per handoff; unworkable for conversations between agents |
| One session per agent shared across tasks | Breaks isolation (ADR-0003) and contaminates context |
| State polling (`task_status` in a loop) | Wasted latency and tokens; violates INV-10 |
| Full transcript in the handoff | More tokens, higher TTFT and higher cost |

## Verification
- AC-F1-06: SLO-01 to SLO-04 in CI with the fake ACP agent.
- AC-F1-07: rotation by quota and failover with a simulated "exhausted" account.
