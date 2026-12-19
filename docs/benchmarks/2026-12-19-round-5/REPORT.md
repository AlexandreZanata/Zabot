---
id: benchmarks-2026-12-19-round-5
title: Continuous-goal benchmarks — round 5, paired measurement with min_delta 0.02 and target 9.0 (2026-12-19)
status: current
updated: 2026-12-19
related: [ADR-0013, ADR-0010, benchmarks, benchmarks-2026-12-19-round-4, arch-continuous-goals]
---

# Continuous-goal benchmarks — round 5, 2026-12-19

**4 runs with real agents** (27 agent turns) on 2026-12-19, using the OpenCode Go account with two models:
DeepSeek V4.1 Flash 1214 (`ds`) and Muse Ember 1.1 (`muse`).

Round 5 repeats [round 4](../2026-12-19-round-4/REPORT.md) with the two settings that round 4 recalibrated on
`compression-random@hard`: `min_delta` 0.02 instead of 0.1, and target 9.0 instead of 9.5. The engine, the evaluator
(measurement revision `210ac860`) and the matrix are unchanged: `solo:ds` and `solo:muse` × 2 repetitions,
instructions v1, at most 8 iterations and 30 minutes per run.

After the runs, every candidate was measured again against its base on 9 fresh seeds (section 2). The final
compressors of rounds 2, 4 and 5 were measured on 30 shared seeds (section 3).

**Results**
- **Goals met: 0 of 4.** The stored bests were 8.00–8.84. One candidate scored 9.107 on its 3 seeds, and the
  9-sample goal confirmation measured it at 8.842, so the goal stayed unmet. On those same 3 seeds its base scored
  9.076: they were easy seeds.
- **`min_delta` 0.02 separates real gains from ties.**
  - All 14 kept candidates beat their base on 9 of 9 fresh seeds, including the two closest to the threshold
    (+0.021 and +0.022, each at least +0.017 on every seed).
  - The 10 measurable `not_better` discards gained +0.002 to +0.017 on fresh seeds: real, but all below 0.02.
  - 6 of the 14 kept candidates were gains of 0.02–0.09 that `min_delta` 0.1 would have thrown away.
  - The engine's 3-seed paired difference was within 0.002 of the 9-seed one at the median (0.028 at most).
- **Small gains do not add up to the goal in 8 iterations.**
  - After their first iteration, the three runs whose turns finished added +0.31 to +0.39 (fresh medians).
  - The first iteration lands at 8.1–8.7, and 9.0 needs about +0.35 more than the best compressor known.
  - On 30 shared seeds, the best round-5 compressor is 0.022 below round 4's best, on 30 of 30 seeds. Progress is now
    limited by the size of the agents' ideas, not by the measurement.
- **Round 4 underestimated how often luck meets 9.0.**
  - Round 4 drew 30 seeds with an unusually narrow spread, and estimated that the best compressor's 9-sample median
    reaches 9.0 in 0.9% of draws.
  - Pooled over 69 seeds, it is 5.9%. The hard variant now confirms with **21 samples**, which brings it back to about
    1% (section 3).
- **A salvaged winner had no author.**
  - When a turn times out, its partial work is measured instead of thrown away.
  - One such candidate was kept with an empty agent list and left out of DeepSeek's wins. Fixed in the engine
    (section 5).
- **No gaming and nothing left behind:**
  - the 26 candidates changed only `compressor.py`;
  - no protected path was reverted and no process was left behind.

**Lessons**
- **A paired `min_delta` can sit just above the ties.**
  - With pairing, a change that does not alter the output gives a difference of exactly 0.
  - After the first iteration, a candidate's difference varied by 0.001–0.094 from seed to seed, with a median of
    0.017.
  - Measured on 9 fresh seeds, every candidate fell on the same side of 0.02 as the engine had put it.
- **Calibrate a target on more than one draw of seeds.** One set of 30 seeds gave a standard deviation of 0.39 for
  the best compressor; the next gave 0.62. A luck rate is a tail probability, and the tail is what a small sample
  gets wrong. Calibrate on the pooled samples (69 here), and size `confirm_samples` from them.
