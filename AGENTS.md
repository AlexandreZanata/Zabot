# AGENTS.md — Zabot

> **Zabot** is an enterprise programming orchestrator for developers, native to Linux (C++17 / Qt 6.8.3 / QML).
> It **has no brain of its own**: it orchestrates **native agents** (Claude Code, Codex, Gemini CLI, OpenCode, Cursor,
> Copilot, Qwen…) through **ACP**, with **rotation** between them and **agent↔agent interaction in milliseconds**.
> This file is the entry point for AI agents (Codex, OpenCode, Gemini CLI, Claude Code) and for humans.
> Constants (names, paths, IDs, targets) live in [`docs/ai/manifest.yaml`](docs/ai/manifest.yaml).
> All documentation is in English; the product UI and user-facing messages are in PT-BR (INV-13, ADR-0011).

## 1. Read first (context routing)

Load only what the task needs. Always: this file + `docs/ai/manifest.yaml` + [`docs/architecture/principles-and-invariants.md`](docs/architecture/principles-and-invariants.md).

| If the task involves… | Also read |
|---|---|
| Where code lives today / where it is going | [`docs/ai/modules.yaml`](docs/ai/modules.yaml) |
| Agents, ACP sessions, warm pool, rotation, latency | [`docs/architecture/native-agents-and-rotation.md`](docs/architecture/native-agents-and-rotation.md), ADR-0004, ADR-0005, ADR-0009 |
| Runs, tasks, worktrees, merge, PR/CI | [`docs/architecture/orchestrator.md`](docs/architecture/orchestrator.md), ADR-0008 |
| Continuous goals, autonomous research loop, `zabotctl goal` | [`docs/architecture/continuous-goals.md`](docs/architecture/continuous-goals.md), ADR-0010, [`goal-spec.schema.json`](docs/protocol/schemas/goal-spec.schema.json) |
| Benchmarks with real agents (`bench/goals/`) | [`bench/goals/README.md`](bench/goals/README.md), [`docs/benchmarks/`](docs/benchmarks/README.md) |
| UI, QML, ViewModels | [`docs/architecture/ui-and-qml-contracts.md`](docs/architecture/ui-and-qml-contracts.md), playbook [`add-viewmodel-member`](docs/ai/playbooks/add-viewmodel-member.md) |
| UI↔core protocol | [`docs/protocol/core-rpc.md`](docs/protocol/core-rpc.md), [`core-rpc.schema.json`](docs/protocol/schemas/core-rpc.schema.json) |
| Hub tools (MCP) | [`docs/protocol/hub-tools.md`](docs/protocol/hub-tools.md), [`hub-tools.schema.json`](docs/protocol/schemas/hub-tools.schema.json), playbook [`add-hub-tool`](docs/ai/playbooks/add-hub-tool.md) |
| Database, migrations, events, blobs | [`docs/architecture/persistence.md`](docs/architecture/persistence.md), [`docs/ai/events.yaml`](docs/ai/events.yaml), playbook [`add-migration`](docs/ai/playbooks/add-migration.md) |
| Social media (drafts, approval, publishing) | [`docs/plan/social-media.md`](docs/plan/social-media.md), ADR-0021 |
| Dev mode (projects, sessions, team, GitHub, project memory, cleanup, account spaces) | [`docs/plan/dev-mode.md`](docs/plan/dev-mode.md), ADR-0022 to ADR-0026 |
| Sandbox, policies, secrets, audit | [`docs/architecture/security.md`](docs/architecture/security.md), ADR-0003 |
| systemd, packaging, updates | [`docs/architecture/linux-and-distribution.md`](docs/architecture/linux-and-distribution.md) |
| Tests, logs, metrics, QML regression | [`docs/architecture/observability-and-quality.md`](docs/architecture/observability-and-quality.md) |
| Planning work, acceptance criteria | [`docs/plan/phases.md`](docs/plan/phases.md), [`docs/plan/risks-and-alternatives.md`](docs/plan/risks-and-alternatives.md) |
| Refactoring the monolith (Phase 0) | playbook [`extract-service-from-monolith`](docs/ai/playbooks/extract-service-from-monolith.md) |
| New native agent in the catalog | playbook [`add-native-agent`](docs/ai/playbooks/add-native-agent.md) |
| What already exists and was verified | [`docs/baseline/current-state.md`](docs/baseline/current-state.md), [`docs/status.md`](docs/status.md) |
| Terms (English ↔ PT-BR UI ↔ code ↔ table) | [`docs/ai/glossary.md`](docs/ai/glossary.md) |

## 2. Inviolable rules (summary)

Full text and how each is verified: `principles-and-invariants.md`. Breaking an invariant requires a new ADR **before** the code.

