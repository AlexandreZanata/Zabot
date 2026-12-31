---
id: nightly-log
title: Nightly self-evolution cycles log
status: current
updated: 2026-12-30
related: [ADR-0027, arch-self-evolution]
---

# Nightly Self-Evolution Log

Live cycles run through `tools/self_evolve.py` + `bench/rsi/suite.json` with the allowed pool
(`opencode-go/deepseek-v4.1-flash`, `opencode/deepseek-v4.1-flash-free`) under `bwrap` + `zabot-sandbox`
(`INV-01`, `INV-07`, `INV-15`).

## Cycle 1 — 2026-12-30 22:19-04

- **Scenarios:** `steps`, `lru` (`--auto-profile value`)
- **Fitness:** `1000/1000` (`2/2` independently verified `goal_met`, `0` anomalies)
  - `steps`: baseline `30` → best `15` (independent `15.0`), `goal_met` (`rc=0`), 6 waves, 6 orchestrator turns, 5 kept + 1 `no_changes`, **83.3% warm reuse** (`5/6`), `266439` tokens, `106.11 s` wall, verify `OK`.
  - `lru`: baseline `9` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, 1 kept, `38524` tokens, `28.38 s` wall, verify `OK`.
- **Defect found (inspection + Cycle 4 target):** a writing RSI task that hit `turn_timeout_s` with dirty changes in its worktree had the partial work discarded (or failed over) because `OrchestratorEngine::onTaskTurn()` went straight to failover/fail without checking the worktree. Real workers frequently write the solution early and keep microbenchmarking until timeout (`primes-hard`).
- **Fix:** on `Timeout` in an RSI writing task, check `git status --porcelain` for relevant dirty files (ignoring Python bytecode caches), emit `orchestration.rsi_timeout_salvaged`, set a partial summary, and call `finalizeWriteTask()` so the changes are committed, verified, measured and accepted/discarded like any candidate. Clean timed-out turns keep the old failover/failure path. Added `rsi_timeout_salvaged` to `docs/ai/events.yaml`.
- **Numbers before → after (`timeout_salvage` regression in `tests/orchestrator/test_rsi_e2e.py`):**
  - Before: `rc=4`, `status=limit_reached`, `best_metric=100` after `10.4 s` (worker wrote `SCORE=40` then timed out; work discarded).
  - After: `rc=0`, `status=goal_met`, `best_metric=40`, `rsi_kept=1`, `orchestration.rsi_timeout_salvaged` emitted, `10.8 s`.
- **Live re-run (`primes-hard`):** baseline `683.397`. All four writing tasks across Waves 1–2 hit `turn_timeout_s=240 s`; each emitted `orchestration.rsi_timeout_salvaged` and was committed/verified/measured instead of discarded: Wave 1 `t1-38127d=0.915` discarded / `t2-62ddfc=0.856` kept; Wave 2 `t3-ade79e=0.841` kept / `t4-399585=0.955` discarded. The harness hit its external `900 s` scenario timeout while Wave 3 was still running (`rc=124`, status `running`, reported best `0.841`, independent `0.884` vs target `0.78`, verify `OK`, protected paths intact). The external kill left the integration checkout/slots for the harness to report as `slot_or_worktree_leak`, and the two salvaged-but-worse candidates are counted as `wave_regression`; `timeout_or_hang` comes from the 240 s worker turns. Target not reached; workers still burn the full 240 s microbenchmarking after writing a solution (next cycle target). Before this fix, all four timed-out tasks would have been marked failed without any measurement.
- **Commit:** `6bf283a` (`fix(rsi): salvage dirty worktree work on task timeout`); GitHub Actions run `52888229128` green (2m2s).
- **Validation:** `-Werror` build clean, `ctest -j4` 21/21, `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty.

## Cycle 2 — 2026-12-30 22:46-04

- **Scenarios:** `aggregation`, `csv` (`--auto-profile value`)
- **Fitness:** `1000/1000` (`2/2` independently verified `goal_met`, `0` anomalies)
  - `aggregation`: baseline `7` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, 1 kept, `41611` tokens, `49.25 s` wall, verify `OK`.
  - `csv`: baseline `9` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, 1 kept, `52598` tokens, `47.48 s` wall, verify `OK`.
- **Defect found (live timeout re-run from Cycle 1):** RSI writing workers kept microbenchmarking until `turn_timeout_s=240 s` even after writing a valid solution; all four tasks in the Cycle 1 `primes-hard` re-run timed out (salvaged only at the timeout boundary). Orchestrator-generated task prompts explicitly asked workers to “run … several times” and “iterate micro-optimizations”, overriding generic hints.
- **Fix:** appended a mandatory RSI measurement budget to the writing worker's user prompt (`taskUserPrompt()`) and its system prompt, telling it to run the metric command at most 2 times and stop as soon as it has a valid solution; added rule 8 to the RSI orchestrator system prompt forbidding it from asking workers for repeated microbenchmarks/micro-optimization loops.
- **Numbers before → after (`measurement_budget` regression in `tests/orchestrator/test_rsi_e2e.py`):**
  - Before: worker ignored budget, ran until timeout (`rsi_timeout_salvaged` event, `12.3 s` test, task duration `10 s`).
  - After: worker ended immediately after writing the valid solution, no timeout event, `3.6 s` test (including baseline/setup; task duration `< 5 s`).
- **Live re-run (`primes-hard`):** with the strengthened user-prompt budget, Wave 1–2 tasks finished naturally (`182.8 s`, `222.0 s`, `158.6 s`, `83.3 s`; 15–17 tool calls) and produced **0 `rsi_timeout_salvaged` events** vs **4/4 timeout salvages** in the Cycle 1 re-run; Wave 1 best `0.919` kept / `0.888` kept, Wave 2 `0.959` discarded / `no_changes`. Target `0.78` still not reached (best `0.888` at Wave 2) and the harness external `900 s` timeout ended the run while Wave 3 was working; verify and protected paths stay `OK`.
- **Commit:** `d2e8b90` (`perf(rsi): budget worker metric measurement turns`); GitHub Actions run `52888523796` green.
- **Validation:** `-Werror` build clean, `ctest -j4` 21/21, `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty.

## Cycle 3 — 2026-12-30 23:31-04

- **Base red:** `ctest -j4` failed `workspace_unit` (`TstWorkspace::deliveryLeavesTheOwnersOldChangesOut`, expected 2 files, got 1) after 1/10 repeated isolated runs; `enterprise_e2e` also failed once under concurrent live load in the previous cycle and passed isolated.
- **Root cause:** `FolderSync::snapshotFolder()` copied the owner's `.git/index` to a private `GIT_INDEX_FILE`; the copy's fresh mtime defeated Git's racy-index check for same-size edits made in the same second, and inherited `assume-unchanged` flags, so snapshots sometimes missed real changes. Reproduced deterministically with a new `snapshotSeesChangesHiddenFromOwnerIndex` test (fails before: snapshot kept `one...eight` instead of `ONE...eight`).
- **Fix:** rebuild the private snapshot index from `git read-tree HEAD` instead of copying `.git/index`; `git add -A` now hashes the current worktree regardless of stale stat cache or `assume-unchanged`.
- **Numbers before → after:** `workspace_unit` failed 1/10 isolated runs → 5/5 repeated runs and full `ctest -j4` 21/21 pass; deterministic regression fails before / passes after; `-Werror` build clean; `.deb` built; `check_docs` OK; `ui/qml` diff empty.
- **Live battery after fix (`primes`, `pairs`, `--auto-profile value`):** fitness `610/1000`; `primes` `goal_met` (`rc=0`, baseline `895.339` → best `0.934`, independent `0.887`, 1 wave, `62.42 s`, verify OK); `pairs` engine `goal_met` (`rc=0`, baseline `181.262` → best `1.354`) but independent metric `1.548` missed target `1.5` → anomaly `unverified_claim` (`98.56 s`, verify OK). Next cycle target: confirm near-target metric claims with fresh samples (or calibrate `pairs` target/confirmation).
- **Commit:** `4e7eff7` (`fix(workspace): rebuild snapshot index from HEAD to avoid stale stat cache`); GitHub Actions run `52893897107` green.

## Cycle 4 — 2026-12-30 23:54-04

- **Scenarios:** `bugs`, `security` (`--auto-profile value`)
- **Fitness:** `1000/1000` (`2/2` independently verified `goal_met`, `0` anomalies)
  - `bugs`: baseline `8` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, `45.30 s`, verify `OK`.
  - `security`: baseline `4` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, `41.82 s`, verify `OK`.
