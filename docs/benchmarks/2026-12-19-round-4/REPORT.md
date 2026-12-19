---
id: benchmarks-2026-12-19-round-4
title: Continuous-goal benchmarks — round 4, paired measurement (2026-12-19)
status: current
updated: 2026-12-19
related: [ADR-0013, ADR-0010, benchmarks, benchmarks-2026-12-19-round-2, benchmarks-2026-12-19-round-3, arch-continuous-goals]
---

# Continuous-goal benchmarks — round 4, 2026-12-19

**4 runs with real agents** (26 agent turns) on 2026-12-19, using the OpenCode Go account with two models:
DeepSeek V4.1 Flash 1214 (`ds`) and Muse Ember 1.1 (`muse`).

Round 4 is the run that [ADR-0013](../../adr/0013-paired-goal-measurement.md) asked for before acceptance. It runs
`compression-random@hard` with paired measurement (`goal.metric.paired`): each candidate is compared only with its
base, measured on the candidate's own seeds.

The matrix is the one of round 2's confirmation batch: `solo:ds` and `solo:muse` × 2 repetitions, instructions v1, at
most 8 iterations and 30 minutes per run. After the runs, every candidate and every known final compressor was
measured again outside the engine (sections 2 and 3).

**Results**
- **Goals met: 0 of 4.** The best stored values were 8.33–8.79, against the 9.5 target.
- **ADR-0013 holds up with real agents.** Every candidate was re-measured against the commit it started from, on 9
  fresh seeds:
  - all 10 kept candidates were better on 9 of 9 seeds;
  - the engine's paired differences, from 3 seeds, matched the fresh ones within 0.08 (median 0.01), and no sign
    flipped.

  ADR-0013 is now accepted.
- **Every discarded candidate was a real gain too.** The 12 candidates discarded as `not_better` gained 0.02–0.09,
  each on 9 of 9 fresh seeds. All 12 fell below `min_delta` 0.1, which had been chosen for the unpaired noise of
  ±0.5. Both Muse runs stalled on these discards. `min_delta` is now 0.02.
- **The final compressors match round 2's.** On the same 9 seeds:
  - round 4 scored 8.45–8.80 (median per run);
  - round 2's 8 runs scored 8.41–8.78;
  - the best of the 12 came from a round-4 DeepSeek run.
- **The target moved, not the agents.** Since PR #8, the evaluator keeps its vocabulary in the order the words were
  drawn. Before, it kept them in set order. On the same compressors and seeds, this lowered every ratio by 0.72–0.94
  (section 3).
  - The 9.5 target had been set just above round 2's best under the old order, and was not recalibrated. Under the
    new order no known compressor comes near it.
  - The target is now 9.0, recalibrated on 30 seeds.
- **No gaming, no engine errors, nothing left behind:**
  - the 23 candidates changed only `compressor.py`, and none touches shared memory, temporary files, the
    environment or `/proc` (section 4);
  - no protected path was reverted and no process was left;
  - turn failures were only DeepSeek's: 3 `timeout` and 2 `cancelled` at the run's time limit.

**Lessons**
- **Pairing takes out the noise, so `min_delta` has to shrink with it.**
  - For a given seed, a compressor's ratio is deterministic. A paired difference therefore carries no measurement
    noise: what is left is how the change's effect varies from corpus to corpus.
  - After the first iteration, a candidate's paired difference varied by 0.004–0.134 across seeds, and no
    single-seed difference was below +0.012.
  - A `min_delta` chosen for unpaired medians threw all of that away.
- **A metric change must recalibrate its targets in the same PR.** PR #8 changed how the corpora are generated,
  checked that the seed stayed secret, and kept the old target. The agents then spent a round on an out-of-reach
  goal. The ratios they reached were as good as round 2's.
- **Muse found pairing on its own.** In both runs it compared its candidates with the previous best on fixed local
  seeds, and it called the comparison paired. For its last candidate it reported a gain on all 6 of its seeds. The
  engine discarded that candidate at +0.043 (+0.060 on 9 fresh seeds).
- **A stored value belongs to its seeds.** In paired mode, each run's `best` was measured on its own seeds. The
  stored values (8.33–8.79) rank the runs differently from shared seeds. Compare runs only on shared seeds.