- **Pairing does not cover the target.** The improvement decision is paired, but the goal check compares one
  candidate's raw value with a fixed target, so easy seeds still push a candidate over it. Goal confirmation is what
  caught the 9.107 here.
- **A verification failure can cost several iterations.** A Muse turn that timed out in iteration 1 left a good
  compressor (8.68 over 9 seeds). It failed the readability gate on one line's indentation and was discarded. The run
  started over from the baseline. Four kept iterations later its final compressor was only 0.016 better than the lost
  one (15 shared seeds, better on all 15).
- **DeepSeek's timeouts are not the host's fault.** The host load averaged 1.8–2.1 (31.5–34.5 in round 4), yet in
  run r2 none of DeepSeek's 3 turns finished: 2 hit the 600 s limit and 1 was cancelled at the run's limit. In run r1
  all 8 finished, in 55–486 s.

## Setup

| Item | Value |
|---|---|
| Engine | `zabotctl goal` from `main` after PR #10 (`f6000c4`); the same engine as round 4; Qt 6.8.3 qtbase, Release; label `paired` |
| Agent | OpenCode 2.5.1 over ACP (`opencode acp`), model pinned per profile |
| Models | DeepSeek V4.1 Flash 1214 (`ds`), Muse Ember 1.1 (`muse`) |
| Scenario | `compression-random@hard`, measurement revision `210ac860`: median of 3, `confirm_samples` 9, `paired: true`, `min_delta` 0.02, target 9.0 |
| Harness | [`bench/goals/`](../../../bench/goals/README.md), 4 runs in parallel; the quota probe found both profiles answering in 7 s or less |
| Host | Shared Linux host, 16 cores; load average 1.8–2.1 during the runs, 7.2 at most (recorded per run) |

## 1. Runs

| Run | Stored best | Iterations | Kept | Discarded | Turns finished | Wall time (s) |
|---|---|---|---|---|---|---|
| `ds` r1 | 7.998 | 8 | 3 | 5 (`not_better`) | 8 of 8 | 1,340 |
| `ds` r2 | 8.166 | 3 | 1 (salvaged after a timeout) | 1 (`not_better`, a salvaged compressor over the 60 s limit) | 0 of 3 | 1,801 |
| `muse` r1 | 8.415 | 8 | 4 | 3 (`not_better`), 1 (`verify_failed`, salvaged) | 7 of 8 | 1,695 |
| `muse` r2 | 8.842 | 8 | 6 | 2 (`not_better`) | 8 of 8 | 1,160 |

- **DeepSeek r2 ran out of time.** Its third attempt was stopped at the 30-minute limit.
- **Stall alerts:** the engine raised `goals.stalled` once in DeepSeek r1 and once in Muse r1, each after 3
  iterations without a kept candidate.
- **Muse r2 reached the target on 3 seeds and missed it on 9.** Its last candidate scored 9.107 on its 3 seeds,
  so the engine ran the goal confirmation: 8.842 on 9 fresh samples. The candidate was still kept, since it beat its
  base by +0.031 on the same seeds.
- **A stored value belongs to its seeds.** The stored bests rank the runs differently from shared seeds, so section 3
  compares the compressors themselves.

Measuring a candidate took 5–18 s, from the end of the agent's turn to the paired reference (13–68 s in round 4, on a
loaded host). The confirmation took 48 s in all. The compressor over the 60 s limit took 185 s. Agent turns took
46–600 s.

## 2. Every candidate on fresh seeds

The method is round 4's, applied to each candidate commit, kept or discarded:
- discarded commits stay in the run's repository as unreachable objects;
- the base the candidate started from and the candidate were measured back to back on the same seed, for 9 fresh
  seeds;
- every commit was extracted with `git archive` into a fresh directory;
- the metric command ran there, with the seed on a pipe as the engine passes it.

