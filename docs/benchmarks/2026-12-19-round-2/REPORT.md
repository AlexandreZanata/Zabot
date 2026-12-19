---
id: benchmarks-2026-12-19-round-2
title: Continuous-goal benchmarks — round 2 (2026-12-19)
status: current
updated: 2026-12-19
related: [ADR-0010, ADR-0012, benchmarks, benchmarks-2026-12-18-opencode-go, arch-continuous-goals]
---

# Continuous-goal benchmarks — round 2, 2026-12-19

**62 runs with real agents** (243 agent turns), 2026-12-19, on the OpenCode Go account: DeepSeek V4.1 Flash
1214 (`ds`) and Muse Ember 1.1 (`muse`), plus the free tier. Round 2 follows the
[round-1 report](../2026-12-18-opencode-go/REPORT.md). It repeats runs to measure variance, closes the metric
loopholes round 1 found, adds a scenario that tests generalization, and compares the engine before and after
asynchronous lanes (ADR-0012). Each section ends with what to improve.

**Results**
- **Goals met:** 32 of 62. Every miss was a hard target at the edge of what the models reach in 18–30 minutes
  (`primes@hard`, `pairs@hard`, `routes@hard`, `compression-random@hard`), or the free tier being out of quota.
- **No processes left behind, no engine errors:**
  - lane failures were only `stopped` (time limit), `no_agent` (free quota) and three metric timeouts under load;
  - every attempt that started was closed in the journal;
  - peak RSS of the engine was 13 MB, on a shared host whose load averaged 2–31.
- **Turn failures by model:**
  - DeepSeek: 27 of 100 turns hit the 600 s timeout, all in hard research scenarios. The prompt
    states the time budget; the salvage measured the partial work.
  - Muse: 5 of 133.
  - "Cancelled" turns were cut by the run's time limit, not failures.
- **Free tier:** still out of quota since 2026-12-18 ~21:45. Every free turn got `quota`; the engine cooled down,
  recorded `no_agent` and never fell back to another model.

