---
id: ADR-0009
title: MCP gateway in the core
status: accepted
date: 2026-12-18
related: [ADR-0005, arch-native-agents, arch-security, hub-tools]
supersedes: null
---

# ADR-0009 — MCP gateway in the core

## Context
- Today MCP connectors go into each session's `session/new.mcpServers`. With stdio servers, each agent starts its own processes, which makes session startup slow and spreads credentials around.
- The hub already proxies with `find_tools`/`call_tool` and caches `tools/list` (`ChatViewModel::m_mcpToolCache`).

## Decision
1. The agent receives **one** MCP server: the `hub`. MCP-over-ACP when the agent supports it; otherwise `zabot-hub-bridge` (stdio → `hub.sock` with the principal's token).
2. Connectors stay **warm in `zabotd`**, with persistent connections, cached `tools/list` and a pinned hash (`po_tool_definitions`). They are exposed through `find_tools`/`call_tool`.
3. **Promoted tools** (the most used per bot) appear directly in the hub's `tools/list`.
4. Every call goes through the `PolicyEngine` and the audit log. Credentials never go to the agent process.

## Consequences
- **Benefits:** faster `session/new`; fewer processes; centralized policy, audit and secrets; SLO-01 reachable.
- **Costs:** the agent does not see connectors as first-class tools, which costs a call to `find_tools` (mitigated by promoted tools). `zabotd` becomes a single point of failure for connectors (mitigated by a watchdog and restart).

## Alternatives considered
| Alternative | Why not |
|---|---|
| Connectors directly in `session/new` (current) | Slow session startup, credentials in the agent process, scattered policy |
| Only `zabot-hub-bridge` | One more process per session; MCP-over-ACP is faster when supported |

## Verification
- AC-F1-06 (SLO-01) and a test that the agent process does not receive connector credential variables.
