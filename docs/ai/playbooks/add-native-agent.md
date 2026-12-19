---
id: playbook-native-agent
title: Add a native agent to the catalog
status: current
updated: 2026-12-18
related: [arch-native-agents, ADR-0004, ADR-0005]
---

# Playbook: new native agent

**Use when:** a new CLI speaks ACP and should join the rotation.

## Steps

1. **Catalog [exists]:** add the `add("<id>", "<Name>", "<description>", "<command>", …)` call to the built-in catalog in `src/core/Bots.cpp` (from line 49 on). **Target [planned: F0]:** `src/core/agents/AgentCatalog`.
2. **Launch:**
   - managed runtime (npm package in `runtimes/lock.json`) or a command on the PATH;
   - agent-specific ACP arguments (e.g. Gemini uses `--experimental-acp`);
   - account directory variable, if the CLI has one (`*_HOME`, `*_CONFIG_DIR`).
3. **Logo:** SVG in `ui/assets/logos/<name>.svg`, used by the UI as `image://icon/logo-<name>/<color>`.
4. **Capabilities:** run `Bots.probe("<id>")` (`initialize` + `session/new`) and check what goes into `ag_profiles`:
   - `loadSession`;
   - MCP-over-ACP support;
   - modes and configuration options.
5. **Sandbox:**
   - test the agent inside `zabot-sandbox` (F1+): account directory mounted, Node reachable, network through the proxy in restricted mode;
   - if the CLI has its own sandbox, document how to turn it off when Zabot's sandbox is active.
6. **Usage and quota:** if the vendor exposes a usage window, add its reader to the `usage` module so the router can filter by quota.
7. **Manifest:** add the id to `docs/ai/manifest.yaml` → `native_agents`.
8. **Tests:**
   - `fake-acp-agent` scenario mimicking the declared capabilities;
   - nightly test with the real CLI (optional).

## Done when

- [ ] The agent appears in the provider picker and passes the `probe`.
- [ ] It joins the rotation with the correct capabilities and runs in the sandbox.
- [ ] Manifest updated.