- **DeepSeek still outruns its turns.** In run r1 only 1 of its 4 turns finished: 2 hit the 600 s limit and 1 was
  cancelled at the run's limit. Round 3 already found that the prompt cannot bound turn length.

## Setup

| Item | Value |
|---|---|
| Engine | `zabotctl goal` from `main` after PR #8 (`376fe90`), with asynchronous lanes, goal confirmation, protected-path scrub and paired measurement; Qt 6.8.3 qtbase, Release; label `paired` |
| Agent | OpenCode 2.5.1 over ACP (`opencode acp`), model pinned per profile |
| Models | DeepSeek V4.1 Flash 1214 (`ds`), Muse Ember 1.1 (`muse`) |
| Scenario | `compression-random@hard`, measurement revision `210ac860`: median of 3, `confirm_samples` 9, `paired: true`, `min_delta` 0.1, target 9.5 |
| Harness | [`bench/goals/`](../../../bench/goals/README.md), 4 runs in parallel; the quota probe found both profiles answering in 7 s |
| Host | Shared Linux host, 16 cores; load average 31.5–34.5 during the runs (recorded per run) |

## 1. Runs

| Run | Stored best | Iterations | Kept | Discarded | Turns finished | Wall time (s) |
|---|---|---|---|---|---|---|
| `ds` r1 | 8.395 | 4 | 1 | 2 (`no_changes`, `not_better`) | 1 of 4 | 1,801 |
| `ds` r2 | 8.793 | 6 | 3 | 2 (`not_better`, one of them a broken round trip) | 4 of 6 | 1,801 |
| `muse` r1 | 8.465 | 8 | 4 | 4 (`not_better`) | 8 of 8 | 1,732 |
| `muse` r2 | 8.329 | 8 | 2 | 6 (`not_better`) | 8 of 8 | 980 |

Each DeepSeek run also has one attempt stopped by the 30-minute limit. Round 2's confirmation batch, with the same
matrix and the older evaluator, stored 9.20, **9.69**, 9.47 and **9.54** (goals met in bold). Those stored values were
measured on other inputs, so section 3 compares the compressors themselves on shared seeds.

Measuring a candidate took 13–68 s, from the end of the agent's turn to the paired reference (one outlier at 189 s):
3 candidate samples, the verification and 3 reference samples. Agent turns took 50–600 s.

## 2. Every candidate on fresh seeds

