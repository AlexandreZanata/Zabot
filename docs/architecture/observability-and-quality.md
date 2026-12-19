---
id: arch-quality
title: Observability and quality
status: current
updated: 2026-12-18
related: [INV-02, INV-03, INV-04, INV-10, INV-15, SLO-01, SLO-07]
---

# Observability and quality

## 1. Logs

- **Categories:** one `QLoggingCategory` per module (`zabot.acp`, `zabot.pool`, `zabot.bus`, `zabot.router`, `zabot.orch`, `zabot.store`, `zabot.policy`, `zabot.sandbox`…).
- **Destination:**
  - under systemd: journald (`sd_journal_send`) with the fields `ZABOT_RUN_ID`, `ZABOT_TASK_ID`, `ZABOT_AGENT`, `ZABOT_SESSION`, `ZABOT_PRINCIPAL`;
  - outside it: `<data>/logs/zabotd.jsonl` with rotation.
- **ACP protocol:** per-session log (the `logPath` parameter of `AcpClient` already exists), with secret redaction (INV-09).
- **Query:** `zabotctl logs --task <id>` / `--run <id>`.

## 2. Tracing and metrics

- **Spans:** run → task → turn → tool call → handoff, recorded locally (`te_*`). Optional OTLP export (F3).
- **Metrics already in the schema:** `te_turn_metrics` (TTFT, duration, effects, context tokens), `te_task_usage` (cost), `te_agent_history`. **New:** `te_handoffs` (SLO-02/04).
- **Remote telemetry:** opt-in, **off by default**, lockable by the managed policy. Crash dumps stay local; the user is the one who exports them.

## 3. Tests

| Level | Tool | Covers | Phase |
|---|---|---|---|
| Unit | QTest (`tests/unit/`) | Scheduler, router (strategies, circuit breaker), policy engine, cron, migrations, `WorktreeManager` on temporary repositories | F0+ |
| Protocol contract | `tests/contract/protocol/` + JSON Schema | Every core-rpc method and event and every hub tool; the same suite runs against `InProcessCore` and `RemoteCore` | F0 (schemas), F2 (remote) |
| QML surface audit | `tests/contract/qml_surface/` | Every `Object.member` used in QML exists in the `QMetaObject`; every delegate `required property` exists in `roleNames()` | F0 |
| Fake ACP | `tests/fakes/fake-acp-agent/` | JSONL scripts: chunks, tools, permission, crash mid-turn, slowness, `loadSession` yes/no | F0 |
| Latency | `tests/perf/` with the fake ACP | SLO-01 to SLO-04 (p95 over 1,000 iterations); fails CI if over budget | F1 |
| Fake sidecar | `tests/fakes/fake-sidecar/` (formalizes `ZABOT_TEST_SIDECAR_PROGRAM`) | WhatsApp/Telegram/Discord channels | F0 |
| Sandbox | `tests/integration/sandbox/` | Writing outside the worktree, reading `~/.ssh`, network outside the allowlist: all denied | F1 |
| Offscreen/Xvfb UI | Qt Quick Test + `FakeCore` (`tests/ui/`) | Main pages × dark/light theme × scale 1.0/1.25, with fixed fonts and screenshot comparison with tolerance | F0 |
| Real agents | Nightly, optional | Claude Code, Codex, OpenCode and Gemini with test accounts; the `ZABOT_TEST_*` hooks become test cases | F1 |

General rule: every test uses a temporary `ZABOT_DATA_DIR` (INV-15).

## 4. Protecting the 140 QML files (INV-02, INV-03)

1. **Surface audit:** the QML directly accesses 359 distinct members of the 28 context objects (count of `Object.member` on 2026-12-18). Indirect accesses (e.g. a channel passed as a property) are covered by type introspection. Today a removed member only shows up as `undefined` at runtime; the audit turns that into a build failure.
2. **QML warnings as errors in tests:** `ReferenceError`, `TypeError`, `Unable to assign`, binding loop.
3. **Reference screenshots** versioned in `tests/ui/baseline/`.
4. **CI gate:** a diff in `ui/qml/**` requires the `qml-justified` label + ADR + before/after screenshots.
5. **Optional (F0):** register the objects with `qmlRegisterSingletonInstance("Zabot", 1, 0, …)` so that `qmllint` can see the types. Today they are context properties invisible to the linter, and CMake uses `QT_QML_SKIP_CACHEGEN`. This only goes in if the audit and the screenshots prove equivalence.

## 5. UI thread health (SLO-07)

- **In debug:** a 10 ms heartbeat timer measures the event loop lag; any lag above 50 ms is logged with a stack trace.
- **In CI:** grep blocks `QEventLoop`, `waitForFinished`, `waitForReadyRead` and `QThread::msleep` in `src/ui/`.
- **Known spots to remove in F0:** nested `QEventLoop` in `src/core/Features.cpp` (lines 433, 455, 536, 4840, 4970), `waitForFinished(10000)` (line 1985), `QThread::msleep` (line 7544) and SQLite opened on the UI thread (`src/core/Chat.cpp:519`).

## 6. CI (F0)

- **Build:** cached Qt 6.8.3 (aqt), Release and Debug with ASan/UBSan.
- **Tests:** `ctest` with `QT_QPA_PLATFORM=offscreen`.
- **Lints:** `qmllint`, QML surface audit, validation of `docs/ai/*.yaml` and `docs/protocol/schemas/*.json`, secret scanning, grep for the forbidden patterns.

| Rule | Blocked patterns (grep in `src/`) |
|---|---|
| INV-01 | Inference routes: `/v1/messages`, `/v1/chat/completions`, `/v1/responses`, `:generateContent`, `:streamGenerateContent`; LLM SDKs. Usage queries (`/api/oauth/usage`, `wham/usage`, `usage-summary`) are allowed |
| INV-04 | `QEventLoop`, `waitForFinished`, `waitForReadyRead`, `waitForStarted`, `QThread::msleep`/`sleep` in `src/ui/` |
| INV-05 | `QSqlDatabase`, `sqlite3_open` outside `src/core/store/` |
| ADR-0002 | Hardcoded paths `/opt/zabot/` and `.local/share/zabot` outside `src/core/store/legacy/` |