- **INV-01** Agent work runs only in **native agents through ACP**. Never call model APIs to execute, plan or summarize.
- **INV-02** The **140 QML/JS files** in `ui/qml/` are frozen. Only extension points EXT-1/EXT-2, with an ADR and before/after screenshots.
- **INV-03** The surface of the **28 context objects** (names, types, signatures, signals, model roles) is preserved.
- **INV-04** The UI thread never blocks: no nested `QEventLoop`, `waitFor*`, `sleep`, or synchronous disk/network IO.
- **INV-05** Only the core's `StoreWriter` writes to SQLite. UI, sidecars and agents never open the database.
- **INV-06** Event and projection go in the same transaction; pushes to clients happen only after the commit.
- **INV-07** Every task runs in the workspace its mode allows, in `zabot-sandbox`, as a token-bearing principal. Two writers never share a folder; the user's checkout is written only under an explicit policy rule (ADR-0023).
- **INV-08** No security guarantee depends only on `session/request_permission`.
- **INV-09** Secrets are never stored in plain text on disk or in the worktree, and are redacted from logs and events.
- **INV-10** The agent↔agent path has no polling and no spawn when a warm agent exists; every wait is event-driven.
- **INV-11** The schema changes only through per-module migrations (expand/contract), with a prior backup; version N-1 reads the database.
- **INV-12** The zabot 0.6.x data directory (`~/.local/share/zabot`) is **read-only** for the new product.
- **INV-13** The product UI and user-facing messages (app, CLI and engine output) are in PT-BR. Documentation, code identifiers, code comments, commit messages, events and tables are in English (ADR-0011).
- **INV-14** Docs and catalogs (`modules.yaml`, `events.yaml`, schemas) change in the **same PR** as the behaviour.
- **INV-15** Tests use a temporary `ZABOT_DATA_DIR`; no secrets or personal data in fixtures, logs or docs.

## 3. Current state × target

- **Today (baseline, [exists]):** a monolithic `zabot` executable. [`src/main.cpp`](src/main.cpp) creates and wires 28 context objects. [`src/core/Features.cpp`](src/core/Features.cpp) (~7.7k lines) and [`src/core/Chat.cpp`](src/core/Chat.cpp) (~3.5k) mix domain, IO and UI. Details in `docs/baseline/current-state.md`.
- **Continuous goals [exists]:** the `zabotgoals` engine (`src/core/goals/`) and `zabotctl goal` (`src/tools/zabotctl/`), ADR-0010.
- **Target:** `zabotd` (core under systemd --user), `zabot` (thin UI), `zabotctl` (CLI and ACP/MCP bridge) and the helpers `zabot-sandbox` and `zabot-hub-bridge`. Overview in [`docs/architecture/overview.md`](docs/architecture/overview.md).
- **Path:** F0 foundation → F1 orchestrator MVP → F2 v1 with `zabotd` → F3 enterprise ([`docs/plan/phases.md`](docs/plan/phases.md)).
- Paths marked **[planned: Fx]** in `docs/ai/modules.yaml` do not exist yet. Do not reference them in code before their phase.

## 4. Quick map of the current code

| File | Contents | Target |
|---|---|---|
| `src/main.cpp` | Creates and wires the 28 objects, loads the QML, `ZABOT_TEST_*` hooks | `src/ui/main.cpp` + `src/daemon/main.cpp` |
| `src/core/AcpClient.*` | ACP v1 client (JSON-RPC over stdio) and MCP-over-ACP server | `src/core/acp/` |
| `src/core/Chat.*` | `MessagesModel`, `ChatViewModel` (sessions, hub, MCP, persistence), `TerminalView` | `ui/viewmodels`, `core/{pool,bus,hub,connectors,chat}`, `ui/render` |
| `src/core/Features.*` | 16 ViewModels (Connectors … Channels) | One module per domain in `src/core/` |
| `src/core/Bots.*` | Catalog of the 15 native agents + bots (`bots/<id>.json`) | `core/agents` + `ui/viewmodels` |
| `src/core/AppItems.*` | App, Ui, Background, Updates, Attention, AgentFolders, Actions | Mostly UI; `core/updates`, `core/policy` |
| `src/core/ImageProviders.*`, `MarkdownSupport.*` | Rendering | `src/ui/render/` |
| `src/core/dev/`, `src/core/accounts/`, `src/core/workspace/`, `src/ui/dev/`, `ui/qml/features/dev/` | Dev mode: projects, sessions, team, GitHub, memory, spaces, cleanup (ADR-0022 to ADR-0026) | Unchanged |
| `src/core/goals/` | Continuous-goal engine: spec, graph/lanes, agent slots, bubblewrap sandbox, run store | Unchanged (moves under `zabotd` in F2) |
| `src/tools/zabotctl/` | `zabotctl goal` CLI | Unchanged |
| `ui/qml/` | 140 QML/JS files (frozen) | Unchanged |
| `ui/qmltypes/zabot_ui_qt.qmltypes` | Contract of the `Zabot` QML module | Unchanged |

## 5. Build, run and test

```bash
cmake -S . -B build -DCMAKE_PREFIX_PATH=/path/to/Qt/6.8.3/gcc_64 -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
ZABOT_DATA_DIR="$(mktemp -d)" ZABOT_SMOKE_TEST=1 QT_QPA_PLATFORM=offscreen ./build/zabot
ctest --test-dir build --output-on-failure
```

