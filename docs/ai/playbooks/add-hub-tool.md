---
id: playbook-hub-tool
title: Add a hub tool
status: current
updated: 2026-12-18
related: [hub-tools, ADR-0009, INV-10, INV-14]
---

# Playbook: add a hub tool

**Use when:** a native agent needs a new Zabot capability (e.g. `task_*`, `board_*`).
**Do not use for:** integrating an external app. That is a connector, exposed by the gateway through `find_tools`/`call_tool`.

## Steps

1. **Contract first.**
   - In `docs/protocol/schemas/hub-tools.schema.json`: add the `inputSchema` under `$defs`, the entry in `x-tools` (name, short description in PT-BR addressed to the agent, scopes, phase) and the output fields in `x-outputs`.
   - In `docs/protocol/hub-tools.md`: add the row to the table.
2. **Scope.** Define the roles that see the tool (section 2 of `hub-tools.md`). A tool that changes state outside the worktree needs a policy action (`docs/architecture/security.md`).
3. **Handler.**
   - **[planned: F0+]** `src/core/hub/tools/<name>.cpp`, registered in the `ToolRegistry`.
   - **[exists]** Until the hub is extracted: `ChatViewModel::handleHubTool` in `src/core/Chat.cpp` and `hubToolSchemas()`.
4. **Handler rules:**
   - asynchronous; no synchronous IO and no waiting in a loop (INV-04, INV-10);
   - writes go through `StoreWriter`; reply after the commit (SLO-01);
   - new events go into `docs/ai/events.yaml`;
   - errors with `isError: true` and a message that tells the agent what to do.
5. **Tests:**
   - unit test of the handler;
   - `fake-acp-agent` scenario that calls the tool;
   - scope test (a role without permission does not see the tool in `tools/list`);
   - latency measurement (SLO-01).
6. **Docs in the same PR** (INV-14).

## Done when

- [ ] Valid schema (`python3 -c "import json,jsonschema; …"` in CI).
- [ ] Non-blocking handler, with scope and latency tests.
- [ ] `hub-tools.md`, `events.yaml` and, if applicable, `modules.yaml` updated.