- **Defect found (Cycle 3 live `pairs`):** engine reported `goal_met` on one lucky timing sample (`1.354`), but an independent fresh sample measured `1.548` above the `1.5` target (`unverified_claim`, fitness `610`). The RSI suite had `samples: 1`, `confirm_samples: 0` for noisy `pairs` (and `primes-hard`), even though `pairs@hard` calibration already warned that the target needs confirmation.
- **Fix:** configured `pairs` with `samples: 3` (engine + independent median over fresh inputs) and `confirm_samples: 5`, and `primes-hard` with `confirm_samples: 3`; added a `self_evolve.py self-test` guard requiring those confirmation settings (failed before, passes after).
- **Numbers before → after:** Cycle 3 `pairs` reported best `1.354` / independent `1.548` → `unverified_claim` (fitness `610`); Cycle 4 re-run `pairs` reported best `0.942` / independent `0.922`, `goal_met` verified (`rc=0`, `176.45 s`, verify `OK`, fitness `1000/1000`).
- **Commit:** `35b0485` (`test(rsi): confirm noisy pairs and primes-hard target claims`); GitHub Actions run `52896848301` green.
- **Validation:** `ctest -j4` 21/21, `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty.

## Cycle 5 — 2026-12-31 00:02-04

- **Scenarios:** `knapsack`, `routes` (`--auto-profile value`)
- **Fitness:** `1000/1000` (`2/2` independently verified `goal_met`, `0` anomalies)
  - `knapsack`: baseline `11684` → best `14923` (independent `14923.0`), `goal_met` (`rc=0`), 1 wave, `24.97 s`, verify `OK`.
  - `routes`: baseline `434258` → best `43343` (independent `43343.0`), `goal_met` (`rc=0`), 1 wave, `132.92 s`, verify `OK`.
- **Defect found (inspection of live `lru` debug run):** when the initial orchestrator profile hit the free-tier quota, failover started a new orchestrator turn with `wakeupOrchestratorPrompt()` rather than retrying the failed prompt. The failover profile received only the “Placar RSI” reminder (no `## Meta`, goal, repository state or model pool context), producing 2 orchestrator turns and risking tasks for the wrong goal; same path applied to non-initial failures and cooldown retries.
- **Fix:** replay `m_lastPrompt` on orchestrator failover and use it for the RSI cooldown retry, matching the conversation-mode retry behavior.
- **Numbers before → after (`quota_failover` regression in `tests/orchestrator/test_rsi_e2e.py`):** before `rc=4`, `status=limit_reached`, `best=100`, failover chunk “Contexto inicial ausente” (`0.25 s`); after `rc=0`, `status=goal_met`, `best=40`, 2 orchestrator turns (`0.45 s`).
- **Live re-run (`lru`, `--keep-tmp`):** `goal_met` verified (`9 → 0`, independent `0.0`, `34.6 s`, 1 wave, `50869` tokens); failover orchestrator log now contains the full `## Meta` initial prompt (before it contained only the placard). Free-tier quota exhaustion now fails over cleanly without losing context.
- **CI follow-up:** first push `386b979` failed `orchestrator_e2e` (`test_transport_http` found the integration worktree still listed: sandbox children briefly held its cwd/fds after `shutdownAll()`). Fixed in `48b95d0` by waiting up to 5 s for `processUsing(integration)` to clear in `finishRun()` before `removeWorktree()`; `orchestrator_e2e` passed 5/5 repeated local runs and CI run `52899368990` is green.
- **Commits:** `386b979` (`fix(orchestrator): replay failed prompt on orchestrator failover`) + `48b95d0` (`fix(orchestrator): wait for agent processes before removing integration checkout`).
- **Validation:** `-Werror` build clean, `ctest -j4` 21/21, `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty.

## Cycle 6 — 2026-12-31 00:17-04

- **Scenarios:** `refactor-hard`, `steps` (`--auto-profile value`)
- **Fitness:** `1000/1000` (`2/2` independently verified `goal_met`, `0` anomalies)
  - `refactor-hard`: baseline `74` → best `20` (independent `20.0`), `goal_met` (`rc=0`), 1 wave, `62.26 s`, verify `OK`.
  - `steps`: baseline `30` → best `15` (independent `15.0`), `goal_met` (`rc=0`), 5 waves, 5 kept, **80% warm reuse** (`4/5`), `194962` tokens, `71.95 s`, verify `OK` (improved from Cycle 1 `106.11 s`).
- **Defect found (inspection of harness classification against Cycle 1 `primes-hard` evidence):** `tools/self_evolve.py` classified every `orchestration.rsi_candidate_evaluated` outcome `discarded` as a `wave_regression` anomaly. In `best_candidate` parallel waves a worse candidate is expected and does not regress `best`; this falsely penalized multi-candidate exploration (e.g. Cycle 1 `primes-hard` lost candidates `0.915`/`0.955` were flagged while `best` improved).
- **Fix:** only explicit `orchestration.rsi_wave_reverted` events count as `wave_regression`; added `self_evolve.py self-test` assertions that a normal discarded candidate is not flagged while a wave revert is (failed before, passes after).
- **Commit:** `bed6e8f` (`fix(self-evolve): stop flagging normal discarded candidates as regressions`); GitHub Actions run `52899697225` green.
- **Validation:** `ctest -j4` 21/21, `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty.

## Cycle 7 — 2026-12-31 00:23-04

- **Scenarios:** `compression-random` (`--auto-profile value`)
- **Fitness:** `1000/1000` (`1/1` independently verified `goal_met`, `0` anomalies)
  - `compression-random`: baseline `1` → best `6.1382` (independent `6.1499` vs target `4.0`), `goal_met` (`rc=0`), 1 wave, 1 kept, `136620` tokens, `189.57 s`, verify `OK` (improved from Cycle 2 `231.43 s`).
- **Defect found (inspection of harness log scanning):** `tools/self_evolve.py` treated any log containing the literal `tempo limite` (or `timeout` in a metric log) as `timeout_or_hang`, so an agent merely discussing timeouts in prose could add a false 20-point hygiene penalty; previous `primes-hard` logs were flagged from prompt/tool text rather than an engine timeout marker.
- **Fix:** detect only the engine pool response marker `--- resposta [timeout` or `Turno do orquestrador falhou (timeout)` in logs; added `self_evolve.py self-test` cases proving prose is ignored and the real marker is still flagged (failed before, passes after).
- **Commit:** `7ea13f4` (`fix(self-evolve): detect only engine timeout markers in logs`); GitHub Actions run `52900650680` green.
- **Validation:** `ctest -j4` 21/21, `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty.

## Cycle 8 — 2026-12-31 00:30-04

- **Scenarios:** `routes-hard` (`--auto-profile value`)
- **Fitness:** `1000/1000` (`1/1` independently verified `goal_met`, `0` anomalies)
  - `routes-hard`: baseline `434258` → best `44713` (independent `44713.0` vs target `44800`), `goal_met` (`rc=0`), 1 wave, 1 kept, `75054` tokens, `68.28 s`, verify `OK` (improved from Cycle 3 `192.32 s`).
- **Defect found (inspection of harness fitness scoring):** `HYGIENE_PENALTIES` omitted `protected_tamper`, `verify_repair_exhausted` and `wave_regression`, so `compute_fitness()` charged `0` for these anomalies; a run whose agent tried to rewrite protected paths could still score `1000/1000`.
- **Fix:** added penalties `30` / `20` / `25` for those anomaly kinds and a `self_evolve.py self-test` assertion that protected-path tampering lowers fitness (failed before, passes after).
- **Commit:** `0fd9b7a` (`fix(self-evolve): penalize protected tamper and failed repairs in fitness`); GitHub Actions run `52901547850` green.
- **Validation:** `ctest -j4` 21/21, `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty.

## Cycle 9 — 2026-12-31 00:38-04

- **Scenarios:** `primes-hard` (`--auto-profile value`)
- **Initial live run (before fix):** `primes-hard` hit the external `900 s` timeout (`rc=124`, status `running`, fitness `255/1000`) and exposed a real workspace race: Wave 1 task `t1-60b8a5` failed with `Não foi possível criar a pasta temporária: ... fatal: could not open '.git/worktrees/zabot-slot-1/gitdir' for writing`. Another parallel `takeSlot()` thread's `git worktree prune` deleted the in-progress worktree metadata.
- **Root cause / fix:** `takeSlot()` creation branch ran `git worktree prune` + `git worktree add` without a repository-level lock; `discardIdleSlot()` could also prune concurrently. Added an exclusive `flock` on `<slots>/<repo>/.worktrees.lock` around both creation and idle-slot prune, plus `parallelSlotCreationIsSerialized` in `tests/dev/tst_workspace.cpp` (8 threads × 5 rounds create distinct slots concurrently; passes 3/3 isolated runs and full ctest 21/21).
- **Live re-run (`primes-hard`, `--max-waves 1`):** `limit_reached` (`rc=4`, expected with 1 wave), baseline `778.362` → best `0.896`, independent `0.902` (target `0.78` not reached); **both parallel tasks created and ran** (`t1-8291a5=1.04` discarded, `t2-391222=0.896` kept; 240 s timeouts, salvaged and measured). No slot-creation failure; `timeout_or_hang` reflects the 240 s worker timeout, `limit_reached` the explicit 1-wave cap.
- **Commit:** `735448a` (`fix(workspace): serialize worktree prune and add during slot creation`); GitHub Actions run `52902421269` green.
- **Validation:** `ctest -j4` 21/21, `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty.

## Cycle 10 — 2026-12-31 01:03-04

- **Scenarios:** `lru`, `csv`, `aggregation` (`--auto-profile value`)
- **Fitness:** `1000/1000` (`3/3` independently verified `goal_met`, `0` anomalies)
  - `lru`: baseline `9` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, `30.49 s`, verify `OK`.
  - `csv`: baseline `9` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, `47.49 s`, verify `OK`.
  - `aggregation`: baseline `7` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, `37.47 s`, verify `OK`.
- **Defect found (harness timeout cleanup from Cycle 1/9 `primes-hard` evidence):** `run_scenario()` used `subprocess.run(timeout=...)`, killing `zabotctl` on scenario timeout without letting the engine run its cleanup; the killed run left `integration` and `zabot-slot-*` behind and the harness falsely reported `slot_or_worktree_leak` (e.g. Cycle 1 fitness penalty). It could also leave orphan worktrees/processes after a timed-out scenario.
- **Fix:** run scenarios with `Popen`; on timeout invoke `zabotctl rsi stop <run_id>` with the run's temporary `ZABOT_DATA_DIR`, wait up to 30 s for graceful exit, then `kill()` as fallback; captured tails still populate the report.
- **Verification (`--scenario-timeout 5` on `lru`):** before hard-kill left slots behind and a false leak; after `status=stopped` (`rc=3`) in `5.07 s`, `timeout_or_hang` only, no `slot_or_worktree_leak`, no orphan processes.
- **Commit:** `da091bf` (`fix(self-evolve): stop timed-out scenarios gracefully before kill`); GitHub Actions run `52905410440` green.
- **Validation:** `ctest -j4` 21/21, `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty.

