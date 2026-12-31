# Live RSI Performance & Hard Suite Report — Cycle 3 (2026-12-30)

> Full Cycle 3 validation of Zabot's RSI orchestrator ([ADR-0027](../adr/0027-dynamic-rsi-loop-and-model-pool.md)) using the [self-evolution harness](../architecture/self-evolution.md) (`tools/self_evolve.py`, `bench/rsi/suite.json`) with real OpenCode sessions (`opencode-go/deepseek-v4.1-flash` and `opencode/deepseek-v4.1-flash-free`, `--auto-profile value`) inside `bwrap` + `zabot-sandbox` (`INV-01`, `INV-07`, `INV-15`).

## Performance & Engine Optimizations (Cycle 3)

| # | Optimization | Summary |
|---|---|---|
| 1 | **Warm reusable-slot ACP pooling** | Added `AcpClient::startFreshSession()`, `AgentPool` `SessionConfig::freshSession` (with 1 cold-start fallback retry), and `OrchestratorEngine::m_idleWarmSlots` (`slot-N\|<profile>\|<effort>` keys holding the slot `flock` while the live ACP process stays warm, resetting the worktree with `git reset --hard <baseRev> && git clean -fd` on reuse, evicting on profile/effort change, and releasing on `idle_ttl` and after `m_pool.shutdownAll()` in `finishRun()`). Verified real `opencode acp` supports multiple `session/new` calls on one live process with no cross-task history leaks. |
| 2 | **Async-first RSI orchestrator prompt** | Updated RSI `orchestratorSystemPrompt()` rule 6 to dispatch tasks via `task_create` and immediately end the turn (event-driven wakeup on wave completion, `INV-10`), and raised `toolTaskWait` timeout cap from `60 s` to `300 s`. |
| 3 | **Serialized metric measurement queue** | Added `RsiConfig::serializeMetrics` (default `true`) and `OrchestratorEngine::m_metricQueue` / `drainMetricQueue()` gating `maybeWakeOrchestrator()` and `finishRsiWaveAndContinue()` so CPU-sensitive timing benchmarks (`primes`, `pairs`) never contend during measurement. |
| 4 | **Warm-pool & performance telemetry** | Extended `tools/self_evolve.py` with `aggregate_perf()` (`measured_tasks`, `warm_tasks`, `warm_rate_pct`, `total_tokens`, `avg_first_event_ms`, `avg_dispatch_us`) and added `Orch`, `Warm%`, and `Tokens` columns to the Markdown report table. |
| 5 | **Config flags** | Added `RsiConfig::warmSlots` (default `true`) and `RsiConfig::serializeMetrics` (default `true`), covered in `tst_orchestrator.cpp`. |

## Before / After Comparison (`steps`, Real OpenCode DeepSeek Flash 4.1)

| Metric | Cycle 1 (`steps`) | Cycle 3 (`steps`) | Delta |
|---|---|---|---|
| **Status / Metric** | `goal_met` (`30 -> 15`) | `goal_met` (`30 -> 15`, ind `15.0`) | Verified |
| **Waves** | `5` *(reported `4` before off-by-one fix)* | `5` | Accurate |
| **Orchestrator turns** | `5` *(polling)* | **`5`** *(async-first, 1/wave)* | Event-driven |
| **Warm worker reuse (`Warm%`)** | `0%` (`0/5`) | **`60%` (`3/5`)** | **Real `opencode acp` reuse** |
| **Dispatch latency (cold vs warm)** | — | `628–781 µs` → **`92–207 µs`** | **~5× faster dispatch** |
| **First event latency (cold vs warm)** | — | `1955–2125 ms` → **`1275–1430 ms`** | **~675 ms saved/wave** |
| **Wall time** | `118.77 s` | **`81.28 s`** | **`-37.49 s` (`-31.6%`)** |
| **Fitness** | `980/1000` *(batch)* | **`1000/1000`** | **`+20`** |

Per-wave breakdown for Cycle 3 `steps`:

| Wave | Task | Profile | Warm | First Event (ms) | Dispatch (µs) | Duration (ms) | Tokens | Metric |
|---|---|---|---|---|---|---|---|---|
| 1 | `t1-05a18f` | `opencode-go-deepseek-v4-1-flash` | `false` | `2125` | `628` | `26253` | `104957` | `27` |
| 2 | `t2-b1fbca` | `opencode-go-deepseek-v4-1-flash` | `false` | `1955` | `781` | `8600` | `44428` | `24` |
| 3 | `t3-5fb106` | `opencode-go-deepseek-v4-1-flash` | **`true`** | **`1389`** | **`207`** | `8114` | `34783` | `21` |
| 4 | `t4-2ed5cf` | `opencode-go-deepseek-v4-1-flash` | **`true`** | **`1430`** | **`92`** | `5792` | `35261` | `18` |
| 5 | `t5-3be975` | `opencode-go-deepseek-v4-1-flash` | **`true`** | **`1275`** | **`106`** | `14039` | `65863` | `15` |

## Live Hard Suite Results (3 Batteries, 7 Scenarios)

Pool: `opencode-go/deepseek-v4.1-flash`, `opencode/deepseek-v4.1-flash-free` (`--auto-profile value`, `bwrap` + `zabot-sandbox`).