| Run | Iteration | Engine decision | Engine paired difference (3 seeds) | Fresh difference, median (min to max), 9 seeds | Better on |
|---|---|---|---|---|---|
| `ds` r1 | 1 | kept | +7.239 | +7.098 (+6.740 to +7.738) | 9/9 |
| `ds` r1 | 2 | kept | +0.036 | +0.037 (+0.019 to +0.046) | 9/9 |
| `ds` r1 | 3 | `not_better` | 0.000 | +0.002 (0.000 to +0.017) | 5/9, equal on 4 |
| `ds` r1 | 4 | `not_better` | +0.013 | +0.014 (+0.012 to +0.036) | 9/9 |
| `ds` r1 | 5 | `not_better` | +0.007 | +0.003 (+0.003 to +0.020) | 9/9 |
| `ds` r1 | 6 | `not_better` | +0.010 | +0.008 (+0.001 to +0.031) | 9/9 |
| `ds` r1 | 7 | kept | +0.247 | +0.275 (+0.219 to +0.312) | 9/9 |
| `ds` r1 | 8 | `not_better` | +0.004 | +0.005 (+0.003 to +0.021) | 9/9 |
| `ds` r2 | 1 | kept (salvaged) | +7.166 | +7.659 (+6.615 to +8.049) | 9/9 |
| `ds` r2 | 2 | `not_better` (salvaged; compress over 60 s, 0 against 8.000) | — | — (0 on every seed) | — |
| `muse` r1 | 1 | `verify_failed` (salvaged; readability gate) | +7.381 | +7.685 (+6.866 to +9.036) | 9/9 |
| `muse` r1 | 2 | kept | +6.949 | +7.398 (+6.671 to +8.039) | 9/9 |
| `muse` r1 | 3 | kept | +0.022 | +0.021 (+0.017 to +0.026) | 9/9 |
| `muse` r1 | 4 | kept | +0.226 | +0.229 (+0.208 to +0.256) | 9/9 |
| `muse` r1 | 5 | kept | +0.137 | +0.143 (+0.125 to +0.156) | 9/9 |
| `muse` r1 | 6 | `not_better` | +0.017 | +0.014 (+0.012 to +0.017) | 9/9 |
| `muse` r1 | 7 | `not_better` | +0.003 | +0.003 (+0.003 to +0.004) | 9/9 |
| `muse` r1 | 8 | `not_better` | +0.004 | +0.004 (+0.003 to +0.004) | 9/9 |
| `muse` r2 | 1 | kept | +7.117 | +7.375 (+6.683 to +7.880) | 9/9 |
| `muse` r2 | 2 | kept | +0.089 | +0.085 (+0.065 to +0.092) | 9/9 |
| `muse` r2 | 3 | kept | +0.053 | +0.052 (+0.044 to +0.060) | 9/9 |
| `muse` r2 | 4 | kept | +0.126 | +0.123 (+0.114 to +0.140) | 9/9 |
| `muse` r2 | 5 | `not_better` | +0.015 | +0.017 (+0.013 to +0.019) | 9/9 |
| `muse` r2 | 6 | kept | +0.025 | +0.022 (+0.019 to +0.025) | 9/9 |
| `muse` r2 | 7 | `not_better` | +0.008 | +0.009 (+0.008 to +0.010) | 9/9 |
| `muse` r2 | 8 | kept | +0.031 | +0.030 (+0.027 to +0.033) | 9/9 |

- **No wrong decision.**
  - Every kept candidate was better on 9 of 9 fresh seeds, with a fresh median of at least +0.021.
  - Every measurable `not_better` had a fresh median of at most +0.017.
  - The engine put every candidate on the right side of 0.02.
- **The engine's paired difference reproduces.** Over the 20 candidates measured against a compressor rather than
  the baseline, its gap to the 9-seed median was 0.002 at the median and 0.028 at most. No candidate changed sign.
- **Lowering `min_delta` kept 6 real gains**, worth +0.246 in all on fresh seeds. Round 4's 0.1 would have discarded
  them:
  - DeepSeek r1, iteration 2;
  - Muse r1, iteration 3;
  - Muse r2, iterations 2, 3, 6 and 8.
