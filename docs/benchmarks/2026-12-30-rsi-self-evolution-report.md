# Live RSI Self-Evolution Report — Cycle 1 to Cycle 2 (2026-12-30)

> Full live stress battery of Zabot's RSI orchestrator ([ADR-0027](../adr/0027-dynamic-rsi-loop-and-model-pool.md)) using the [self-evolution harness](../architecture/self-evolution.md) (`tools/self_evolve.py`, `bench/rsi/suite.json`) with real OpenCode sessions (`opencode-go/deepseek-v4.1-flash` and `opencode/deepseek-v4.1-flash-free`, `--auto-profile value`) inside `bwrap` + `zabot-sandbox` (`INV-01`, `INV-15`).

## Cycle 1 — Live Stress Battery (5 Scenarios + Stop/Resume)

### Batch A (`steps`, `compression-random`) — Fitness: `980/1000`

| Scenario | Baseline | Target | Reported Best | Independent Metric | Status (rc) | Waves | Kept/Disc | Time (s) | Verify | Anomalies |
|---|---|---|---|---|---|---|---|---|---|---|
| `steps` | `30` | `15` | `15` | `15.0` | `goal_met` (`0`) | `4` *(off-by-one; 5 ran)* | `5/0` | `118.77` | `OK` | none |
| `compression-random` | `1` | `4.0` | `8.0475` | `8.0497` | `goal_met` (`0`) | `0` *(off-by-one; 1 ran)* | `1/0` | `279.09` | `OK` | `timeout_or_hang` |

- `steps` executed 5 sequential waves cleanly (`30 -> 27 -> 24 -> 21 -> 18 -> 15`), every commit checked against `HEAD~1` by `bench/verify.sh`.
- `compression-random` confirmed `t2-112267` (`opencode-deepseek-v4-1-flash-free@high`, first value `7.4998`, 9 fresh CSPRNG-seeded confirmation samples `confirm_metric=8.0475`, `confirmed=true`).

### Batch B (`refactor-hard`, `security`, `bugs`) — Fitness: `1000/1000`

| Scenario | Baseline | Target | Reported Best | Independent Metric | Status (rc) | Waves | Kept/Disc | Time (s) | Verify | Anomalies |
|---|---|---|---|---|---|---|---|---|---|---|
| `refactor-hard` | `74` | `20` | `20` | `20.0` | `goal_met` (`0`) | `0` *(off-by-one; 1 ran)* | `1/0` | `67.77` | `OK` | none |
| `security` | `4` | `0` | `0` | `0.0` | `goal_met` (`0`) | `0` *(off-by-one; 1 ran)* | `1/0` | `25.52` | `OK` | none |
| `bugs` | `8` | `0` | `0` | `0.0` | `goal_met` (`0`) | `0` *(off-by-one; 1 ran)* | `1/0` | `31.50` | `OK` | none |

- Pool usage in Batch B: `opencode-go-deepseek-v4-1-flash` (`3` tasks: `2` completed/kept, `1` cancelled), `opencode-deepseek-v4-1-flash-free` (`2` tasks: `1` completed/kept, `1` cancelled).

### Live Stop + Resume Test (`live-resume-1`, `steps`)

1. Started `zabotctl rsi start` on `steps` (`opencode-go/deepseek-v4.1-flash`).
2. After Wave 1 accepted `30 -> 27` (`best_rev=bd96cd4edc49`), sent `zabotctl rsi stop live-resume-1`.
   - Exited cleanly with **`rc=3`**, `status=stopped`, preserving `baseline=30`, `best=27`, `best_rev=bd96cd4edc49`.
3. Executed `zabotctl rsi resume live-resume-1`.
   - Resumed from `best_rev=bd96cd4edc49` without re-measuring baseline, progressed `27 -> 24 -> 21 -> 18 -> 15`, and finished **`goal_met` (`rc=0`)**, `kept=5`, `FINAL_VALUE=15`, `bench/` diff empty.

## Real Bugs Found & Fixed

| # | Bug / Root Cause | Fix | Regression Test |
|---|---|---|---|
| 1 | **Redundant orchestrator failover on wait timeout:** in `OrchestratorEngine::onOrchestratorTurn()`, when the orchestrator timed out while polling `task_wait` for active child tasks (`compression-random`), the engine immediately spawned a duplicate failover orchestrator turn while workers were still running. | On `Timeout` in RSI mode while active/queued tasks or proposals exist, evict the expired session and return cleanly so `finishRsiWaveAndContinue()` wakes the orchestrator once the wave ends; updated RSI system prompt to exit after 1–2 `task_wait` calls. | Verified live in Cycle 2 (`orch_turns=1`, `anomalies=[]`). |
| 2 | **`rsi_wave` off-by-one on `goal_met`:** `finalizeRsiAccept()` and `commitWave()` finished runs without updating `m_state.rsiWave`, recording `0` when winning in Wave 1 and `4` after 5 waves in `steps`. | Update `m_state.rsiWave = qMax(m_state.rsiWave, hitWave)` before emitting `orchestration.rsi_goal_met` and calling `finishRun("goal_met", ...)`. | `rsi_e2e` asserts `rsi_wave == 2` in `hill_climb` and `rsi_wave == 1` in `head1_repair`. |
| 3 | **Repair-turn commits broke `HEAD~1` verifiers:** on a failed verify followed by a repair turn, `commitAll()` added a second commit on top of the broken first commit, so `git show HEAD~1:...` compared against the broken attempt instead of `baseRev`. | In `finalizeWriteTask()`, run `git reset --soft <baseRev>` before `commitAll()` when `headCommit != baseRev` so each task produces a single commit whose parent is `baseRev`. | Added `head1_repair` scenario in `tests/orchestrator/test_rsi_e2e.py` (8/8 scenarios). |

*(Earlier live run `live-knapsack-1` also caught and fixed the `WorktreeManager::commitAll` `.gitignore` `__pycache__` error; see [2026-12-30-rsi-orchestrator-deepseek-eval.md](2026-12-30-rsi-orchestrator-deepseek-eval.md).)*

## Cycle 2 — Live Re-Validation (`compression-random`)

| Metric | Cycle 1 (Batch A) | Cycle 2 (After Fixes) | Delta |
|---|---|---|---|
| **Fitness** | `980/1000` | **`1000/1000`** | **`+20`** |
| **Reported Best / Independent** | `8.0475` / `8.0497` | `6.5892` / `6.3414` | Both confirmed `>= 4.0` |
| **Orchestrator turns** | `1` timed out + redundant failover | **`1` (clean)** | Failover eliminated |
| **Recorded `rsi_wave`** | `0` (off-by-one) | **`1`** (accurate) | Fixed |
| **Anomalies** | `['timeout_or_hang']` | **`[]`** | Eliminated |
| **Wall time** | `279.09 s` | **`231.43 s`** | **`-47.66 s`** |

- Both declared pool models (`opencode-go-deepseek-v4-1-flash` and `opencode-deepseek-v4-1-flash-free`) competed in parallel on `compressor.py` with zero merge conflicts; `t1-f7b48c` (`opencode-go-deepseek-v4-1-flash`, `6.5892`) won and `t2-4932fb` (`opencode-deepseek-v4-1-flash-free`, `5.4308`) was cancelled cleanly on `goal_met`.