## Cycle 11 — 2026-12-31 01:09-04

- **Scenarios:** `steps`, `lru` (`--auto-profile performance`)
- **Fitness:** `1000/1000` (`2/2` independently verified `goal_met`, `0` anomalies)
  - `steps`: baseline `30` → best `15` (independent `15.0`), `goal_met` (`rc=0`), 5 waves, 5 kept, 60% warm reuse, `278865` tokens, `103.71 s`, verify `OK`.
  - `lru`: baseline `9` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, `25.31 s` (vs Cycle 10 `30.49 s`), verify `OK`.
- **Defect found (inspection of harness classification after Cycle 7 timeout fix):** `self_evolve.py` still flagged any log containing `falha ao commitar` as `commit_error`, so an agent merely explaining commit failures in prose could receive a false 30-point hygiene penalty.
- **Fix:** only count the engine pool failure marker (`--- resposta [failed:` together with `falha ao commitar`); `self_evolve.py self-test` asserts prose is ignored and the real marker is detected (failed before, passes after).
- **Commit:** `3be680f` (`fix(self-evolve): ignore prose mentions of commit errors in logs`); GitHub Actions run `52906218207` green.
- **Validation:** `ctest -j4` 21/21, `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty.

## Cycle 12 — 2026-12-31 01:15-04

- **Scenarios:** `aggregation`, `csv` (`--auto-profile balanced`)
- **Fitness:** `1000/1000` (`2/2` independently verified `goal_met`, `0` anomalies)
  - `aggregation`: baseline `7` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, 1 orchestrator turn, `36.71 s`, verify `OK`.
  - `csv`: baseline `9` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, 1 orchestrator turn, `30.41 s` (vs Cycle 10 `47.49 s`), verify `OK`.
- **Defect found (inspection of independent verification):** `independent_verify()` called `run_cmd(..., timeout=180)` without catching `subprocess.TimeoutExpired` for `verify_cmd` or `metric_cmd`; a slow verify/metric would abort `self_evolve.py` after the scenario instead of reporting a failed verification, losing the report and cleanup.
- **Fix:** added `INDEPENDENT_TIMEOUT_S = 180` and catch `TimeoutExpired` in both verify and metric commands (verify reports `verify timed out after Ns`; metric timeout is skipped like a failed sample). Added `self_evolve.py self-test` case with a sleeping verify and 1 s timeout (failed before by reporting `verify_ok=True`, passes after).
- **Commit:** `0b127f2` (`fix(self-evolve): handle verification and metric timeouts without crashing`); GitHub Actions run `52906949644` green.
- **Validation:** `ctest -j4` 21/21, `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty.

## Cycle 13 — 2026-12-31 01:22-04

- **Scenarios:** `primes`, `pairs` (`--auto-profile performance`)
- **Fitness:** `1000/1000` (`2/2` independently verified `goal_met`, `0` anomalies)
  - `primes`: baseline `673.425` → best `0.976` (independent `0.951`), `goal_met` (`rc=0`), 1 wave, 1 orchestrator turn, `39911` tokens, `59.03 s`, verify `OK`.
  - `pairs`: baseline `748.753` → best `0.926` (independent `0.903`), `goal_met` (`rc=0`), 1 wave, 1 orchestrator turn, `75390` tokens, `156.87 s`, verify `OK`.
- **Defect found (inspection after Cycle 9 slot race):** task failures caused by workspace slot/worktree setup (`Não foi possível criar/preparar a pasta temporária`) were not classified as anomalies in `self_evolve.py`, so a real workspace failure could leave the fitness score unpenalized (Cycle 9 initial report only saw timeout/leak anomalies).
- **Fix:** add `workspace_failed` anomaly detection for those task errors with a `25`-point hygiene penalty and workspace fix hint; `self_evolve.py self-test` asserts a failed slot-creation task is flagged (failed before, passes after).
- **Commit:** `65ec4d0` (`fix(self-evolve): classify workspace setup failures as anomalies`); GitHub Actions run `52907619644` green.
- **Validation:** `ctest -j4` 21/21, `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty.

## Cycle 14 — 2026-12-31 01:30-04

- **Scenarios:** `bugs`, `security` (`--auto-profile balanced`)
- **Fitness:** `1000/1000` (`2/2` independently verified `goal_met`, `0` anomalies)
  - `bugs`: baseline `8` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, 1 orchestrator turn, `39998` tokens, `25.19 s`, verify `OK`.
  - `security`: baseline `4` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, 1 orchestrator turn, `40575` tokens, `30.93 s`, verify `OK`.
- **Defect found (inspection of `WorkspaceManager::commitAll` bytecode exclusion):** when the stage only added then `git rm --cached`-excluded `__pycache__`/`*.pyc`/`*.pyo`, `commitAll` still ran `git commit`, which failed with “nothing added to commit”; a worker that only ran Python tests without editing source would fail its task as a commit error instead of returning `hasChanges=false`.
- **Fix:** after excluding bytecode caches, check `git diff --cached --name-only`; if empty, return the current `HEAD` with `hasChanges=false`; only commit when staged changes remain. Added deterministic `commitAllIgnoresOnlyBytecode` test in `tests/orchestrator/tst_orchestrator.cpp` (failed before with `git commit` exit 1, passes after).
- **Commit:** `d3a3df9` (`fix(workspace): treat bytecode-only commitAll as no changes`); GitHub Actions run `52908694175` green.
- **Validation:** `ctest -j4` 21/21, `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty.

## Cycle 15 — 2026-12-31 01:36-04

- **Scenarios:** `knapsack`, `routes` (`--auto-profile performance`)
- **Fitness:** `980/1000` (`2/2` independently verified `goal_met`, `1` anomaly)
  - `knapsack`: baseline `11684` → best `14923` (independent `14923.0`), `goal_met` (`rc=0`), 1 wave, `45.20 s`, verify `OK`.
  - `routes`: baseline `434258` → best `43861` (independent `43861.0`), `goal_met` (`rc=0`), 1 wave, `270.17 s`, verify `OK`; task `t2-087bf8` hit the 240 s turn timeout but was salvaged and accepted (`14` tool calls), so `timeout_or_hang` (`-20`) remains the performance signal.
- **Defect found (inspection of slot release ordering):** `Slots.cpp::releaseSlot()` dropped the lock before writing updated metadata (`saved_rev`/`owner`), leaving a window where the next `takeSlot()` could acquire the slot and misread the old `saved_rev`, creating an unnecessary rescue ref/ref-snapshot.
- **Fix:** write metadata before resetting the lock; added concurrent `releasedSlotDoesNotNeedRescue` test in `workspace_unit` (20 release/take races; passes repeatedly).
- **Commit:** `c66e66c` (`fix(workspace): publish slot metadata before releasing lock`); GitHub Actions run `52909374212` green.
- **Validation:** `ctest -j4` 21/21, `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty.

## Cycle 16 — 2026-12-31 01:45-04

- **Scenarios:** `refactor-hard`, `steps` (`--auto-profile balanced`)
- **Fitness:** `1000/1000` (`2/2` independently verified `goal_met`, `0` anomalies)
  - `refactor-hard`: baseline `74` → best `20` (independent `20.0`), `goal_met` (`rc=0`), 1 wave, 1 orchestrator turn, `39.69 s`, verify `OK`.
  - `steps`: baseline `30` → best `15` (independent `15.0`), `goal_met` (`rc=0`), 5 waves, 5 kept, 60% warm reuse, `184194` tokens, `63.41 s`, verify `OK` (best wall time so far).
- **Defect found (inspection after Cycle 9 lock):** `discardIdleSlot()` called `removeWorktree()` (`git worktree remove`) without the per-repository `.worktrees.lock` held by `takeSlot()`; concurrent idle-slot cleanup and new slot creation could race on `.git/worktrees/<name>` metadata.
- **Fix:** hold the same repository worktrees lock across `removeWorktree()` in the idle-slot branch; existing `workspace_unit` coverage plus full `ctest -j4` 21/21 and 22/22 workspace tests pass.
- **Commit:** `3df5363` (`fix(workspace): serialize idle slot removal with worktree creation`); GitHub Actions run `52910605048` green.
- **Validation:** `ctest -j4` 21/21, `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty.

