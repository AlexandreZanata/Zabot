---
id: ADR-0004
title: Native agents only, via ACP
status: accepted
date: 2026-12-18
related: [arch-native-agents, INV-01]
supersedes: null
---

# ADR-0004 — Native agents only, via ACP

## Context
- Product directive (2026-12-18): **always use the native agents**.
- The current catalog (`src/core/Bots.cpp`) has 15 agents that speak ACP: Claude Code, Codex, Gemini CLI, OpenCode, Cursor, Copilot, Cline, Qwen, Grok, Kimi, Devin, Mistral Vibe, Hermes, Antigravity and Freebuff.
- Each one brings its own harness, tools, modes and login/subscription.

## Decision
1. All agent work (executing, planning, reviewing, summarizing, compacting, creating a bot from a description) runs in a **native agent via ACP** (INV-01).
2. Zabot does **not** call inference APIs and does not keep an LLM loop of its own.
3. The "Orchestrator" is a persona backed by a native agent (e.g. Claude Code in plan mode) using the hub's `task_*` tools. The `zabotd` engine is deterministic.
4. Zabot uses each agent's native features (modes, options, `session/load`, plans, built-in tools) instead of reimplementing them. Capabilities are cached in `ag_profiles`.
5. Local models come in through native agents that accept a local provider (e.g. OpenCode with Ollama).

## Consequences
- **Benefits:** harness quality and evolution for free; use of the dev's subscriptions; switching vendors without rewriting anything.
- **Costs:**
  - less fine-grained control of the context;
  - dependence on each CLI's ACP support (`loadSession`, MCP-over-ACP and `terminal/*` vary);
  - memory cost of several Node processes, mitigated by the pool limits (ADR-0005).

## Alternatives considered
| Alternative | Why not |
|---|---|
| Own LLM loop | Loses harnesses and subscriptions; would gain context control |
| Use `opencode serve` as the core | Locks into one harness, brings Node into the core, loses multi-vendor support; OpenCode comes in as an ACP agent |

## Verification
- CI: grep for inference routes and SDKs in `src/` (pattern table in `docs/architecture/observability-and-quality.md`, CI section).
- Review: every new "thinking" flow uses an ACP session.
