---
id: arch-quality
title: Observability and quality
status: current
updated: 2026-12-22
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
| Continuous goal | `tests/goals/tst_goalspec.cpp` (QTest), `tests/goals/test_goal_loop.py` and `tests/goals/test_bench_probe.py` with `tests/fakes/fake_acp_agent.py` | `goal.json` validation; the goal loop end to end (lanes, failover, stop/resume, timeouts, sandbox escape, protected paths and planted bytecode); the benchmark harness's quota probe | exists, in CI (`goals`) |
| Dev mode | `tests/dev/` with `tests/fakes/{fake_dev_agent,fake_gh,fake_github_mcp,fake_memory}.py` | `dev_unit` (accounts, spaces, launch, GitHub classification), `workspace_unit` (each check of the receipt broken alone, slots, scan), `dev_sessions` (conversation, team, leases, delivery, memory, approvals, reopening), `dev_kill` (`kill -9` at random moments loses nothing), `dev_view` (the `Dev` object with two sessions streaming, UI thread stopped for at most 50 ms; needs Qt Quick) | exists; all but `dev_view` in CI |
| Icons | `tests/ui/tst_icons.cpp` | `icons_unit`: the planets stay round and logos keep their shape, as Qt draws them (needs Qt Quick) | exists; not in CI |
| Real agents | Nightly, optional | Claude Code, Codex, OpenCode and Gemini with test accounts; the `ZABOT_TEST_*` hooks become test cases | F1 |

General rule: every test uses a temporary `ZABOT_DATA_DIR` (INV-15).

## 4. Protecting the 140 QML files (INV-02, INV-03)

1. **Surface audit:** the QML directly accesses 359 distinct members of the 28 context objects (count of `Object.member` on 2026-12-18). Indirect accesses (e.g. a channel passed as a property) are covered by type introspection. Today a removed member only shows up as `undefined` at runtime; the audit turns that into a build failure.
2. **QML warnings as errors in tests:** `ReferenceError`, `TypeError`, `Unable to assign`, binding loop.
3. **Reference screenshots** versioned in `tests/ui/baseline/`.
4. **CI gate:** a diff in `ui/qml/**` requires the `qml-justified` label + ADR + before/after screenshots.
5. **Optional (F0):** register the objects with `qmlRegisterSingletonInstance("Zabot", 1, 0, …)` so that `qmllint` can see the types. Today they are context properties invisible to the linter, and CMake uses `QT_QML_SKIP_CACHEGEN`. This only goes in if the audit and the screenshots prove equivalence.

## 5. UI thread health (SLO-07)

- **Dev mode:** the core runs in its own thread (`client::LocalCore`), so git, network and processes never run in the UI thread.
- **In debug:** a 10 ms heartbeat timer measures the event loop lag; any lag above 50 ms is logged with a stack trace.
- **In CI:** grep blocks `QEventLoop`, `waitForFinished`, `waitForReadyRead` and `QThread::msleep` in `src/ui/`.
- **Known spots to remove in F0:** nested `QEventLoop` in `src/core/Features.cpp` (lines 433, 455, 536, 4840, 4970), `waitForFinished(10000)` (line 1985), `QThread::msleep` (line 7544) and SQLite opened on the UI thread (`src/core/Chat.cpp:519`).

## 6. CI

**[exists]** [`.github/workflows/goals.yml`](../../.github/workflows/goals.yml), on every pull request and every push to `main` (GitHub-hosted `ubuntu-24.04`):

| Job | What it does |
|---|---|
| `build-and-test` | Qt 6.8.3 qtbase only (aqt through `jurplel/install-qt-action`, cached), `bubblewrap`, `git`, Python 3. Configure with `-DZABOT_BUILD_APP=OFF -DZABOT_WARNINGS_AS_ERRORS=ON`, build, `ctest` (goals, orchestrator, enterprise, router, connectors and dev mode). `goals_e2e` runs in 4 parts (`goals_e2e_1` to `goals_e2e_4`), so that `ctest -j` finishes sooner. |
| `docs` | [`tools/check_docs.py`](../../tools/check_docs.py): relative links and `#anchors`; frontmatter (required keys, `status`, dates, unique ids, `related`, `schema`); validity of `docs/protocol/schemas/*.json` and their local `$ref`s; `docs/examples/**/goal.json` against `goal-spec.schema.json`; `docs/ai/*.yaml` parse with no duplicate keys. |

- **Warnings as errors:** `ZABOT_WARNINGS_AS_ERRORS` (CMake option, off by default) adds `-Wall -Wextra -Wpedantic -Werror` to the engine, core, dev mode and tools sources (`ZABOT_STRICT_SOURCES` in `CMakeLists.txt`). The monolith, `AcpClient.cpp` and moc output keep the default flags.
- **Sandbox on the runner:** Ubuntu 24.04 restricts unprivileged user namespaces through AppArmor. The job lifts that restriction (`kernel.apparmor_restrict_unprivileged_userns=0`) and probes bwrap with the engine's flags. If bwrap still cannot create namespaces, the job removes it, emits a warning and says so in the job summary: goal runs are then unsandboxed and `test_sandbox_blocks_escape_attempts` is skipped.
- **Locally:** the same configure, build and `ctest` commands; the docs check is `pip install -r tools/requirements-docs.txt && python3 tools/check_docs.py`.

**[planned: F0]** The rest of the pipeline:

- **Build:** the full app, Release and Debug with ASan/UBSan.
- **Tests:** `ctest` with `QT_QPA_PLATFORM=offscreen`.
- **Lints:** `qmllint`, QML surface audit, secret scanning, docs-language lint (ADR-0011), grep for the forbidden patterns.

| Rule | Blocked patterns (grep in `src/`) |
|---|---|
| INV-01 | Inference routes: `/v1/messages`, `/v1/chat/completions`, `/v1/responses`, `:generateContent`, `:streamGenerateContent`; LLM SDKs. Usage queries (`/api/oauth/usage`, `wham/usage`, `usage-summary`) are allowed |
| INV-04 | `QEventLoop`, `waitForFinished`, `waitForReadyRead`, `waitForStarted`, `QThread::msleep`/`sleep` in `src/ui/` |
| INV-05 | `QSqlDatabase`, `sqlite3_open` outside `src/core/store/` |
| ADR-0002 | Hardcoded paths `/opt/zabot/` and `.local/share/zabot` outside `src/core/store/legacy/` |
