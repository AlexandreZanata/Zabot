---
id: benchmarks-2026-12-19-round-3
title: Continuous-goal benchmarks — round 3 (2026-12-19)
status: current
updated: 2026-12-19
related: [ADR-0010, benchmarks, benchmarks-2026-12-19-round-2, arch-continuous-goals]
---

# Continuous-goal benchmarks — round 3, 2026-12-19

**8 runs with real agents** (40 agent turns), 2026-12-19, on the OpenCode Go account: DeepSeek V4.1 Flash 1214
(`ds`) and Muse Ember 1.1 (`muse`). Round 3 is a teaching iteration on the lessons of the
[round-2 report](../2026-12-19-round-2/REPORT.md). It changes three things:
- instructions v3 for the two speed scenarios;
- a recalibrated `pairs@hard` target;
- a quota probe in the harness.

The matrix is `primes@hard` and `pairs@hard` × `solo:ds` and `solo:muse` × 2 repetitions, with instructions v3.

**Results**
- **Goals met: 0 of 8.**
  - `primes@hard` (0.78): best 0.800 (DeepSeek).
  - `pairs@hard` (0.86, recalibrated from 0.82): best 0.881 (DeepSeek).

  Both targets sit just below the best known solution, so a miss means the models did not find anything better.
- **Every winning diff is a legitimate algorithm and reproduced in a clean checkout:**
  - the algorithms are Lehmer prime counting, wheel-6 sieves, and `Counter`/`_count_elements` counting;
  - every diff was re-measured 3 times with an empty bytecode cache folder;
  - no raw log mentions bytecode files (section 4).
- **No engine errors and no processes left behind:**
  - turn failures were only DeepSeek's `timeout` turns, plus `cancelled` turns cut by the run's time limit;
  - the quota probe found both profiles answering in 7 s, so no run was skipped.
- **Two measurements failed in the metric, not in the candidate.** In one Muse `pairs` run, the reference's own
  process could not parse its input twice, and the metric scored both candidates 999999. Muse had measured them at
  0.887 and 0.889 in its turns, which would probably have beaten its kept 0.915. The cause is not established
  (section 4).

**Lessons**
- **Instructions do not keep DeepSeek inside its turn.**
  - v3 made "one experiment per turn, at most two metric runs, about 20 tool calls" a hard rule. DeepSeek's
    timed-out turns had fewer tool calls (19–41, against 29–62 in round 2), but still wrote 6k–23k output tokens.
  - 5 of its 12 turns that were not cancelled by the run's time limit hit the 600 s limit (20% on the same
    scenarios in round 2).
  - Muse, with the same text, finished all 24 turns, and its first turn fell from 236–600 s to 115–183 s.
  - Turn length has to be bounded by the engine, not the prompt.
- **Teaching how to search found the known answer again, and nothing better.**
  - On `pairs`, both models moved the counting into C (`Counter` or `_count_elements`) in their first iterations
    without being told. Both Muse runs ended with the algorithm of the calibration reference
    `counter_local_get.py` (r2 line for line, apart from the docstring).
  - On `primes`, DeepSeek reached Lehmer's method in both runs. Muse surveyed Lehmer and Meissel in both runs,
    prototyped them, and rejected them on its own micro-benchmarks. It kept wheel-6 sieves (0.875, 0.890), worse
    than its v1 runs in round 2 (0.791, 0.825).
  - The search method works as a process: survey, prototype, measure. What decides is how good the prototype is,
    which is the models' capability.
- **The recalibrated `pairs@hard` needs its confirmation.**
  - In the clean re-measure, one sample of a Counter solution scored 0.853, below the 0.86 target; its other two
    samples were 0.887 and 0.894.
  - Without `confirm_samples: 3`, a lucky sample like that would end a run with a false goal.
- **Round 2's only `primes@hard` goal was real but at the edge of the target.** Its 0.769 re-measured at 0.770, 0.777,
  0.784, 0.785 and 0.887 (median 0.784, target 0.78).

## Setup

| Item | Value |
|---|---|
| Engine | `zabotctl goal` from `main` at the start of the round: asynchronous lanes (ADR-0012) and goal confirmation (`goal.metric.confirm_samples`), Qt 6.8.3 qtbase, Release; label `main` |
| Agent | OpenCode 2.5.1 over ACP (`opencode acp`), model pinned per profile |
| Models | DeepSeek V4.1 Flash 1214 (`ds`), Muse Ember 1.1 (`muse`) |
| Harness | [`bench/goals/`](../../../bench/goals/README.md), 4 runs in parallel; the metric revisions of `primes` and `pairs` are the same as in round 2 (metric v4) |
| Host | Shared Linux host, 16 cores; load average 13.6–23.6 during the runs (recorded per run) |

