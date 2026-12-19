---
id: playbook-extract-service
title: Extract a service from the monolith (Phase 0)
status: current
updated: 2026-12-18
related: [ADR-0001, ADR-0007, arch-ui, INV-03, INV-04, INV-05]
---

# Playbook: extract a service from the monolith

**F0 goal:** move domain logic and IO out of the ViewModels without changing behavior or QML.
**Suggested order:** `store` → `chat` → `rooms` → `routines` → `connectors` → `agents` → `channels` → `usage` → `terminal` → `updates` → `hub`.

## Steps (one service per PR)

1. **Map** in `docs/ai/modules.yaml` (`source:`) the functions and members to move. List the affected QML members with `grep -rn "<Object>\." ui/qml/`.
2. **Characterization tests first:** before moving anything, write tests that capture the current behavior. Use the `ZABOT_TEST_*` hooks and the fake ACP agent with a temporary `ZABOT_DATA_DIR`.
3. **Create the service** in `src/core/<module>/`:
   - no `QtGui`/`QtQuick`;
   - asynchronous API (signals or futures);
   - IO on a worker thread;
   - persistence through `store`.
4. **Expose it through `CoreApi`** (command or query) and publish events (`docs/ai/events.yaml`).
5. **Turn the ViewModel into an adapter.** Same surface (INV-03); getters read from `ClientStore`; commands call `CoreApi`.
6. **Remove the dead code** from the old file (`Features.cpp`/`Chat.cpp`). Also remove the known UI blockers in that section (nested `QEventLoop`, `waitForFinished`, `msleep`).
7. **Update** `modules.yaml` (`state`, `source`) and `CMakeLists.txt` (`zabotcore` library).

## Done when

- [ ] Characterization tests and QML surface audit green.
- [ ] No diff in `ui/qml/`.
- [ ] No database or network access on the UI thread in the migrated section.
- [ ] `modules.yaml` updated.