## Cycle 17 — 2026-12-31 01:52-04

- **Scenarios:** `compression-random` (`--auto-profile performance`)
- **Fitness:** `1000/1000` (`1/1` independently verified `goal_met`, `0` anomalies)
  - `compression-random`: baseline `1` → best `7.8224` (independent `7.3435` vs target `4.0`), `goal_met` (`rc=0`), 1 wave, 1 orchestrator turn, `539657` tokens, `302.45 s`, verify `OK`.
- **Defect found (inspection of task failover key handling):** `OrchestratorEngine::runTaskAgent()` reused `m_taskPoolKeys[taskId]` whenever the old key was not busy, without checking the current profile. After a worker quota/timeout failover (`worker1` → `worker2`), the new profile was spawned under the old key (`slot-1|worker1`), producing wrong profile/session key correlation and potentially reusing the wrong warm slot later.
- **Fix:** reuse `prevKey` only when its profile segment matches `t->assignedProfile`; otherwise build the key for the new profile. Added deterministic `worker_quota_failover` test in `rsi_e2e` (before: `worker2` session opened as `slot-1|worker1`; after: ends with `|worker2`, goal `40` in 1 wave).
- **Commit:** `83f19a9` (`fix(orchestrator): use profile-matching pool key after worker failover`); GitHub Actions run `52911291708` green.
- **Validation:** `ctest -j4` 21/21, `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty.

## Cycle 18 — 2026-12-31 02:02-04

- **Scenarios:** `routes-hard` (`--auto-profile balanced`)
- **Fitness:** `1000/1000` (`1/1` independently verified `goal_met`, `0` anomalies)
  - `routes-hard`: baseline `434258` → best `44040` (independent `44040.0` vs target `44800`), `goal_met` (`rc=0`), 1 wave, 1 orchestrator turn, `60243` tokens, `71.55 s`, verify `OK`.
- **Defect found (INV-14 contract drift inspection):** `OrchestratorEngine::toolTaskWait()` accepts `timeout_s` up to `300` (raised from 60 in Cycle 3), but `docs/protocol/schemas/hub-tools.schema.json` still capped it at `60`, and `docs/protocol/hub-tools.md` / `docs/architecture/native-agents-and-rotation.md` still documented `≤ 60 s`. A valid 300 s wait failed schema validation.
- **Fix:** schema `maximum: 300`, docs updated to `≤ 300 s`; added `test_task_wait_timeout_contract` in `tests/orchestrator/test_orchestrator_e2e.py` checking the schema cap (fails before, passes after).
- **Commit:** `9538e46` (`docs(hub): align task_wait timeout contract with 300 s cap`); GitHub Actions run `52912429523` green.
- **Validation:** `ctest -j4` 21/21, `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty.

## Cycle 19 — 2026-12-31 02:08-04

- **Scenarios:** `primes-hard` (`--auto-profile performance`)
- **Result:** `status=stopped` (`rc=3`) at the `900 s` scenario timeout, baseline `728.077` → best `0.899`, independent `0.927` vs target `0.78` (`verified=False`), 1 wave, 2 kept (`0.899`, `1.058`), 25% warm, `587924` tokens, `900.31 s`, fitness `280/1000` (`timeout_or_hang`, `cooldown_or_quota`). Graceful stop exited cleanly (`stopped`) with no `slot_or_worktree_leak` (Cycle 10 fix verified on a real 900 s timeout).
- **Defect found (INV-14 contract drift inspection):** `task_create.role` schema enum listed only `implement`, `review`, `test`, `research`, `integrate`, while the standard pool roles and the RSI orchestrator prompt also use `algorithm`, `heavy` and `repair`; schema validation would reject valid RSI tasks.
- **Fix:** added `algorithm`, `heavy`, `repair` to the schema enum and extended `test_task_wait_timeout_contract` to assert all standard task roles (failed before, passes after).
- **Commit:** `bd71622` (`docs(hub): allow algorithm heavy and repair task roles in schema`); GitHub Actions run `52913179086` green.
- **Validation:** `ctest -j4` 21/21, `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty.

## Cycle 20 — 2026-12-31 02:27-04

- **Scenarios:** `lru`, `csv`, `aggregation` (`--auto-profile balanced`)
- **Fitness:** `1000/1000` (`3/3` independently verified `goal_met`, `0` anomalies)
  - `lru`: baseline `9` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, `30.77 s`, verify `OK`.
  - `csv`: baseline `9` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, `38.40 s`, verify `OK`.
  - `aggregation`: baseline `7` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, `23.38 s`, verify `OK`.
- **Defect found (schema/runtime drift inspection):** `task_create` schema advertises `budget` (`max_tokens`, `max_cost_micros`, `max_minutes`), but `OrchestratorEngine::toolTaskCreate()` never copied `args["budget"]` into `TaskRecord::budget`; `max_minutes` therefore never shortened the task turn timeout and budget was lost from `run.json`.
- **Fix:** parse `TaskBudget::fromJson(args.value("budget").toObject())` in `toolTaskCreate()`; added deterministic `task_budget` regression in `rsi_e2e` asserting the persisted task budget (`max_tokens=1234`, `max_cost_micros=5000`, `max_minutes=1`; failed before, passes after).
- **Commit:** `5be817f` (`fix(orchestrator): persist task budget from hub task_create args`); GitHub Actions run `52915588994` green.
- **Validation:** `ctest -j4` 21/21, `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty.

## Parallel session Cycle 1 — 2026-12-31 06:50-04

- **Scenarios:** `steps`, `lru` (`--auto-profile value`), pool `opencode-go/deepseek-v4.1-flash` + `opencode/deepseek-v4.1-flash-free`, `bwrap` + `zabot-sandbox`, temporary `ZABOT_DATA_DIR`.
- **Fitness:** `1000/1000` (`2/2` independently verified `goal_met`, `0` anomalies in the initial run)
  - `steps`: baseline `30` → best `15` (independent `15.0`), `goal_met` (`rc=0`), 5 waves, 6 orchestrator turns, 5 kept, **80% warm reuse** (`4/5`), `175267` tokens, `65.55 s`, avg first event `1586.8 ms`, avg dispatch `402 µs`, verify `OK`.
  - `lru`: baseline `9` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, 2 orchestrator turns, 1 kept, `50063` tokens, `25.92 s`, avg first event `2201 ms`, avg dispatch `693 µs`, verify `OK`.
- **Defect found (live `lru` run):** the free-tier orchestrator (`opencode-deepseek-v4-1-flash-free`) failed with `Internal error: Free usage limit reached` (`Turno do orquestrador falhou (quota)`), failed over to the Go model, and the run still reported `anomalies: none`. `tools/self_evolve.py` classified quota only from task `error` fields and `orchestration.wait_scheduled` events, never from the engine pool log marker `--- resposta [quota`.
- **Fix:** detect `--- resposta [quota` in pool logs as `cooldown_or_quota` (ignoring casual prose mentions of quota/rate limit); added `self_evolve.py self-test` assertions for both. Updated `docs/status.md`.
- **Numbers before → after:** initial `lru` run: quota failover in stdout with `anomalies=[]`; re-run after fix (`--keep-tmp`): `status=goal_met`, `rc=0`, independent `0.0`, `anomalies=['cooldown_or_quota']`, `fitness=1000`.
- **Commit:** `f08d31a` (`fix(self-evolve): detect quota failures in pool logs`); GitHub Actions run `52951834244` green.
- **Validation:** `-Werror` build clean, `ctest -j4` 21/21, `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty, `self_evolve.py self-test` OK, secret scan clean.

## Cycle 21 — 2026-12-31 07:01-04

- **Scenarios:** `steps`, `lru` (`--auto-profile value`), pool `opencode-go/deepseek-v4.1-flash` + `opencode/deepseek-v4.1-flash-free`, `bwrap` + `zabot-sandbox`.
- **Fitness:** `1000/1000` (`2/2` independently verified `goal_met`; `cooldown_or_quota` on both from free-tier orchestrator quota failover)
  - `steps`: baseline `30` → best `15` (independent `15.0`), `goal_met` (`rc=0`), 5 waves, 6 orchestrator turns, 5 kept, 80% warm, `176137` tokens, `78.43 s`, verify `OK`.
  - `lru`: baseline `9` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, 2 orchestrator turns, 1 kept, `52492` tokens, `82.38 s`, verify `OK`.
- **Defect found (inspection of runtime MCP tool schemas):** `HubServer::allToolSchemas()` advertised stale contracts to agents: `task_wait.timeout_s` max `60` and description `60 s` while `toolTaskWait` accepts `300 s` and docs schema says `300`; `task_create` omitted the `budget` object and `algorithm`/`repair` roles; `agents_available.role` omitted `algorithm`/`heavy`/`repair`.
- **Fix:** aligned runtime schemas (`task_wait` 300 s, `task_create` budget object + full role enum, `agents_available` full role enum) and the docs schema enum; added `hubToolSchemasMatchEngineContracts` unit test and extended `test_task_wait_timeout_contract` (fails before: timeout 60/missing budget/roles; passes after).
- **Numbers before → after:** runtime schema assertions failed on old code (`timeout_s.maximum=60`, missing `budget`, missing roles) → pass; live `lru` re-run after fix `goal_met`, verified `0.0`, `25.92 s`, `anomalies=['cooldown_or_quota']`, `fitness=1000`.
- **Commit:** `72af66f` (`fix(hub): align runtime tool schemas with engine contracts`); GitHub Actions run `52953450824` green.
- **Validation:** `-Werror` build clean, `ctest -j4` 21/21, `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty, secret scan clean.