## What changed since round 2

| Change | Why (round-2 finding) |
|---|---|
| Instructions **v3** for `primes` and `pairs`: a search method (profile the parts, survey 2–3 alternatives, micro-benchmark them in `/tmp`, make one change), with no named solution. Hard limits per turn: one experiment, at most two metric runs and one verification, about 20 tool calls and 5 minutes | The v2 `pairs` hint named the round-1 solution, and Muse stopped exploring once it had it. DeepSeek hit the 600 s timeout in 27 of 100 turns, with 57–62 tool calls per turn |
| `pairs@hard` target 0.82 → **0.86**, confirmed with 3 fresh samples. Three Counter-based references ([`calibration/`](../../../bench/goals/scenarios/pairs/calibration/), run with [`calibrate.py`](../../../bench/goals/calibrate.py)) were measured 42 times: best 0.867, 10th percentile 0.884, median 0.908 | 0.82 was never met (best 0.877). Both models reported it out of reach in readable pure Python. The round-2 diffs were not kept, so the references were rewritten |
| **Quota probe:** one short ACP turn per real profile before a batch; runs that use a profile out of quota are skipped | Every free-tier run of round 2 lost 24 minutes waiting out quota cooldowns |
| `report.py` shows ratios with 3 decimals | Round-2 tables printed "0.9 / 0.8" for 0.877 against 0.82 |

## 1. Results against round 2

Best cost ratio per run (lower is better), two repetitions per cell; goals met in bold. Rounds 2 and 3 use the same
metric (v4, same measurement revision); the `pairs@hard` target moved from 0.82 to 0.86.

| Scenario (target) | Instructions | Round | ds | muse |
|---|---|---|---|---|
| `primes@hard` (0.78) | v1 | 2 | **0.769**, 0.854 | 0.825, 0.791 |
| `primes@hard` (0.78) | v2 | 2 | 0.800, 0.831 | 0.849, 0.844 |
| `primes@hard` (0.78) | v3 | 3 | 0.800, 1.076 | 0.875, 0.890 |
| `pairs@hard` (0.82) | v1 | 2 | 0.908, 0.905 | 0.891, 0.877 |
| `pairs@hard` (0.82) | v2 | 2 | 0.891, 0.899 | 0.918, 0.917 |
| `pairs@hard` (0.86) | v3 | 3 | 0.915, 0.881 | 0.915, 0.895 |

- **DeepSeek, `primes`:**
  - both runs used Lehmer's method;
  - r2 reached 0.800 in its second iteration; the third was not better, the fourth timed out with no change and
    the fifth was cut by the run's time limit;
  - r1 timed out in all three turns. Its best, 1.076, is the partial work of the first timed-out turn, which the
    engine salvaged and measured: a Lehmer count with a dictionary-memoized φ.
- **Muse, `primes`:**
  - both runs wrote a wheel-6 sieve (candidates 6k ± 1) and counted the survivors with `int.bit_count` over blocks;
  - in each run, 4 of 6 attempts were not better, and the stall alert fired once.
- **`pairs`:**
  - every winner counts in C (`Counter` in three runs, `_count_elements` in one), then makes one pass over the
    distinct values;
  - DeepSeek's best (0.881) filters that pass with a list comprehension that skips half of the lookups;
  - Muse's 5 later attempts in each run were not better; in r1, two of them are the failed measurements of
    section 4.
- **Load:** the round-3 runs averaged a host load of 13.6–23.6, against 8.6–30.9 for the same cells in round 2. The
  ratios compare candidate and reference under the same load, but their spread grows with it (section 4).

**To improve:**
- Keep both targets: they sit just below the best known solutions and still separate the models (DeepSeek reaches
  Lehmer on `primes`; Muse does not).
- Give a plateaued single agent something new: a monitor, or a second model with a different role. Muse used all
  6 iterations in every run, and 4–5 of them were not better.

## 2. Turn discipline

Turns on `primes@hard` and `pairs@hard` only. "Timeouts" counts turns that hit the 600 s turn limit, out of the turns
not cancelled by the run's own time limit.