- **Goal engine and `zabotctl` only** (qtbase is enough): configure with `-DZABOT_BUILD_APP=OFF`.
- **Automated tests:** `tests/goals/` covers the continuous-goal engine. `tst_goalspec` is a unit test; `test_goal_loop.py` is end to end with the fake ACP agent `tests/fakes/fake_acp_agent.py`; `test_bench_probe.py` covers the benchmark harness's quota probe with the same fake. `tests/connectors/` covers the connector gate: `connector_gate_unit` needs qtbase only; `connector_chat` drives the chat view model with a fake agent and a fake app, and is built only where Qt Quick is installed (WebEngine is not needed). `tests/dev/` covers dev mode with fake agents, `gh`, GitHub MCP and memory: `dev_unit`, `workspace_unit`, `dev_sessions`, `dev_kill` (`kill -9` at random moments) and, where Qt Quick is installed, `dev_view`. `tests/ui/` covers the drawing of icons (`icons_unit`, needs Qt Quick).
- **CI:** [`.github/workflows/goals.yml`](.github/workflows/goals.yml) runs on every PR and every push to `main`: it builds the goal engine and `zabotctl` with qtbase only and `-DZABOT_WARNINGS_AS_ERRORS=ON` (`-Wall -Wextra -Wpedantic -Werror` on `src/core/goals` and `src/tools`), runs `ctest` with bwrap, and runs [`tools/check_docs.py`](tools/check_docs.py) (relative links, frontmatter, JSON Schemas, the example spec, `docs/ai/*.yaml`). The full QML app is not built in CI.
- **Docs check locally:** `pip install -r tools/requirements-docs.txt && python3 tools/check_docs.py`.
- **Benchmarks with real agents** (manual, spends provider quota): `bench/goals/run_bench.py`, see [`bench/goals/README.md`](bench/goals/README.md).
- **Rest of the code base:** the suite arrives in F0. Until then use the hooks `ZABOT_TEST_PROMPT`, `ZABOT_TEST_AUTOAPPROVE`, `ZABOT_TEST_ANSWER_CARD`, `ZABOT_TEST_QUIT_MS`, `ZABOT_TEST_SIDECAR_PROGRAM`, `ZABOT_TEST_UPDATE_*`, `ZABOT_TEST_LINK_WHATSAPP`, `ZABOT_TEST_SCREENSHOT` (see `src/main.cpp`).
- **Always** use a temporary `ZABOT_DATA_DIR` in tests (INV-15).

## 6. How to work here

1. Find the phase (`docs/plan/phases.md`) and the module (`docs/ai/modules.yaml`).
2. If the change contradicts an ADR or invariant, **stop** and propose an ADR using [`docs/adr/0000-template.md`](docs/adr/0000-template.md).
3. Follow the matching playbook in `docs/ai/playbooks/`.
4. Tests in the same PR: fake ACP agent for agent flows, QML surface audit, screenshots.
5. Update docs and catalogs in the same PR (INV-14), in English (INV-13).
6. One branch per task and conventional commits in English (`feat:`, `fix:`, `refactor:`, `test:`, `docs:`, `chore:`).

## 7. Definition of done

- [ ] Release build with no new warnings; the offscreen smoke test passes.
- [ ] The `goals` workflow is green: goal engine built with `-DZABOT_WARNINGS_AS_ERRORS=ON`, `ctest`, `tools/check_docs.py`.
- [ ] No diff in `ui/qml/`, or an ADR + before/after screenshots for EXT-1/EXT-2.
- [ ] QML surface audit and contract tests pass (from F0 on).
- [ ] Agent flows covered with the fake ACP agent; latency SLO targets within budget (from F1 on).
- [ ] UI thread never blocks (INV-04).
- [ ] Docs, `modules.yaml`, `events.yaml` and schemas updated, in English.
- [ ] No secrets, tokens, phone numbers, QR codes or account data in the diff.

## 8. Conventions

- **Stable IDs:** `INV-nn`, `P-nn`, `ADR-nnnn`, `F0–F3`, `AC-Fx-nn`, `R-nn`, `SLO-nn`, `EXT-n`. Never renumber; mark as superseded.
- **State markers:** **[exists]**, **[planned: Fx]**, **[proposed]**.
- **Absolute dates** (YYYY-MM-DD).
- **Names:** classes in CamelCase; tables and events in `snake_case` with a module prefix (`or_`, `ws_`, `po_`, `ev_`…); events shaped like `module.something_in_past_tense`.
- **Language:** docs, comments and commits in English; UI strings and user-facing messages in PT-BR (INV-13).

## 9. Do not

- Do not call LLM APIs directly for agent work (INV-01).
- Do not "improve" the look by editing the 140 QML files (INV-02).
- Do not open SQLite outside the core persistence layer (INV-05).
- Do not use a nested `QEventLoop`, `waitForFinished` or `QThread::msleep` on the main thread (INV-04).
- Do not add polling or `sleep` on the agent↔agent path (INV-10).
- Do not read or write `~/.local/share/zabot` in tests (INV-12, INV-15).
- Do not commit secrets, phone numbers, QR codes, `connectors/secrets.json` or database dumps.
- Do not write new documentation in Portuguese (INV-13).