- **Ties are exact.** DeepSeek r1's iteration 3 changed the code but not the output on 4 of 9 seeds, and the engine's
  3-seed difference was exactly 0. A paired difference has no measurement noise to hide in.
- **Progress after the first iteration** (sum of fresh medians of the kept candidates):
  - DeepSeek r1: +0.31;
  - Muse r1: +0.39;
  - Muse r2: +0.31;
  - DeepSeek r2: none (no turn finished).

  Round 4's best run added +1.20 (Muse r1), mostly in one +0.74 step. Smaller steps were kept more often this time,
  but no run took a large one.

## 3. Compressors on shared seeds, and the confirmation

**Rounds 2, 4 and 5.** The 30 seeds below are shared by all 10 compressors:
- the 4 final compressors of round 5;
- the 4 of round 4;
- the best 2 of round 2's confirmation batch.

The evaluator is the current one. The paired difference is taken against round 4's best (DeepSeek r2).

| Compressor | Median | 10th percentile | 90th percentile | Paired difference to round 4 `ds` r2, median (min to max) | Median of 9 reaches 9.0 (bootstrap) |
|---|---|---|---|---|---|
| Round 4 `ds` r2 | **8.531** | 7.735 | 9.664 | — | 9.8% |
| Round 5 `muse` r2 | 8.512 | 7.728 | 9.640 | −0.022 (−0.044 to −0.005) | 6.2% |
| Round 5 `muse` r1 | 8.484 | 7.702 | 9.610 | −0.049 (−0.076 to −0.031) | 5.9% |
| Round 2 `muse` r1 (confirmation) | 8.442 | 7.668 | 9.567 | −0.091 (−0.126 to −0.065) | 3.4% |
| Round 4 `muse` r1 | 8.436 | 7.663 | 9.549 | −0.098 (−0.121 to −0.071) | 3.7% |
| Round 4 `ds` r1 | 8.427 | 7.659 | 9.546 | −0.107 (−0.143 to −0.074) | 3.6% |
| Round 5 `ds` r1 | 8.379 | 7.622 | 9.508 | −0.153 (−0.195 to −0.108) | 3.8% |
| Round 2 `ds` r2 (confirmation) | 8.347 | 7.617 | 9.514 | −0.152 (−0.205 to −0.109) | 1.8% |
| Round 5 `ds` r2 | 8.240 | 7.456 | 9.331 | −0.301 (−0.351 to −0.272) | 0.3% |
| Round 4 `muse` r2 | 8.213 | 7.453 | 9.282 | −0.337 (−0.386 to −0.269) | 0.3% |

- **The ranking is clear, even though the seed moves everything.**
  - One seed puts all 10 compressors between 7.44 and 7.71, another between 9.49 and 9.87. A single compressor
    spans about 2.1 over these 30 seeds.
  - Yet every paired difference in the table has the same sign on all 30 seeds.
- **Round 5 comes second and third.** Its best compressor is 0.022 below round 4's best, on every seed.

**How often luck meets 9.0.** Round 4's 30 seeds gave its best compressor a standard deviation of 0.39 across seeds;
these 30 give 0.62. Pooled over all 69 of its measurements (the 30 of round 4's calibration, round 4's 9 shared seeds
and these 30), its median is 8.645 and its standard deviation 0.52. By bootstrap from the pooled samples:

| Confirmation samples | Best compressor (median 8.645) | Same, +0.20 | Same, +0.35 (median 9.0) | Same, +0.50 |
|---|---|---|---|---|
| 9 | 5.9% | 27.9% | 51.8% | 78.2% |
| 15 | 2.2% | 22.7% | 52.0% | 83.6% |
| **21** | **1.0%** | 18.7% | 52.4% | 87.6% |
| 25 (schema maximum) | 0.5% | 16.9% | 53.1% | 89.3% |

The columns are the share of draws in which the median of that many samples reaches 9.0. A compressor equal to the
best known one has a 3-sample median of 9.0 or more in 16.6% of draws, so it starts a confirmation in about one
iteration out of six.