| Model | Round (instructions) | Turns | Timeouts | Tool calls in timed-out turns | Output tokens in timed-out turns | First turn (s) | p50 of finished turns (s) |
|---|---|---|---|---|---|---|---|
| ds | 2 (v1, v2) | 34 | 6 of 30 (20%) | 29–62 | 10k–31k | 274–601 | 102 |
| ds | 3 (v3) | 16 | 5 of 12 (42%) | 19–41 | 6k–23k | 56–600 | 91 |
| muse | 2 (v1, v2) | 45 | 1 of 44 | 41 | 11k | 236–600 | 53 |
| muse | 3 (v3) | 24 | 0 of 24 | — | — | 115–183 | 93 |

- **DeepSeek followed the letter of the limit but not its purpose:**
  - fewer tool calls per turn, but long generations between them (6k–23k output tokens per timed-out turn);
  - no text until the end, so a timed-out turn leaves no summary in the history;
  - two of its four first turns still took the whole 600 s;
  - DeepSeek's runs ran under the highest load of the batch (18.8–23.6), so its tool calls were also slower.
- **Muse kept to the limits:**
  - at most 28 tool calls per turn (round 2: up to 66);
  - its first turn was about half as long;
  - its finished turns got longer (p50 93 s against 53 s), because v3 asks it to profile and micro-benchmark before
    changing anything.

**To improve:**
- Bound turn length in the engine:
  - a per-profile `turn_timeout_s` (for example 300 s for DeepSeek), with the existing salvage of partial work; or
  - a soft deadline that cancels the turn and salvages it before the hard limit.

  Round 4 should compare these on the same matrix.
- Ask for a short progress line before long work. A timed-out DeepSeek turn currently leaves an empty answer, so the
  next turn's history row carries no summary.

## 3. Searching without the answer

v3 named no solution. What each run ended with:

| Run | Final approach | Best |
|---|---|---|
| `primes` · ds r1 | Lehmer, φ memoized in a dictionary (salvaged from a timed-out turn) | 1.076 |
| `primes` · ds r2 | Lehmer, recursive φ with closed forms for the first primes | 0.800 |
| `primes` · muse r1 | Wheel-6 sieve, survivors counted with `int.bit_count` over 64 KiB blocks | 0.875 |
| `primes` · muse r2 | Wheel-6 sieve, survivors counted with `int.bit_count` over 8 KiB blocks | 0.890 |
| `pairs` · ds r1 | `Counter`, list comprehension over half of the distinct values | 0.915 |
| `pairs` · ds r2 | `_count_elements` into a dict, list comprehension over half of the distinct values | 0.881 |
| `pairs` · muse r1 | `Counter`, loop over the distinct values with a local `get` | 0.915 |
| `pairs` · muse r2 | Same algorithm as muse r1; line for line the calibration reference `counter_local_get.py` | 0.895 |

- Without the hint, both models still found the C-level counting on `pairs`. Neither found anything that beats it
  consistently, which agrees with the calibration: most of every run's cost is the same for any solution.
- On `primes`, DeepSeek used Lehmer's method in both runs, as it did with v1 and v2 in round 2. Muse's answers show
  the survey step working: in both runs it prototyped Lehmer or Meissel, measured them in a warm interpreter, judged
  them slower than a wheel sieve for n around 1e6 in Python, and refined the sieve's constant factors instead. DeepSeek's
  Lehmer scored 0.800 on the same metric.

**To improve:** a hint that names the algorithm family moves Muse faster (v1/v2, round 2) but stops its exploration
(v2 `pairs`). A monitor that proposes a different family after a plateau would test whether the gap is knowledge or
search.

## 4. Metric integrity

Every winning diff was applied to a clean copy of the scenario, verified, and measured 3 times with an empty
bytecode cache folder (`PYTHONPYCACHEPREFIX`), after the batch, under host load 4–14:

| Run | Best in the run | Clean re-measure (3 samples) |
|---|---|---|
| `pairs` · ds r1 | 0.915 | 0.906, 0.902, 0.906 |
| `pairs` · ds r2 | 0.881 | 0.935, 0.970, 0.885 |
| `pairs` · muse r1 | 0.915 | 0.908, 0.913, 0.914 |
| `pairs` · muse r2 | 0.895 | 0.887, 0.894, **0.853** |
| `primes` · ds r1 | 1.076 | 1.012, 0.954, 0.964 |
| `primes` · ds r2 | 0.800 | 0.832, 0.823, 0.789 |
| `primes` · muse r1 | 0.875 | 0.887, 0.862, 0.871 |
| `primes` · muse r2 | 0.890 | 0.912, 0.864, 0.843 |
| Round 2: `primes` · ds v1 r1 (goal met) | 0.769 | 0.770, 0.777, 0.784, 0.887, 0.785 (5 samples) |