| Battery | Scenario | Baseline | Target | Reported Best | Independent Metric | Status (rc) | Waves | Orch | Kept/Disc | Warm% | Tokens | Avg First Event (ms) | Avg Dispatch (µs) | Time (s) | Verify | Anomalies |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| B1 | `primes` | `749.532` | `2.0` | `1.039` | `1.01` | `goal_met` (`0`) | `1` | `1` | `1/0` | `0%` | `38899` | `3624.0` | `565.0` | `41.19` | `OK` | none |
| B1 | `pairs` | `604.002` | `1.5` | `0.989` | `0.999` | `goal_met` (`0`) | `1` | `1` | `1/0` | `0%` | `79020` | `2136.0` | `787.0` | `76.98` | `OK` | none |
| B1 | `lru` | `9` | `0` | `0` | `0.0` | `goal_met` (`0`) | `1` | `1` | `1/0` | `0%` | `38943` | `1980.0` | `737.0` | `24.0` | `OK` | none |
| B2 | `aggregation` | `7` | `0` | `0` | `0.0` | `goal_met` (`0`) | `1` | `1` | `1/0` | `0%` | `40369` | `2100.0` | `505.0` | `26.14` | `OK` | none |
| B2 | `csv` | `9` | `0` | `0` | `0.0` | `goal_met` (`0`) | `1` | `1` | `1/0` | `0%` | `52595` | `2071.0` | `498.0` | `30.92` | `OK` | none |
| B3 | `steps` | `30` | `15` | `15` | `15.0` | `goal_met` (`0`) | `5` | `5` | `5/0` | **`60%`** | `285292` | **`1634.8`** | **`362.8`** | **`81.28`** | `OK` | none |
| B3 | `routes-hard` | `434258` | `44800` | `43489` | `43489.0` | `goal_met` (`0`) | `1` | `1` | `1/0` | `0%` | `125559` | `2489.0` | `615.0` | `192.32` | `OK` | none |

- **Fitness:** **`1000/1000`** on all 3 batteries (`B1`, `B2`, `B3`), **`7/7` verified `goal_met`**, **`0` anomalies**.
- **Single-wave wins (`primes`, `pairs`, `lru`, `aggregation`, `csv`, `routes-hard`):** both declared pool models (`opencode-go/deepseek-v4.1-flash` and `opencode/deepseek-v4.1-flash-free`) competed in parallel across isolated slots; losers were cancelled cleanly on `goal_met` (e.g., `routes-hard` hit `43489` vs target `44800` via `t2-394c49` on `opencode/deepseek-v4.1-flash-free`).
- **Warm reuse note (`steps` Wave 2):** `Warm%` was `60%` (`3/5`, Waves 3–5) because Wave 2 differed from Wave 1 in the pool key `(slot, profile, effort)` and triggered a clean eviction + cold start before Waves 3–5 reused the same warm process.

## Bugs Found & Fixed in Cycle 3

| # | Bug / Root Cause | Fix | Verification |
|---|---|---|---|
| 1 | **CI failure on `1cd18be` — `dev_sessions_2` (`TstSession::deliversFromACopyAndDeletesIt`, `tests/dev/tst_session.cpp:477`):** `DevSession::onTurnFinished()` launched an untracked async `checkpoint()` worker right before `onIdle()`. Calling `sessions/close` (or `finishDelivery()`) immediately afterward could race with `checkpoint()` on the same slot (`zabot-slot-1`); if `discardIdleSlot()` failed with `"em uso por ..."`, `DevSession::close()` silently ignored `-1` and replied OK, leaving the linked worktree with detached `HEAD = commit` so `git gc --prune=now` could never prune `commit`. | Tracked in-flight checkpoints in `DevSession` (`m_checkpointsInFlight`, `m_afterCheckpoint`, `m_closing`, `runAfterCheckpoints()`), deferred both `finishDelivery()` and `close()` behind active checkpoints (guarding callbacks with `QPointer<DevSession>`), logged `qWarning` when `discardIdleSlot()` fails in `close()`, added one `waitUntilUnused` retry on transient `"em uso por ..."` in `Slots.cpp::discardIdleSlot()`, and asserted `b.slotFolders() == 0` right after `sessions/close` in `tst_session.cpp`. | 6/6 dev/workspace tests passed (`dev_unit`, `workspace_unit`, `dev_sessions_1..3`, `dev_kill`) and 5/5 consecutive `deliversFromACopyAndDeletesIt` runs passed (~1.38 s each). |
| 2 | **Warm ACP worker `cwd` conflict with `Slots.cpp`:** `workspace::takeSlot()` refuses to reuse a slot whose folder still contains a live process's `cwd`, which caused Wave 2 of `test_hill_climb` to fail when a warm worker remained alive after `releaseSlot()`. | Added `OrchestratorEngine::m_idleWarmSlots` to retain the slot `flock` while its warm ACP worker stays alive, resetting cleanly with `git reset --hard <baseRev> && git clean -fd` on reuse and releasing after `m_pool.shutdownAll()` in `finishRun()`. | `tests/orchestrator/test_rsi_e2e.py` asserts Wave 2 has `usage.warm == True`, **same OS PID**, and **different `sid`** (passed). |