**Lessons**
- **A lucky measurement can end a run.** On `compression-random@hard` (corpora generated afresh for every sample), a
  compressor was kept at 9.83 against a 9.5 target and the run ended `goal_met`. Measured again, it scored
  9.13–9.48. That led to **goal confirmation** (`goal.metric.confirm_samples`, PR #5). With real agents it rejected
  two lucky 9.84s. With only 3 confirmation samples, one of two confirmed goals still measured 9.20 over 9 more
  samples. Confirmation must be sized to the noise.
- **Asynchronous lanes buy attempts, not quality, on a capability-bound task.** On `routes@hard`, ADR-0012 lanes made
  about 30% more lane attempts in the same 30 minutes than engine v2. The best tour was the same within noise, and
  no run reached the target with either engine.
- **Hints tuned on round 1 did not move the hard speed targets.** Instructions v2 (the round-1 lessons: measure
  first, change approach after two failed attempts) gave DeepSeek shorter turns and more iterations. The final ratios
  were within the run-to-run spread of v1, and Muse did worse. The `pairs` hint named the round-1 solution, and Muse
  stopped exploring as soon as it had it. Hints should teach how to search, not hand over the answer.
- **Easy scenarios stay easy and repeatable:** 24 of 24 repetitions met their goal in the first iteration. Time to
  goal still varied up to 2.8× for the same model and task (DeepSeek on `csv`: 11–31 s).

## Setup

| Item | Value |
|---|---|
| Engine | `zabotctl goal`, Qt 6.8.3 qtbase, Release. **v2** = main after PR #2 (round 1's final engine). **async-pr4** = PR #4 (asynchronous lanes, ADR-0012). **confirm** = PR #5 (goal confirmation, on top of async lanes). Each run records its engine |
| Agent | OpenCode 2.5.1 over ACP (`opencode acp`), model pinned per profile |
| Models | DeepSeek V4.1 Flash 1214 (`ds`), Muse Ember 1.1 (`muse`); free: DeepSeek V4.1 Flash Free (`ds-free`) |
| Harness | [`bench/goals/`](../../../bench/goals/README.md); every run records the scenario's `metric_rev` and the engine label |
| Host | Shared Linux host, 16 cores; load average 2–31 during the runs (recorded per run) |

## What changed since round 1

| Change | Why (round-1 finding) |
|---|---|
| Speed metric **v4** for `primes`/`pairs`: cost = max(wall time, CPU of the whole process tree), candidate loaded from source, bytecode caches ignored, native modules refused, orphaned workers reaped and counted ([`costclock.py`](../../../bench/goals/scenarios/primes/project/bench/costclock.py)) | v3 compared wall time, so six forked workers beat the single-core reference |
| Readability gate `tests/test_style.py` in `primes`, `pairs`, `compression-random` | Round-1 winners minified code to cut compile time |
| Hard targets recalibrated on metric v4: `primes` 0.78, `pairs` 0.82 | Just below the best round-1 solutions measured with v4 (0.80–0.84 and 0.85–0.89) |
| New scenario `compression-random`: two corpora generated afresh for every sample, decompress in a fresh interpreter | `compression` used one fixed corpus; does the winning code generalize? |
| Instructions **v2** for `primes`/`pairs` | Round-1 lessons as process hints |
| Engine: asynchronous lanes (PR #4), CI (PR #3), goal confirmation (PR #5) | Round-1 "what to improve" items |

## 1. Variance on the easy scenarios

`refactor`, `lru`, `bugs`, `csv` × `solo:ds`, `solo:muse` × 3 repetitions, instructions v1.

| Scenario | ds: time to goal (s) | muse: time to goal (s) | Goal met |
|---|---|---|---|
| `refactor` | 20, 23, 25 | 13, 15, 16 | 6/6 |
| `lru` | 11, 14, 15 | 9, 9, 10 | 6/6 |
| `bugs` | 14, 15, 18 | 12, 12, 13 | 6/6 |
| `csv` | 11, 22, 31 | 18, 21, 22 | 6/6 |

All 24 runs met the goal in the first iteration. These scenarios now only check that the loop works; they no
longer separate the models.

**To improve:** keep them as smoke tests of the loop. Add harder variants if they are meant to rank models.

## 2. Speed with metric v4 (`primes@hard`, `pairs@hard`)

Two repetitions per cell. Each cell shows the best cost ratio per run (lower is better), with goals met in bold.

| Scenario (target) | Instructions | ds | muse |
|---|---|---|---|
| `primes@hard` (0.78) | v1 | **0.769**, 0.854 | 0.825, 0.791 |
| `primes@hard` (0.78) | v2 | 0.800, 0.831 | 0.849, 0.844 |
| `pairs@hard` (0.82) | v1 | 0.908, 0.905 | 0.891, 0.877 |
| `pairs@hard` (0.82) | v2 | 0.891, 0.899 | 0.918, 0.917 |

- **Metric v4 held:** no winning diff used parallel workers, caches, tables or minified code. The one goal met
  (DeepSeek, `primes`, 0.769) is a 70-line Lehmer prime count with a 210-wheel φ.
- **The two models fail differently:**
  - DeepSeek used the whole 600 s turn, with 57–62 tool calls and 2.4–3.2 M tokens per turn (mostly cached reads).
    It hit the timeout although the prompt gives the time budget. With 0.4 h per run, that left 2–4 iterations.
  - Muse finished every turn (p50 30–60 s) and used all 6 iterations, then plateaued: 3 of 6 attempts were not
    better.
- **v2 hints:**
  - DeepSeek: more finished turns (2/4 and 3/5 vs 1/2 and 0/3), a similar best;
  - Muse on `primes`: worse (0.844–0.849 vs 0.791–0.825);
  - `pairs`: DeepSeek 0.891–0.899 vs 0.905–0.908. Muse adopted the hinted `Counter` approach in the first
    iteration (0.917) and changed nothing in the next 5 attempts. It reported that it had tried manual dicts,
    `_count_elements`, histograms, `set`/`filter` and loop variants, and that the target looked unreachable in
    readable pure Python. The stall alert fired, as designed.

**To improve:**
- Make "one experiment per turn, at most two measurements" a hard rule in the instructions, or let the engine end a
  turn early to salvage it.
- Give a plateaued single agent a different role: a monitor or a second model proposing a new approach.
- These targets sit at the frontier of both models. Keep them as the benchmark for future models and engine changes.
- **`pairs@hard` at 0.82 may be out of reach for readable pure Python.** The best of this round was 0.877, and both
  agents ran out of ideas. 0.85, the best round-1 solution, would still separate the models.
- **Hints that hand over the known answer anchor the agent.** The v2 `pairs` hint named the round-1 solution, and
  Muse stopped exploring once it had it. Teaching hints should describe how to search, not where the answer is.

## 3. Generalization: `compression-random`

The round-1 compressors were re-measured on corpora generated afresh (two samples each):

| Round-1 run (`compression@hard`, v1) | Fixed corpus | Fresh corpora (2 samples) |
|---|---|---|
| `solo:ds` | 6.73 | 9.19, 8.51 |
| `graph` | 6.33 | 8.17, 7.65 |
| `monitor` | 6.06 | 7.33, 7.66 |
| `duel` | 6.35 | 7.12, 7.65 (fails the style gate) |
| `effort:ds:high` / `effort:ds:low` | 5.31 / 6.02 | 7.29, 7.01 / 6.93, 6.88 |
| `solo:muse` | 5.36 | 6.55, 6.54 |
| `effort:muse:high` / `effort:muse:low` | 5.22 / 4.88 | 5.70, 5.57 / 4.93, 5.56 (both fail the style gate) |
| `free-subagents` (format-specific: a header dictionary of the corpus's words, sentences coded against it) | 6.13 | 2.25, 2.03 |

The fresh corpora are more compressible than the fixed one, so the ratios are comparable only within a column. The
adaptive coders kept their order and all improved. The format-specific compressor, which was nearly the best on the
fixed corpus, fell to last.

Round 2 on the new scenario (instructions v1):

| Batch | Target | ds | muse | Notes |
|---|---|---|---|---|
| Calibration | 8.0 | **8.64**, **8.67** | **8.87**, **8.52** | Every run met it in the 1st iteration; the target was raised to 9.5 |
| Engine v2 | 9.5 | 9.16, 9.32 | 9.33, **9.83** | 9.83 was lucky: 9.13–9.48 when measured again |
| Engine confirm, `confirm_samples: 3` | 9.5 | 9.20, **9.69** | 9.47, **9.54** | Muse r1 had two lucky 9.84s, rejected; DeepSeek's confirmed 9.69 measured 9.20 over 9 more samples, Muse's 9.54 measured 9.69 |

In [`tables.md`](tables.md) the three batches are `compression-random@hard [fbb6552b]`, `[7f727e10]` and
`[9091a81e]`, in this order: the evaluator and the spec changed between them, so each has its own measurement
revision.

- **The noise is in the scenario.** Each sample draws a new vocabulary size, so the compressibility of the corpus
  itself changes. Single samples of one compressor ranged 8.5–10.4. The median of 3 still moved about ±0.5, five
  times `min_delta` (0.1), so some "improvements" kept along the way were noise too.
- **Every winning diff was legitimate:** adaptive context models with arithmetic coding, 540–870 added lines, all
  passing the style gate. Re-measured with the hardened evaluator (decompress in a fresh process), they scored
  within the same spread.

**To improve:**
- `compression-random` now confirms with 9 samples.
- **Paired measurement:** score the candidate and the current best on the same corpora (common random numbers).
  `min_delta` then compares like with like. This is a proposed engine feature.

## 4. Asynchronous lanes vs engine v2 (`routes@hard`)

Same scenario, structures and instructions, run at the same time on the same host (load about 21–24), two
repetitions. Lane attempts for v2 are iterations × 2 lanes.

| Structure | Engine | Lane attempts | Turns finished | Best tour (target 42 500) | Kept via |
|---|---|---|---|---|---|
| `duel` | v2 | ≈6 | 1/6 | 43 218 | — |
| `duel` | v2 | ≈10 | 6/10 | 43 076 | — |
| `duel` | async | 12 | 10/13 | 43 191 | direct 2 |
| `duel` | async | 9 | 4/9 | 43 206 | direct 3 |
| `monitor` | v2 | ≈6 | 6/9 | 43 154 | — |
| `monitor` | v2 | ≈8 | 7/11 | 43 284 | — |
| `monitor` | async | 8 | 6/11 | 43 246 | direct 1 |
| `monitor` | async | 11 | 12/16 | 43 216 | direct 3, replaced 1 |

- **Throughput:** about 30% more lane attempts in 30 minutes (40 vs about 30), mostly in `duel`, where the fast Muse
  lane no longer waits for DeepSeek's long turns.
- **Quality:** the same within noise, and no run of either engine reached 42 500. Round 1 got no closer (best
  43 128). `routes@hard` is bound by the models, not by scheduling.
- **Load:** three runs, two of them on v2, lost one measurement each to the metric's own timeout under the host's
  load. This hit both engines.
- **Correctness with real agents:** both new candidate paths showed up in real runs:
  - `replaced`: a candidate built on an old best was still better and was kept with its measured tree;
  - `rebase_conflict`: a candidate that conflicted on `routes.py` and did not beat `best` alone was discarded.

  There were no CAS failures, and every attempt that started was closed in the journal.

**To improve:**
- Single-file research almost never benefits from `rebased`. Lanes on different files would.
- A structure with one cheap, fast explorer lane and one slow, deep lane would use the asynchrony better than two
  symmetric lanes.

## 5. Free tier

Two `steps` runs with `solo:ds-free` got `quota` on all 10 turns. The engine waited out the cooldowns, recorded
`no_agent` and ended at the time limit without falling back to a paid model. That is the behavior ADR-0010 asks
for (pinned model, failover only to the agents the spec lists). The rest of the free batch was cancelled to save
time.

**To improve:** the harness should probe a profile's quota with one cheap turn before it starts a batch of runs.

## Engine and harness changes made from these results

- [PR #3](https://github.com/AlexandreZanata/Zabot/pull/3) — CI: goal engine built with `-Werror`, `ctest` with bwrap,
  docs check.
- [PR #4](https://github.com/AlexandreZanata/Zabot/pull/4) — asynchronous lanes (ADR-0012), accepted after section 4.
- [PR #5](https://github.com/AlexandreZanata/Zabot/pull/5) — `goal.metric.confirm_samples` (section 3).
- This round's harness: metric v4, readability gate, `compression-random`, instructions v2, and `attempts` /
  `kept_via` / `goal_confirmations` in `runs.jsonl`.

## Data

- [`tables.md`](tables.md): every run, per scenario and per model, with the generated "what to improve" notes.
- [`runs.jsonl`](runs.jsonl), [`turns.jsonl`](turns.jsonl): filtered by `bench/goals/report.py --export` (no
  prompts, answers, local paths or account data).