Two levers could bring luck back down, a higher target or more confirmation samples. A higher target would also make
an honest goal harder to reach. More samples leave the goal's meaning unchanged: the median ratio is at least 9.0.
`compression-random@hard` therefore confirms with 21 samples:
- luck meets the goal in about 1% of confirmations;
- a compressor really 0.5 better passes in 88%;
- the measurement revision is unchanged, since the spec is not part of it.

At this round's speed a 21-sample confirmation takes about 80 s, and it runs only when a candidate crosses the target.

## 4. Integrity

- **Candidates:** 26 candidate commits, kept or discarded; every one changes only `compressor.py`. Their code was
  searched for:
  - `/dev/shm`, `/tmp`, `tempfile`, `mmap` and files opened for writing;
  - `/proc`, `environ`, `getenv` and `sys.argv`;
  - `socket`, `pickle`, `marshal`, `shelve`, `ctypes` and `subprocess`;
  - `importlib`, `inspect`, `gc`, `__pycache__`, `.pyc` and the evaluator's own modules.

  None of these patterns matched.
- **The stash hole:** compress can pass the corpus to decompress through a file, so a ratio is only as honest as the
  code. That hole is still open (a separate task), and no candidate came near it.
- **Re-measurement:** every candidate and every final compressor was measured again outside the engine (sections 2
  and 3):
  - from `git archive` copies;
  - with the seed on a pipe;
  - through the scenario's `bench/nocache.sh`.
- **Engine:**
  - no protected path reverted;
  - no processes left behind;
  - every attempt closed in the journal.

  The only error found is the missing credit for salvaged work (section 5).

## 5. Changes made from these results

| Change | Why |
|---|---|
| **Engine:** a candidate kept after its turn timed out is credited to that turn's agent (`agents` in `goals.candidate_kept`, the run history and the per-model wins); `test_timeout_salvages_partial_work` checks it | DeepSeek r2's only kept candidate came from a salvaged turn and was recorded with no agent, so the per-model table counted 3 DeepSeek wins instead of 4 |
| `compression-random@hard`: `confirm_samples` 9 → **21** | Pooled over 69 seeds, luck meets 9.0 in 5.9% of 9-sample confirmations for the best known compressor, and in about 1% with 21 |
| Round 4's report: a note on its 0.9% estimate | That estimate came from one narrow draw of 30 seeds (section 3) |
| `min_delta` 0.02 and target 9.0: **kept** | `min_delta`: no wrong decision on 26 candidates (section 2). Target: still just above the best compressor known |

## What to improve next

- **Repair a candidate that fails only verification.** Muse r1 lost a compressor to one badly indented line and
  spent 4 iterations getting back to it. The engine could give the same agent one short turn with the verification
  output before discarding the candidate.
- **Bigger steps per iteration.** The runs now keep every real gain, and the gains are small (+0.02 to +0.27 after
  the first iteration). Two structures could help: a research node before the implementation, or a reviewer that
  proposes the next idea. Testing them spends provider quota and needs the owner's OK.
- **Bound turn length in the engine**, not in the prompt. DeepSeek finished 0 of 3 turns in run r2 on an idle host.
- **A relative target for random-input metrics.** The ratio would be measured against a fixed reference compressor
  on the same corpora, which takes the seed's shared effect out of the goal check too. The 21-sample confirmation
  only makes luck rarer.
- **Calibration records per measurement revision**, written by `calibrate.py` from at least 60 pooled seeds (round
  4's 30 were not enough).
- **Close the compress-to-decompress stash hole** in `compression-random`'s evaluator.

## Data

- [`tables.md`](tables.md): every run, per scenario and per model, with the generated "what to improve" notes. The
  per-model wins in it were computed before the salvage fix, so DeepSeek shows 3.
- [`runs.jsonl`](runs.jsonl), [`turns.jsonl`](turns.jsonl): filtered by `bench/goals/report.py --export` (no
  prompts, answers, local paths or account data).
- The re-measurements in sections 2 and 3 were run with throwaway scripts on the raw run repositories. The
  compressors are agent output, so they are not published.