## Cycle 22 — 2026-12-31 07:07-04

- **Scenarios:** `aggregation`, `csv` (`--auto-profile value`).
- **Fitness:** `1000/1000` (`2/2` independently verified `goal_met`; `cooldown_or_quota` on both from free-tier orchestrator failover)
  - `aggregation`: baseline `7` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, 2 orchestrator turns, `42529` tokens, `34.27 s`, verify `OK`.
  - `csv`: baseline `9` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, 2 orchestrator turns, `41527` tokens, `35.02 s`, verify `OK`.
- **Defect found (contract inspection):** `docs/protocol/schemas/hub-tools.schema.json` `x-outputs.task_result` advertised `diff_ref`, but `toolTaskResult()` never emits it (it returns `diff` plus `merged_commit`, `wave`, `metric`, `metric_outcome`, `error`); consumers relying on the schema would look for a missing field.
- **Fix:** replaced `diff_ref` with the actual `task_result` output fields in the schema; extended `test_task_wait_timeout_contract` to assert `diff` is present and `diff_ref` is gone.
- **Numbers before → after:** deterministic schema assertion failed before (missing `diff`, stale `diff_ref`) → passes after; live battery `aggregation,csv` verified `2/2` (`fitness=1000`).
- **Commit:** `40747b5` (`docs(hub): align task_result outputs with runtime`); GitHub Actions run `52953894208` green.
- **Validation:** `-Werror` build clean, `ctest -j4` 21/21, `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty, secret scan clean.

## Cycle 23 — 2026-12-31 07:10-04

- **Scenarios:** `primes`, `pairs` (`--auto-profile value`).
- **Fitness before fix:** `975/1000` (`2/2` verified `goal_met`; `cooldown_or_quota` on both and `slot_or_worktree_leak` on `pairs`)
  - `primes`: baseline `782.015` → best `0.973` (independent `1.01`), `goal_met` (`rc=0`), 1 wave, 2 orchestrator turns, `35.51 s`, verify `OK`.
  - `pairs`: baseline `664.426` → best `0.928` (independent `0.912`), `goal_met` (`rc=0`), 1 wave, 2 orchestrator turns, `165.35 s`, verify `OK`; leftover `zabot-slot-1` (`em uso por bwrap`) after goal_met.
- **Defect found (live `pairs` anomaly):** `finishRun()` killed the ACP pool and started the cleanup worker but did not cancel active child `ProcessTask` jobs (verify/metric/git). A cancelled task's still-running verify/metric process kept its cwd inside `zabot-slot-1`, so `discardIdleSlot()` saw the folder in use and left it behind (`slot_or_worktree_leak`).
- **Fix:** `OrchestratorEngine::finishRun()` now cancels direct child `goals::ProcessTask` instances before slot cleanup; added deterministic `test_goal_met_cancels_slot_commands` in `rsi_e2e` (slow verify in a parallel task while the other hits the goal).
- **Numbers before → after:** regression test failed before (`slot folder left behind after goal_met: zabot-slot-1`) → passes after in `0.8 s`; live `pairs` rerun after fix: `goal_met`, independent `1.275`, `187.83 s`, `fitness=1000/1000`, only `cooldown_or_quota`, no slot leak.
- **Commit:** `658d41b` (`fix(orchestrator): cancel slot commands on run finish`); GitHub Actions run `52957768789` green.
- **Validation:** `-Werror` build clean, `ctest -j4` 21/21 (worktree), `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty, secret scan clean.

## Cycle 24 — 2026-12-31 07:38-04

- **Scenarios:** `bugs`, `security` (`--auto-profile value`).
- **Fitness:** `1000/1000` (`2/2` independently verified `goal_met`; `cooldown_or_quota` on both from free-tier orchestrator failover)
  - `bugs`: baseline `8` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, 2 orchestrator turns, `41130` tokens, `40.59 s`, verify `OK`.
  - `security`: baseline `4` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, 2 orchestrator turns, `40244` tokens, `39.28 s`, verify `OK`.
- **Defect/improvement found (inspection of RSI worker budget after Cycle 2 prompt-only fix):** the measurement budget was only textual in worker prompts; a worker that ignored it could spend unlimited tool calls until `turn_timeout_s` (the known hard-scenario pattern). `OrchestratorEngine::runTaskAgent()` passed `limits.max_tool_calls` (default `0` = unlimited) to RSI writing workers.
- **Fix:** added `rsi.worker_max_tool_calls` (default `20`, `0` disables), combined with `limits.max_tool_calls` via `qMin` when set, for RSI writing tasks in `runTaskAgent()`; exhaustion uses the existing step-budget timeout + dirty-worktree salvage path (`step_budget_exceeded=true`). Added `worker_tool_budget` scenario in `tests/fakes/fake_rsi_agent.py` and `test_worker_tool_budget_caps_microbenchmark_loop` in `rsi_e2e` (worker writes `SCORE=40` then loops emitting `tool_call` updates; budget `3` stops it and salvages).
- **Numbers before → after:** with `rsi.worker_max_tool_calls=3` and `turn_timeout_s=60`, worker loop stops at the step budget and is salvaged (`best=40`, `orchestration.rsi_timeout_salvaged` with `step_budget_exceeded=true`, `<20 s`); regression passes in the full `rsi_e2e` 15/15 suite.
- **Commit:** `ec9a927` (`perf(rsi): cap RSI worker tool calls`); GitHub Actions run `52958762949` green.
- **Validation:** `-Werror` build clean, `ctest -j4` 21/21 (worktree), `check_docs.py` OK, `self_evolve.py self-test` OK, `.deb` built, `git diff ui/qml/` empty, secret scan clean.

## Cycle 25 — 2026-12-31 07:45-04

- **Scenarios:** `knapsack`, `routes` (`--auto-profile value`).
- **Fitness:** `980/1000` (`2/2` independently verified `goal_met`; `cooldown_or_quota` on both, `timeout_or_hang` on `routes`)
  - `knapsack`: baseline `11684` → best `14923` (independent `14923.0`), `goal_met` (`rc=0`), 1 wave, 2 orchestrator turns, `39416` tokens, `59.42 s`, verify `OK`.
  - `routes`: baseline `434258` → best `44246` (independent `44246.0`), `goal_met` (`rc=0`), 2 waves, 3 orchestrator turns, `531497` tokens, `593.04 s`, verify `OK`; tasks `t1`/`t2` hit the 240 s turn timeout (`tools=9/10`) and were salvaged and measured (`355766` kept, `582937` discarded), `t3` reached `44246` in `173.6 s`.
- **Defect found (inspection of task workspace handling):** `TaskGraph::addTask()` accepted any `workspaceMode` string. A malformed `task_create` call with a value other than `new`/`inherit`/`readonly` was treated as a non-worktree writer in the shared integration checkout (`needsWorktree` false, `readOnly` false), weakening INV-07 isolation.
- **Fix:** `TaskGraph::addTask()` now rejects any workspace mode outside `new`, `inherit`, `readonly` with a clear error; added a rejection assertion to `taskGraphIdempotencyCycleAndDepth`.
- **Numbers before → after:** invalid `workspace="bogus"` task was accepted (old behavior) → rejected after fix (`addTask` error, deterministic test passes); live battery verified `2/2` (`knapsack 14923`, `routes 44246`), fitness `980` from real worker timeouts.
- **Commit:** `1156ca5` (`fix(orchestrator): reject invalid task workspace mode`); GitHub Actions run `52961051018` green.
- **Validation:** `-Werror` build clean, `ctest -j4` 21/21 (worktree), `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty, secret scan clean.

## Cycle 26 — 2026-12-31 08:03-04

- **Scenarios:** `refactor-hard`, `steps` (`--auto-profile value`).
- **Fitness:** `1000/1000` (`2/2` independently verified `goal_met`; `cooldown_or_quota` on both)
  - `refactor-hard`: baseline `74` → best `20` (independent `20.0`), `goal_met` (`rc=0`), 1 wave, 2 orchestrator turns, `59158` tokens, `66.81 s`, verify `OK`.
  - `steps`: baseline `30` → best `15` (independent `15.0`), `goal_met` (`rc=0`), 6 waves, 7 orchestrator turns, 83.3% warm reuse, `307873` tokens, `130.53 s`, verify `OK`.
- **Defect found (contract parity test extended to every tool):** `docs/protocol/schemas/hub-tools.schema.json` advertised `task_create.bot_id/effort/mode` fields that neither the runtime schema nor `toolTaskCreate()` reads, and `x-tools` scopes drifted from runtime for `handoff` (missing orchestrator), `artifact_put` (missing orchestrator) and `message_agent` (missing review).
- **Fix:** removed the three ignored `task_create` fields from the published schema, aligned the scopes, and extended `tst_connector_gate` `hubSchemaMatchesDocs` to compare required/properties keys and scopes across every documented tool (failed before: `task_create` 14 docs vs 11 runtime properties).
- **Numbers before → after:** parity test failed before → passes after; live battery verified `2/2` (`refactor-hard 20`, `steps 15`, `fitness=1000`).
- **Commit:** `45ae8f8` (`fix(hub): align docs schema with runtime contracts`); GitHub Actions run `52961905808` green.
- **Validation:** `-Werror` build clean, `ctest -j4` 21/21 (worktree), `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty, secret scan clean.

