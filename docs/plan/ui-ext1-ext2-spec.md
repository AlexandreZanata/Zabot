---
id: plan-ui-ext1-ext2
title: EXT-1 and EXT-2 UI extension specification
status: current
updated: 2026-12-21
---

# EXT-1 and EXT-2 UI Extension Specification

> **INV-02 gate:** None of the 140 frozen files under `ui/qml/` may be edited without
> compiling `-DZABOT_BUILD_APP=ON` with Qt 6.8.3 full (`Qt6Qml`, `Qt6Quick`,
> `Qt6WebEngineQuick`, `Qt6PdfQuick`) and attaching before/after screenshots.
> Headless proxy models backing these views already exist in
> [`src/ui/viewmodels/EnterpriseProxies.h`](../../src/ui/viewmodels/EnterpriseProxies.h).

## EXT-1 — "Tarefas" (Tasks) Area

- **Anchor file:** `ui/qml/Main.qml` (areas line 23, command palette line 350, area `Loader` line 589).
- **Proxy object:** `zabot::ui::TasksProxy` + `zabot::ui::AutoRouterProxy` (bound via `CoreApi`).
- **Required views (PT-BR default, EN via `Translator`):**
  1. Active runs and task DAG list (`TasksProxy.runs`), status badges, and `stopGoal(runId, reason)` button.
  2. Auto router selector (`AutoRouterProxy.mode`): `free_first`, `value`, `balanced`, `performance`, `fastest`, `budget_guard`.
  3. `allow_models` visual filter (`AutoRouterProxy.allowModels`) and live quota headroom sliders (`pushQuotaWindow`).
  4. Savings receipt card (`AutoRouterProxy.savings`: decisions, escalations, average estimated savings %).
  5. Artificial Analysis and benchmark source attribution footer (`AutoRouterProxy.attributions`).

## EXT-2 — "Alterações" (Changes) Panel

- **Anchor file:** `ui/qml/features/bots/ToolsPanel.qml` (entries line 57, page map in `open()` line 66).
- **Proxy object:** `zabot::ui::ChangesProxy`.
- **Required views:**
  1. Monospace unified diff viewer bound to `ChangesProxy.activeDiff`.
  2. Checkpoint timeline bound to `ChangesProxy.checkpoints` with one-click undo (`requestUndoCheckpoint(checkpointId)`).

## Screenshot Verification Checklist (run when Qt 6.8.3 full is installed)

- [ ] Build with `-DZABOT_BUILD_APP=ON -DCMAKE_BUILD_TYPE=Release` and zero new warnings.
- [ ] Run offscreen smoke test (`ZABOT_SMOKE_TEST=1 QT_QPA_PLATFORM=offscreen ./build/zabot`).
- [ ] Capture `before-ext1.png`, `after-ext1.png`, `before-ext2.png`, `after-ext2.png`.
- [ ] Verify all 28 legacy context objects remain unchanged (`INV-03`).
