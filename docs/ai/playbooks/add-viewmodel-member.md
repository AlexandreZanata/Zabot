---
id: playbook-viewmodel
title: Add or change a ViewModel member without breaking QML
status: current
updated: 2026-12-18
related: [arch-ui, INV-02, INV-03, INV-04]
---

# Playbook: ViewModel member

**Golden rule:** QML does not change (INV-02). C++ is what adapts.

## Before you start

1. Find out who uses the member: `grep -rn "Object.member" ui/qml/`. Include indirect accesses (e.g. `channel.numbers()` when the channel is passed as a property).
2. Check the type QML expects (bindings, `required property`, return value used in `if`/`for`).

## Allowed

- **Add** a new property, method or signal. Current QML ignores what it does not use.
- **Add a new role** to a model (e.g. `ActivityItemsModel`) for new screens in `ui/qml/features/tasks/`.
- **Swap the implementation** behind a member (e.g. read from `ClientStore` instead of disk), keeping the name, type, notify signal and semantics.

## Not allowed

- Rename, remove or change the type of a member used by QML (INV-03).
- Turn a synchronous getter into an asynchronous one. Use `ClientStore` to answer immediately (`docs/architecture/ui-and-qml-contracts.md` §2).
- Do IO on the UI thread inside the getter (INV-04).

## Steps

1. Implement it in the ViewModel (today in `src/core/*`; target in `src/ui/viewmodels/`).
2. If the data comes from the core, expose it in the snapshot and in the events (`docs/protocol/core-rpc.md`, `docs/ai/events.yaml`).
3. Emit the correct `NOTIFY` signal, or increment `revision` when the object already uses that pattern.
4. **Tests:**
   - surface audit (the member appears in the `QMetaObject` with the right type);
   - offscreen QML test of the affected screen;
   - unchanged screenshot.

## Done when

- [ ] `git diff --stat ui/qml/` empty (or EXT-1/EXT-2 with an ADR).
- [ ] Surface audit and screenshots green.