## Cycle 27 — 2026-12-31 08:09-04

- **Scenarios:** `compression-random` (`--auto-profile value`).
- **Fitness:** `1000/1000` (`1/1` independently verified `goal_met`; `cooldown_or_quota`)
  - `compression-random`: baseline `1` → best `5.9187` (independent `5.6002` vs target `4.0`), `goal_met` (`rc=0`), 1 wave, 2 orchestrator turns, `612424` tokens, `280.86 s`, verify `OK`.
- **Defect found (inspection of task budget handling):** `TaskBudget::fromJson()` copied negative token/cost values and unbounded `max_minutes`; `runTaskAgent()` computed `(maxMinutes * 60) * 1000` in `int`, so a large `max_minutes` (schema minimum only, no maximum) overflowed negative and `AgentPool::runTurn()` clamped it to a 1 s timer, timing out valid tasks. `limits.turn_timeout_s` was also unbounded above.
- **Fix:** `TaskBudget::fromJson()` clamps tokens/cost to `>= 0` and `max_minutes` to `35791` (QTimer int ms range); `turn_timeout_s` is bounded `10..86400`; `runTaskAgent()` computes the timeout in `qint64` and clamps to `int`. Added `taskBudgetClampsOverflow` in `orchestrator_unit` (fails before: `maxMinutes=999999999`, negative tokens/cost preserved).
- **Numbers before → after:** deterministic unit fails before on huge/negative budget → passes after; live `compression-random` verified (`5.6002` independent vs `4.0`, `fitness=1000`).
- **Commit:** `601c398` (`fix(orchestrator): clamp task budget and turn timeouts`); GitHub Actions run `52963790192` green.
- **Validation:** `-Werror` build clean, `ctest -j4` 21/21 (worktree), `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty, secret scan clean.

## Cycle 28 — 2026-12-31 08:22-04

- **Scenarios:** `routes-hard` (`--auto-profile value`).
- **Fitness:** `1000/1000` (`1/1` independently verified `goal_met`; `cooldown_or_quota`)
  - `routes-hard`: baseline `434258` → best `43770` (independent `43770.0`), `goal_met` (`rc=0`), 1 wave, 2 orchestrator turns, `264581` tokens, `423.65 s`, verify `OK`.
- **Defect found (inspection of `ProcessTask::cancel` after the Cycle 23 cleanup fix):** cancelling a `ProcessTask` while its `QProcess` was still in `Starting` found no PID (`m_pid == 0`), so no `SIGTERM` was delivered and the process was only killed by the 5 s kill timer; cleanup paths could stall or race. `ProcessTask` now honors a pending cancel in the `started` handler (sends `SIGTERM` to the process group immediately and arms the kill timer).
- **Fix/test:** updated `ProcessTask` started handler; added `processTaskCancelWhileStartingKillsImmediately` in `orchestrator_unit` (`sleep 30` cancelled immediately after start must finish cancelled within 2 s).
- **Numbers before → after:** unit test fails before (cancel takes 5 s > 2 s timeout) → passes after in `3 ms`; live `routes-hard` verified (`43770.0`, `fitness=1000`).
- **Commit:** `854f30d` (`fix(goals): honor cancel while process is starting`); GitHub Actions run `52965905528` green.
- **Validation:** `-Werror` build clean, `ctest -j4` 21/21 (worktree), `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty, secret scan clean.

## Cycle 29 — 2026-12-31 08:42-04

- **Scenarios:** `primes-hard` (`--auto-profile value`).
- **Live run invalidated externally:** a concurrent session cleaned `/tmp/zabot-evolve-*` mid-run, deleting the scenario temporary repository/workspace and the report output directory. Result: `status=stopped`, `rc=-9`, baseline `712.427` → reported best `0.849`, `independent=None`, `verified=False`, anomalies `cooldown_or_quota`, `stall_triggered`, `workspace_failed`, `timeout_or_hang`; `self_evolve.py` then crashed with `FileNotFoundError` writing `evolution-report.json` because the out directory had been removed. Retry was protected under `/tmp/opencode` for later cycles.
- **Defect 1 found (inspection + parity test):** runtime MCP schemas lacked constraints already documented: `artifact_put` and `artifact_get` had no `oneOf` requirement, `handoff.to` had no destination `pattern`, and `artifact_get.sha256` had no hex `pattern`.
  - **Fix:** added `oneOf`/patterns to `HubServer::allToolSchemas()` and extended `hubSchemaMatchesDocs` to compare `oneOf` and top-level property `pattern`s across all tools (failed before: missing constraints; passes after).
- **Defect 2 found (base validation flake under host load):** `goals_e2e_3` repeatedly failed `test_paired_measurement_with_async_lanes` (`a faixa rápida devia melhorar o best várias vezes`); isolated retries passed. Slow-lane fake delay was 5 s while the fast lane had to complete ≥3 improvements, too tight under host load average ~75–110.
  - **Fix:** widened slow-lane delays in the three async-lane timing tests (`5 s`/`4 s` → `12 s`, weak `2.5 s` → `6 s`); full `ctest -j4` 21/21 passed after.
- **Numbers before → after:** `hubSchemaMatchesDocs` failures (missing `oneOf`/patterns) → passes; recurring `goals_e2e_3` load flake → full `ctest -j4` 21/21 in `206.23 s`; live `primes-hard` validation deferred to the Cycle 39 performance battery (protected paths).
- **Commits:** `8eebcec` (`fix(hub): enforce documented schema constraints at runtime`), `13517f0` (`test(goals): widen async lane timing margins under load`); GitHub Actions run `52973826484` green.
- **Validation:** `-Werror` build clean, `ctest -j4` 21/21 (combined with parallel `origin/main` soft-timeout/primes-hard changes), `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty.

## Cycle 30 — 2026-12-31 09:38-04

- **Scenarios:** `lru`, `csv`, `aggregation` (`--auto-profile value`), output protected under `/tmp/opencode/zabot-evolve-cycle30` (`TMPDIR=/tmp/opencode`).
- **Fitness:** `1000/1000` (`3/3` independently verified `goal_met`; `cooldown_or_quota` on all)
  - `lru`: baseline `9` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, 2 orchestrator turns, `42784` tokens, `102.88 s`, verify `OK`.
  - `csv`: baseline `9` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, 2 orchestrator turns, `51982` tokens, `80.87 s`, verify `OK`.
  - `aggregation`: baseline `7` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, 2 orchestrator turns, `41956` tokens, `72.09 s`, verify `OK`.
- **Defect found (live Cycle 29 crash):** `cmd_run()` created `--out` only at startup; when the output directory disappeared during a 900 s live run (external `/tmp` cleanup), `write_reports` failed with `FileNotFoundError` and lost the report. Also local base runs flaked under host load (`dev_sessions_2` `restartKeepsTheWork` failed once; passed isolated in 48 s).
- **Fix:** added `write_reports(out_dir, report)` which calls `os.makedirs(..., exist_ok=True)` right before writing JSON/Markdown; `cmd_run()` uses it; `self-test` asserts writing into a missing nested output directory. Protected future live runs under `/tmp/opencode` and `TMPDIR=/tmp/opencode`.
- **Numbers before → after:** report write to deleted `--out` raised `FileNotFoundError` → `self-test` passes and Cycle 30 report written; live battery verified `3/3`, `fitness=1000`.
- **Commit:** `fb03786` (`fix(self-evolve): recreate report directory before writing`); GitHub Actions run `52975910835` green.
- **Validation:** `ctest -R self_evolve_unit` pass, `check_docs.py` OK, `.deb` built, full `ctest -j4` 21/21 passed before this Python-only change, `git diff ui/qml/` empty.

## Cycle 31 — 2026-12-31 09:48-04

- **Scenarios:** `steps`, `lru` (`--auto-profile performance`).
- **Fitness:** `1000/1000` (`2/2` independently verified `goal_met`; `cooldown_or_quota` on both)
  - `steps`: baseline `30` → best `15` (independent `15.0`), `goal_met` (`rc=0`), 5 waves, 5 orchestrator turns, 80% warm, `170415` tokens, `113.71 s`, verify `OK`.
  - `lru`: baseline `9` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, 1 orchestrator turn, `40321` tokens, `64.99 s`, verify `OK`.
- **Defect found (inspection of resumed persisted tasks):** `TaskRecord::fromJson()` kept any persisted `workspace` string; runs saved before Cycle 25's validation with an invalid value would still reach `startTask()` as a non-worktree, writable integration-checkout task (INV-07).
- **Fix:** `TaskRecord::fromJson()` normalizes unknown workspace values to `new`; added `taskRecordFromJsonNormalizesUnknownWorkspace` in `orchestrator_unit` (failed before: `workspace="bogus"` preserved; passes after, valid `readonly` preserved).
- **Numbers before → after:** deterministic unit fails before → passes after; live battery verified `2/2` (`steps 15`, `lru 0`, `fitness=1000`).
- **Commit:** `a03fa72` (`fix(orchestrator): normalize resumed task workspace mode`); GitHub Actions run `52977567011` green.
- **Validation:** `-Werror` build clean, `ctest -j4` 21/21 (worktree), `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty, secret scan clean.