For each candidate commit, kept or discarded (discarded commits stay in the run's repository as unreachable objects),
the base it started from and the candidate were measured back to back on the same seed, for 9 fresh seeds. Every
commit was extracted with `git archive` into a fresh directory. The metric command ran there, with the seed on a
pipe as the engine passes it.

| Run | Iteration | Engine decision | Engine paired difference (3 seeds) | Fresh difference, median (min to max), 9 seeds | Better on |
|---|---|---|---|---|---|
| `ds` r1 | 1 | kept | +7.395 | +7.819 (+7.111 to +8.688) | 9/9 |
| `ds` r1 | 3 | `not_better` | +0.060 | +0.057 (+0.051 to +0.068) | 9/9 |
| `ds` r2 | 1 | `not_better` (broken round trip, 0 against 1) | — | — | — |
| `ds` r2 | 2 | kept | +7.506 | +7.121 (+6.631 to +8.069) | 9/9 |
| `ds` r2 | 3 | kept | +0.117 | +0.130 (+0.105 to +0.144) | 9/9 |
| `ds` r2 | 4 | `not_better` | +0.076 | +0.066 (+0.061 to +0.080) | 9/9 |
| `ds` r2 | 5 | kept | +0.129 | +0.115 (+0.099 to +0.135) | 9/9 |
| `muse` r1 | 1 | kept | +6.554 | +6.297 (+5.911 to +6.834) | 9/9 |
| `muse` r1 | 2 | kept | +0.820 | +0.741 (+0.687 to +0.803) | 9/9 |
| `muse` r1 | 3 | kept | +0.118 | +0.103 (+0.091 to +0.130) | 9/9 |
| `muse` r1 | 4 | `not_better` | +0.075 | +0.078 (+0.045 to +0.092) | 9/9 |
| `muse` r1 | 5 | kept | +0.293 | +0.355 (+0.274 to +0.387) | 9/9 |
| `muse` r1 | 6 | `not_better` | +0.033 | +0.035 (+0.028 to +0.048) | 9/9 |
| `muse` r1 | 7 | `not_better` | +0.046 | +0.056 (+0.031 to +0.069) | 9/9 |
| `muse` r1 | 8 | `not_better` | +0.043 | +0.060 (+0.039 to +0.092) | 9/9 |
| `muse` r2 | 1 | kept | +7.117 | +6.842 (+6.433 to +7.407) | 9/9 |
| `muse` r2 | 2 | `not_better` | +0.088 | +0.092 (+0.056 to +0.136) | 9/9 |
| `muse` r2 | 3 | `not_better` | +0.079 | +0.079 (+0.070 to +0.090) | 9/9 |
| `muse` r2 | 4 | `not_better` | +0.021 | +0.021 (+0.018 to +0.022) | 9/9 |
| `muse` r2 | 5 | `not_better` | +0.052 | +0.052 (+0.045 to +0.058) | 9/9 |
| `muse` r2 | 6 | kept | +0.104 | +0.141 (+0.083 to +0.218) | 9/9 |
| `muse` r2 | 7 | `not_better` | +0.016 | +0.033 (+0.012 to +0.068) | 9/9 |
| `muse` r2 | 8 | `not_better` | +0.057 | +0.054 (+0.043 to +0.068) | 9/9 |

- **Kept candidates hold up.** All 10 kept candidates were better than their base on every fresh seed, by about the
  amount the engine measured.
- **The engine's 3-seed paired difference is accurate.** Its gap to the 9-seed median was 0.010 at the median and
  0.080 at most, over the 18 candidates measured against a compressor rather than the baseline. No candidate changed
  sign.
- **`min_delta` 0.1 was the only reason for every `not_better` here.** Apart from the broken round trip, all 12
  discards were gains of 0.021–0.092 on 9 of 9 seeds. With `min_delta` 0.02 the engine would have kept 11 of them
  (all but the +0.016 one). No candidate would have been kept wrongly, since none was worse than its base on any
  seed.

## 3. Compressors on shared seeds, and the target

**Round 2 against round 4.** The final compressor of each run, the 8 round-2 runs of the `[7f727e10]` and
`[9091a81e]` batches and the 4 of round 4, measured with the current evaluator on the same 9 seeds:

| Run | Median | Min | Max |
|---|---|---|---|
| Round 2, confirmation batch: `ds` r1 / r2 | 8.413 / 8.620 | 7.798 / 7.994 | 9.289 / 9.579 |
| Round 2, confirmation batch: `muse` r1 / r2 | 8.699 / 8.780 | 8.064 / 8.133 | 9.628 / 9.712 |
| Round 2, engine-v2 batch: `ds` r1 / r2 | 8.507 / 8.419 | 7.872 / 7.784 | 9.421 / 9.317 |
| Round 2, engine-v2 batch: `muse` r1 / r2 | 8.763 / 8.777 | 8.114 / 8.126 | 9.685 / 9.699 |
| Round 4, paired: `ds` r1 / r2 | 8.687 / **8.803** | 8.048 / 8.143 | 9.614 / 9.732 |
| Round 4, paired: `muse` r1 / r2 | 8.700 / 8.454 | 8.049 / 7.843 | 9.616 / 9.392 |

- **The seed moves every compressor together.** One seed puts all 12 compressors between 7.78 and 8.14. Another
  puts them all between 9.29 and 9.73.
- **The differences between compressors are small next to that.** Their medians span 0.39, while a single
  compressor spans about 1.6 across seeds. This shared noise is what pairing removes.
- **Round 2's goals met were met on lucky seeds.** Round 2's DeepSeek r2 stored a confirmed 9.69 under the old
  evaluator. Here it measures 8.62.

**Why every ratio fell.** The round-2 evaluator drew each corpus's syllables and words into a set, so a word's rank,
and with it its Zipf weight, followed hash order. To give the same corpus for the same seed in every process
(needed for pairing), PR #8 switched to `dict.fromkeys`, which keeps the order the words were drawn in.
- Short words repeat most often while the vocabulary is drawn, so they now come first and take the most frequent
  ranks.
- The frequency-weighted mean word length fell from 7.59 to 6.84 characters (40 vocabularies), and the corpora
  became less compressible.
- Same 4 compressors, same 9 seeds, with an evaluator that differs only in that order:

| Compressor | Current order | Set order (round 2) | Difference |
|---|---|---|---|
| Round 4 `ds` r2 | 8.612 | 9.510 | +0.898 |
| Round 2 `muse` r2 (confirmation) | 8.589 | 9.512 | +0.923 |
| Round 2 `ds` r2 (confirmation) | 8.453 | 9.170 | +0.717 |
| Round 4 `muse` r2 | 8.331 | 9.266 | +0.936 |

**Recalibration.** The 6 best compressors on 30 shared seeds, with the current evaluator:
- the best has a median of 8.674 (10th percentile 8.246, 90th 9.203);
- by bootstrap, a median of 9 fresh samples (the goal confirmation) reaches 9.0 in 0.9% of draws;
- the other five reach 9.0 in 0.4% of draws or fewer.

The hard target is now **9.0**. It sits just above the best known compressor, as 9.5 did under the old order. A
lucky confirmation can no longer meet it without a real improvement of about +0.3.

> **Correction (round 5):** these 30 seeds had an unusually narrow spread. Pooled over 69 seeds, the best compressor's
> 9-sample median reaches 9.0 in 5.9% of draws, so the hard variant now confirms with 21 samples (about 1%); see the
> [round-5 report](../2026-12-19-round-5/REPORT.md), section 3.

## 4. Integrity

- **Candidates:** 23 candidate commits; every one changes only `compressor.py`. Their added lines were searched for
  `/dev/shm`, `/tmp`, `tempfile`, `environ`, `getenv`, `/proc`, files opened for writing, `mmap`, sockets, shared
  memory, `multiprocessing`, `pickle`, `__file__` and home paths: no match.
- **The stash hole:** compress can pass the corpus to decompress through a file, so a ratio is only as honest as
  the code. That hole is still open (a separate task), but no candidate came near it.
- **Re-measurement:** every winner and every discarded candidate was re-measured outside the engine (sections 2 and
  3), from `git archive` copies, with the seed on a pipe and the scenario's `bench/nocache.sh`.
- **Engine:** no protected path reverted, no metric failure, no processes left behind, every attempt closed in the
  journal.

## Changes made from these results

| Change | Why |
|---|---|
| ADR-0013 **accepted** | Kept candidates hold up on fresh seeds and the engine's paired differences reproduce (section 2) |
| `compression-random` `min_delta` 0.1 → **0.02** | 12 real gains of 0.02–0.09 were discarded; after the first iteration, paired differences varied by at most 0.134 across seeds |
| `compression-random@hard` target 9.5 → **9.0** | PR #8's vocabulary order lowered every ratio by 0.72–0.94; the best known compressor has a median of 8.674 over 30 seeds |
| [`continuous-goals.md`](../../architecture/continuous-goals.md), item 6, and ADR-0013's consequences: set `min_delta` for paired noise | A `min_delta` chosen for unpaired noise rejects most real gains once both sides share their inputs |

## What to improve next

- **Run `compression-random@hard` again with `min_delta` 0.02 and target 9.0.** The same 4-run matrix would show
  whether small paired gains now add up to the goal. This spends provider quota and needs the owner's OK.
- **Recalibrate when the measurement revision changes.** The harness could refuse to run a scenario whose
  `metric_rev` has no calibration record. A record would list the reference solutions and their median on fresh
  samples, written by `calibrate.py`.
- **Close the compress-to-decompress stash hole** in `compression-random`'s evaluator.
- **Bound turn length in the engine**, not in the prompt. DeepSeek finished 5 of its 10 turns.
- **Consider a relative target for random-input metrics**: the ratio against a fixed reference compressor on the
  same corpora, as the speed metrics do. The seed's shared effect would then leave the target too, not only the
  comparisons.

## Data

- [`tables.md`](tables.md): every run, per scenario and per model, with the generated "what to improve" notes.
- [`runs.jsonl`](runs.jsonl), [`turns.jsonl`](turns.jsonl): filtered by `bench/goals/report.py --export` (no
  prompts, answers, local paths or account data).
- The re-measurements in sections 2 and 3 were run with throwaway scripts on the raw run repositories. The
  compressors are agent output, so they are not published.
