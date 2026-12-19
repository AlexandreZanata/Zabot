---
id: ADR-0001
title: Split the UI and the core (zabotd) in two steps
status: accepted
date: 2026-12-18
related: [ADR-0006, arch-overview, arch-ui, INV-03, INV-04]
supersedes: null
---

# ADR-0001 — Split the UI and the core (`zabotd`) in two steps

## Context
- `src/main.cpp` creates 28 context objects in the same process as the UI and wires them together through pointers.
- The UI thread does synchronous IO: nested `QEventLoop` and `waitForFinished` in `src/core/Features.cpp`, SQLite opened on every call in `src/core/Chat.cpp:519`.
- 24/7 routines and channels keep Qt Quick + WebEngine alive (`Background.keepRunning`).
- Updating the app kills the turns in progress.
- The process that holds secrets also renders arbitrary web pages.

## Decision
1. **F0–F1:** modular monolith. Extract `libzabotcore` (no QtGui) with the asynchronous `CoreApi` interface (commands + events with `seq`). The ViewModels talk only to `CoreApi` + `ClientStore`; the implementation is `InProcessCore`.
2. **F2:** `zabotd` process (`libzabotcore` + `RpcServer`) under systemd --user. The UI uses `RemoteCore` (ADR-0006). `ZABOT_INPROC=1` keeps the in-process mode for tests. `flock` on `core.lock` guarantees one core per user.
3. **Staying in the UI:** `App`, `Ui`, `Avatars`, `Markdown`, `Actions`, `Attention`, `Browsers` and the clipboard.

## Consequences
- **Benefits:**
  - tasks survive the UI being closed or hanging;
  - headless/devbox mode;
  - updates with draining, without killing turns;
  - secrets kept out of the process that runs Chromium;
  - multi-client (CLI, editors via ACP, remote UI).
- **Costs:** protocol and versioning; client-side cache for the synchronous QML getters; two binaries to debug.
- **Invariants:** reinforces INV-03 and INV-04; creates the need for contract tests running against both transports.

## Alternatives considered
| Alternative | Why not |
|---|---|
| Permanent monolith | Loses resuming without the UI, headless mode, updates without killing turns and secret isolation |
| Split right away in F0 | High risk: refactoring and protocol at the same time, without a stabilized boundary |
| System daemon (root, multi-user) | Would require privilege separation; the per-user daemon keeps uid-based security |

## Verification
- AC-F0-02: ViewModels without direct IO access.
- AC-F2-01 and AC-F2-02: tasks keep running without the UI; reconnection resumes from `seq`.
- The contract suite passes with `InProcessCore` and `RemoteCore`.