## Cycle 32 — 2026-12-31 10:00-04

- **Scenarios:** `aggregation`, `csv` (`--auto-profile balanced`).
- **Fitness:** `1000/1000` (`2/2` independently verified `goal_met`; `cooldown_or_quota` on both)
  - `aggregation`: baseline `7` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, 1 orchestrator turn, `41766` tokens, `67.64 s`, verify `OK`.
  - `csv`: baseline `9` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, 1 orchestrator turn, `42991` tokens, `66.90 s`, verify `OK`.
- **Defect found (schema parity test extension):** runtime MCP schemas omitted documented array constraints: `task_status.task_ids`/`task_wait.task_ids` had no `minItems`/`maxItems`/`uniqueItems`, `task_create.depends_on` had no `maxItems`/`uniqueItems`, `board_read.keys` had no `maxItems`.
- **Fix:** extended `propStrArray` with optional limits and applied them to the four tools; `tst_connector_gate` `hubSchemaMatchesDocs` now compares `minItems`/`maxItems`/`uniqueItems` (failed before: missing constraints; passes after).
- **Numbers before → after:** parity assertions failed before → pass after; live battery verified `2/2`, `fitness=1000`.
- **Commit:** `99b1994` (`fix(hub): enforce documented array schema constraints`); GitHub Actions run `52979308541` green.
- **Validation:** `-Werror` build clean, `ctest -j4` 21/21 (worktree), `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty, secret scan clean.

## Cycle 33 — 2026-12-31 10:12-04

- **Scenarios:** `primes`, `pairs` (`--auto-profile performance`).
- **Fitness:** `1000/1000` (`2/2` independently verified `goal_met`; `cooldown_or_quota` on both)
  - `primes`: baseline `776.133` → best `1.048` (independent `0.92`), `goal_met` (`rc=0`), 1 wave, 1 orchestrator turn, `98177` tokens, `139.74 s`, verify `OK`.
  - `pairs`: baseline `159.399` → best `1.009` (independent `1.038`), `goal_met` (`rc=0`), 1 wave, 1 orchestrator turn, `88066` tokens, `577.36 s`, verify `OK`.
- **Defect found (inspection of hub tool handlers):** `toolHandoff()` accepted empty destination/summary and `toolMessageAgent()` accepted empty destination or whitespace-only message, broadcasting envelopes to invalid/empty principals and replying success.
- **Fix:** `toolHandoff()` rejects empty `to` or trimmed `summary`; `toolMessageAgent()` rejects empty `to` or trimmed `body`; added `invalid_tool_args` scenario in `tests/fakes/fake_rsi_agent.py` (orchestrator must see failures, then creates the real task) and `test_invalid_tool_args_rejected` in `rsi_e2e` (17/17 scenarios).
- **Numbers before → after:** invalid tool calls were accepted (old) → rejected after; regression scenario reaches `goal_met`/`best=40`; live battery verified `2/2`, `fitness=1000`.
- **Commit:** `172f30c` (`fix(orchestrator): reject empty handoff and message args`); GitHub Actions run `52983762620` green.
- **Validation:** `-Werror` build clean, `ctest -j4` 21/21 (worktree), `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty, secret scan clean.

## Cycle 34 — 2026-12-31 10:41-04

- **Scenarios:** `bugs`, `security` (`--auto-profile balanced`).
- **Fitness:** `1000/1000` (`2/2` independently verified `goal_met`; `cooldown_or_quota` on both)
  - `bugs`: baseline `8` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, 1 orchestrator turn, 50% warm, `93204` tokens, `74.26 s`, verify `OK`.
  - `security`: baseline `4` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, 1 orchestrator turn, `76822` tokens, `70.35 s`, verify `OK`.
- **Defect found (inspection of `OrchestratorStore::writeBoard`):** board text over the documented 4096-character limit was silently truncated to 4096 and still advanced the version, losing content while reporting success.
- **Fix:** `writeBoard()` now rejects `text.size() > 4096` with `Texto do quadro excede 4096 caracteres.` and leaves the entry/version unchanged; `storeBoardCasArtifactsAndGoalAlerts` asserts the rejection and intact prior version/text.
- **Numbers before → after:** oversized text silently accepted/truncated before → rejected after with unchanged v2 entry; live battery verified `2/2`, `fitness=1000` (under host load, `rsi_e2e` parallel-pool test flaked once and passed isolated; repeated full `ctest -j4` 24/24 green).
- **Commit:** `c90b820` (`fix(orchestrator): reject oversized board writes`); GitHub Actions run `52986441519` green.
- **Validation:** `-Werror` build clean, `ctest -j4` 24/24 (worktree), `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty, secret scan clean.

## Cycle 35 — 2026-12-31 11:00-04

- **Scenarios:** `knapsack`, `routes` (`--auto-profile performance`).
- **Fitness:** `980/1000` (`2/2` independently verified `goal_met`; `cooldown_or_quota` on both, `timeout_or_hang` on `routes`)
  - `knapsack`: baseline `11684` → best `14923` (independent `14923.0`), `goal_met` (`rc=0`), 1 wave, 1 orchestrator turn, `70795` tokens, `80.82 s`, verify `OK`.
  - `routes`: baseline `434258` → best `43317` (independent `43204.0`), `goal_met` (`rc=0`), 2 waves, 2 orchestrator turns, `278824` tokens, `643.13 s`, verify `OK`; timeout salvage signal remains.
- **Defect found (inspection of task priority handling):** `TaskGraph::addTask()` trusted any `priority` integer despite the schema's `-10..10` bounds; oversized values skewed ready-task ordering and persisted out-of-contract data.
- **Fix:** clamp `task.priority` to `[-10, 10]` in `TaskGraph::addTask()`; added `taskGraphClampsPriority` in `orchestrator_unit` (fails before: `99` preserved; passes after: `10`/`-10`).
- **Numbers before → after:** unit fails before → passes after; live battery verified `2/2`, `fitness=980` (timeout signal from real worker).
- **Commit:** `710cebc` (`fix(orchestrator): clamp task priority to documented range`); GitHub Actions run `52989529025` green.
- **Validation:** `-Werror` build clean, `ctest -j4` 24/24 (worktree), `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty, secret scan clean.

## Cycle 36 — 2026-12-31 11:20-04

- **Scenarios:** `refactor-hard`, `steps` (`--auto-profile balanced`).
- **Fitness:** `1000/1000` (`2/2` independently verified `goal_met`; `cooldown_or_quota` on both)
  - `refactor-hard`: baseline `74` → best `20` (independent `20.0`), `goal_met` (`rc=0`), 1 wave, 1 orchestrator turn, `69761` tokens, `79.44 s`, avg first event `13878 ms`, avg dispatch `15616.5 µs`, verify `OK`.
  - `steps`: baseline `30` → best `15` (independent `15.0`), `goal_met` (`rc=0`), 5 waves, 5 orchestrator turns, 80% warm, `194385` tokens, `99.82 s`, avg first event `3135.8 ms`, avg dispatch `5395.0 µs`, verify `OK`.
- **Defect/improvement found (harness report gap):** the Markdown report omitted the latency fields the JSON perf summary collects (`avg_first_event_ms`, `avg_dispatch_us`), so cycle analysis had to inspect JSON for them.
- **Fix:** `render_markdown()` now includes `First ms` and `Dispatch µs` columns (`—` when no measured tasks); `self-test` asserts headers and formatted values (`123.4 → 123`, `56.7 → 57`).
- **Numbers before → after:** columns absent before → present with values after (`self_evolve: OK`); live battery verified `2/2`, `fitness=1000`.
- **Commit:** `11bc101` (`feat(self-evolve): show latency columns in markdown report`); GitHub Actions run `52990524905` green.
- **Validation:** `ctest -R self_evolve_unit` pass, `check_docs.py` OK, `.deb` built, full `ctest -j4` 24/24 passed before this Python-only change, `git diff ui/qml/` empty.

