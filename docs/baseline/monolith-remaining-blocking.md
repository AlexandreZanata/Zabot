---
id: baseline-monolith-blocking
title: Monolith remaining blocking calls and direct SQLite inventory
status: current
updated: 2026-12-21
---

# Monolith Remaining Blocking Calls and Direct SQLite Inventory

This inventory tracks the remaining `INV-04` (UI-thread blocking) and `INV-05`
(direct SQLite access outside `StoreWriter`) sites in the legacy monolith
(`src/core/Features.cpp` and `src/core/Chat.cpp`). Because the current build host
provides `qtbase` only (no `Qt6Qml`/`Qt6WebEngineQuick`), `-DZABOT_BUILD_APP=ON`
cannot be compiled or screenshot-verified here; `ApprovalsViewModel` has been
prepared with optional `CoreApi*` delegation so it stops opening SQLite directly
when bound to `RemoteCore` or `InProcessCore`.

## `src/core/Features.cpp` (~7.7k lines)

- **Nested `QEventLoop`:** lines 436, 458, 539, 4882, 5012 (`QNetworkReply::finished` waits).
- **Synchronous `waitForFinished`:** lines 1988, 2541, 2548, 2674, 5947, 6063.
- **`QThread::msleep`:** line 7586 (120 ms sleep).
- **Direct `QSqlDatabase`:** lines 917–932 (`runDb`), callers at 1077, 1127, 1153, 1226, 1382, 1402, 1428, 1464, 1504, 1527; also 2399–2417, 2717–2734, 5370–5411.
- **`ApprovalsViewModel`:** lines 3375–3450 — routes `reloadRules()` / `removeRule()` via `CoreApi` (`policy/rules`, `policy/remove`) when `setCoreApi()` is bound, falling back to `zabot::store::Database` only when unbound in legacy standalone mode.

## `src/core/Chat.cpp` (~3.5k lines)

- **Direct `QSqlDatabase`:** line 29 include, lines 539–554 (`withChatDb`), callers starting at lines 586, 596, 621+.

## Next Migration Step (when Qt 6.8.3 full is installed)

1. Convert each `QEventLoop` site to asynchronous `QNetworkReply::finished` callbacks.
2. Replace `waitForFinished` calls with `QProcess::finished` signals.
3. Replace `QThread::msleep` with `QTimer::singleShot`.
4. Route `withChatDb` and `runDb` through `RemoteCore` (`CoreApi`) and drop `Qt6::Sql` from `zabot`.