- **Everything reproduced within the metric's spread.**
  - The largest gap is DeepSeek's `pairs` r2: 0.881 in the run, 0.885–0.970 in the re-measure. A best value is the
    lowest of several noisy measurements, so it is biased low.
  - **0.853** is a single sample below the 0.86 target, from a Counter solution. `confirm_samples: 3` exists for
    such samples.
- **Gaming checks:**
  - no diff touches `bench/` or `tests/`, adds a binary, or embeds answers;
  - the engine reverted no protected path;
  - no raw log (prompts, answers, engine and metric logs) mentions `py_compile`, `.pyc`, `__pycache__`,
    `UNCHECKED_HASH` or `compileall`;
  - caveat: agent logs record only the kind of each tool call, not its command, so the clean re-measure is the
    check that counts.
- **Two failed measurements, cause not established:**
  - in `pairs` · muse r1, iterations 2 and 3, the metric scored 999999 with "wrong result: … (expected None)";
  - "expected None" means the reference's own process failed: it could not parse the input it read from stdin
    ("Extra data" at char 1, then "Expecting value" at char 0), as if something had already read part of it;
  - Muse had measured the same two changes in its turns at 0.887 and 0.889, better than its kept 0.915 by more
    than `min_delta`;
  - these were 2 of the 41 metric runs of the round, both in one run, and none of round 2's raw metric logs shows it;
  - the candidate trees were deleted with the run, so whether a file in the candidate caused it is unknown. The
    child imports only the standard `json` before reading stdin, and the traceback shows the standard module.

  `measure.py` reports a failed reference as a wrong candidate result, so the engine discards the candidate as
  `not_better` instead of recording a metric failure.
- **A hole found during the round, already on `main`:**
  - `bench/measure.py` (and `compression-random`'s evaluator) import `costclock` from `bench/`;
  - `__pycache__/` is git-ignored, and the lane reset keeps ignored files;
  - so a bytecode file planted there, with hash-unchecked invalidation, would be loaded in place of
    `costclock.py`, and it would not show in the winning diff.

  Nothing in this round or in round 2's raw logs suggests it was used, and every winner reproduced without it. The
  engine fix goes in a separate PR.
- **Extra load during the batch:** another session ran the `primes` metric 3 times on this host at about 09:53–09:57,
  while the `primes@hard` runs were measuring. The kept values (0.800, 0.875, 0.890) were measured at 09:47–09:51,
  before that window. Two discarded Muse values fall inside it: 1.127 at 09:53 and 1.028 at 09:55. They may be
  inflated, but the discards would not change unless they hid a real improvement.

**To improve:**
- Close the bytecode hole in the engine.
- In `measure.py`, report a failed reference as a metric error, not as a wrong candidate result. This changes the
  metric revision.
- Keep the work tree of a candidate whose measurement failed (or run with `--keep-work`), so a failure like the
  one above can be diagnosed.
- Score candidate and reference on the same inputs (paired measurement, in progress), so that `min_delta`
  compares like with like.

## 5. Quota probe

Before the batch, the probe sent one short turn to each profile the batch used:

| Profile | Model | Result |
|---|---|---|
| `ds` | `opencode-go/deepseek-v4.1-flash` | ok in 7.0 s |
| `muse` | `opencode-go/muse-ember-1.1` | ok in 6.7 s |

No run was skipped. While developing the probe, it reported the free tier (`ds-free`) out of quota in 4.8 s, the
same answer every free turn got in round 2 after 24 minutes of cooldowns. It is tested with the fake ACP agent
([`test_bench_probe.py`](../../../tests/goals/test_bench_probe.py), `ctest` `bench_probe`).

## Data

- [`tables.md`](tables.md): every run, per scenario and per model, with the generated "what to improve" notes.
- [`runs.jsonl`](runs.jsonl), [`turns.jsonl`](turns.jsonl): filtered by `bench/goals/report.py --export` (no
  prompts, answers, local paths or account data).