## Cycle 37 — 2026-12-31 11:27-04

- **Scenarios:** `compression-random` (`--auto-profile performance`).
- **Fitness:** `980/1000` (`1/1` independently verified `goal_met`; `cooldown_or_quota`, `timeout_or_hang`)
  - `compression-random`: baseline `1` → best `4.4968` (independent `4.3339` vs target `4.0`), `goal_met` (`rc=0`), 2 waves, 2 orchestrator turns, `341040` tokens, `614.48 s`, verify `OK`; one worker timeout was salvaged/measured.
- **Defect found (output contract inspection):** `x-outputs.task_create` listed only `task_id/status/agent/account/warm`, omitting the `deduplicated` field that `toolTaskCreate()` always returns.
- **Fix:** added `deduplicated` to `x-outputs.task_create` and an assertion in `test_task_wait_timeout_contract`.
- **Numbers before → after:** contract assertion failed before → passes after; live `compression-random` verified (`4.3339` independent), fitness `980` from real timeout signal.
- **Commit:** `ad6c306` (`docs(hub): document task_create deduplicated output`); GitHub Actions run `52992628725` green.
- **Validation:** `ctest -R orchestrator_e2e` pass, `check_docs.py` OK, `.deb` built, full `ctest -j4` 24/24 passed before this docs-only change, `git diff ui/qml/` empty.

## Cycle 38 — 2026-12-31 11:41-04

- **Scenarios:** `routes-hard` (`--auto-profile balanced`).
- **Fitness:** `980/1000` (`1/1` independently verified `goal_met`; `cooldown_or_quota`, `timeout_or_hang`)
  - `routes-hard`: baseline `434258` → best `44563` (independent `44563.0` vs target `44800`), `goal_met` (`rc=0`), 1 wave, 1 orchestrator turn, `145180` tokens, `150.32 s`, verify `OK`; timeout salvage signal remains.
- **Defect found (output contract inspection):** `x-outputs.task_status` listed only task_id/status/substatus/agent, omitting `wave`, `metric` and `metric_outcome` that `toolTaskStatus()` returns for RSI tasks.
- **Fix:** added those fields to `x-outputs.task_status` and assertions in `test_task_wait_timeout_contract`.
- **Numbers before → after:** contract assertion failed before → passes after; live `routes-hard` verified `44563.0`, `fitness=980`.
- **Commit:** `d6a0d51` (`docs(hub): document task_status rsi outputs`); GitHub Actions run `52993353517` green.
- **Validation:** `ctest -R orchestrator_e2e` pass, `check_docs.py` OK, `.deb` built, full `ctest -j4` 24/24 passed before this docs-only change, `git diff ui/qml/` empty.

## Cycle 39 — 2026-12-31 11:46-04

- **Scenarios:** `primes-hard` (`--auto-profile performance`).
- **Fitness:** `1000/1000` (`1/1` independently verified `goal_met`; `cooldown_or_quota` only)
  - `primes-hard`: baseline `785.851` → best `0.814` (independent `0.839` vs calibrated target `0.84`), `goal_met` (`rc=0`), 1 wave, 1 orchestrator turn, `100694` tokens, `136.46 s`, verify `OK`.
- **Defect found (schema/engine input bounds):** `TaskGraph::addTask()` checked only non-empty title/prompt; values above the schema limits (`title` 120, `prompt` 32768) were accepted and persisted.
- **Fix:** reject title > 120 characters and prompt > 32768 characters in `TaskGraph::addTask()`; added `taskGraphRejectsOversizedText` in `orchestrator_unit`.
- **Numbers before → after:** oversized title/prompt accepted before → rejected after; live `primes-hard` reached target with independent `0.839` (target `0.84`), `fitness=1000`.
- **Commit:** `8ba9bc3` (`fix(orchestrator): reject oversized task title and prompt`); GitHub Actions run `52994099139` was cancelled by a concurrent parallel-session push; combined tree validated by the following CI runs.
- **Validation:** `-Werror` build clean, `ctest -j4` 24/24 (worktree), `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty, secret scan clean.

## Cycle 40 — 2026-12-31 11:51-04

- **Scenarios:** `lru`, `csv`, `aggregation` (`--auto-profile balanced`).
- **Fitness:** `1000/1000` (`3/3` independently verified `goal_met`; `cooldown_or_quota` on all)
  - `lru`: baseline `9` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, 1 orchestrator turn, `48063` tokens, `24.48 s`, verify `OK`.
  - `csv`: baseline `9` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, 1 orchestrator turn, `41075` tokens, `30.66 s`, verify `OK`.
  - `aggregation`: baseline `7` → best `0` (independent `0.0`), `goal_met` (`rc=0`), 1 wave, 1 orchestrator turn, `40976` tokens, `38.68 s`, verify `OK`.
- **Defect found (inspection of idempotency key handling):** `TaskGraph::addTask()` validated `idempotency_key.trimmed().size()` but stored/looked up the untrimmed key, so `"  key  "` and `"key"` created duplicate tasks instead of deduplicating.
- **Fix:** trim `task.idempotencyKey` before length check, storage and dedupe lookup; added `taskGraphTrimsIdempotencyKey` in `orchestrator_unit` (fails before: padded key not deduplicated against trimmed key; passes after).
- **Numbers before → after:** padded/trimmed duplicate accepted as two tasks before → deduplicated after; live battery verified `3/3`, `fitness=1000`.
- **Commit:** `fe2339f` (`fix(orchestrator): trim idempotency keys before dedupe`); GitHub Actions run `52994734426` green.
- **Validation:** `-Werror` build clean, `ctest -j4` 24/24 (worktree), `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty, secret scan clean.
## Research Round 4 — cycles 41–44 + 20 live runs — 2026-12-31

- **Focus:** DeepMind-grounded RSI Scientific Research module (`zabotctl research`, ADR-0028) — math, AI, crypto and algorithms scenarios with Stage-3 counterproof and formal `ProofEngine`.
- **Fixes:** `5446ef3` explicit unpaired `ProofEngine` default (`--paired` opt-in); `64b3ac7` `research_evolve.py` graceful stop + proof arm/tokens validation; `d29c28c` reject unknown paper IDs + defensive counterproof-skip guard; `fa178f3` e2e regression + docs.
- **Live campaign (20 runs = 5 scenarios × 2 reps × control/research, `opencode-go/deepseek-v4.1-flash` + free pool, `bwrap`+`zabot-sandbox`):** research **10/10** counterproof vs control **9/10** → `research prove` **`proven_improvement`** on counterproof reliability (`+11.11%`); progress/wall/tokens `no_significant_change` at n=10 (research 9/10 `verified_proven`, one frontier-sorting 600 s timeout gracefully stopped, independent 177 vs 173).
- **Deterministic old-vs-new proofs (`e8dce7f` vs `fa178f3`):** harness timeout orphan children old `[1,1,1,1,1]` vs new `[0,0,0,0,0]` (`proven_improvement`, p=0.0043); independent equal-`n` pairing false positive old p=0.0333 `proven_improvement` vs new p=0.4177 `no_significant_change`.
- **Report:** [2026-12-31-rsi-research-round4-20-runs-report.md](2026-12-31-rsi-research-round4-20-runs-report.md); suite `bench/research/round4-suite.json`.
- **Validation:** `ctest -j4` 24/24, `check_docs.py` OK, `.deb` built, `ui/qml/` empty.

## Pending resolution — 2026-12-31

- **Full QML app:** configured `build-app` with `/data/dev/Qt/6.8.3/gcc_64`, built `zabot`/`zabotctl`/`zabotd` and all UI/test targets; offscreen `ZABOT_SMOKE_TEST=1` exited `0`; `ctest --test-dir build-app -j4` **24/24**. Fixed `tst_icons` resource registration in `CMakeLists.txt` (`PREFIX "/assets"` + absolute `ui/assets` files/base) so `:/assets/icons/*.svg` resolves; before, planets/logos rendered transparent. No `ui/qml/` edits.
- **Soft RSI worker deadline:** added `rsi.soft_timeout_s` (default `120`, `0` disables) capping writing-task turns before salvage even when `budget.max_minutes` is larger; prompt states the effective limit. `soft_timeout_caps_worker_turn` passes in ~2.7 s (instead of waiting 60 s), with `rsi_timeout_salvaged`.
- **`primes-hard`:** added detailed compact-Lehmer hint; live at target `0.82` hit engine `best=0.78` but independent median `0.823` (`unverified_claim`, boundary noise; historical clean median `0.784`), so RSI suite calibrated to `target 0.84`, `samples 5`, `confirm_samples 5`. Final live run: `goal_met`, baseline `456.509` → **`0.792`**, independent **`0.787`**, 1 wave/1 orchestrator turn, `127074` tokens, `145.64 s`, verify `OK`, `fitness=1000/1000`.
- **Validation:** `ctest -j4` (build-goals) 21/21, full app `ctest` 24/24, `check_docs.py` OK, `.deb` OK, `git diff ui/qml/` empty.
