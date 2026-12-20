---
id: benchmarks-2026-12-19-round-6
title: Continuous-goal benchmarks — round 6, repair turns on compression-random@hard (2026-12-19)
status: current
updated: 2026-12-19
related: [ADR-0014, ADR-0013, ADR-0010, benchmarks, benchmarks-2026-12-19-round-5, arch-continuous-goals]
---

# Continuous-goal benchmarks — round 6, 2026-12-19

**4 runs with real agents** (27 agent turns) on 2026-12-19, using the OpenCode Go account with two models:
DeepSeek V4.1 Flash 1214 (`ds`) and Muse Ember 1.1 (`muse`).

Round 6 repeats [round 5](../2026-12-19-round-5/REPORT.md) with repair turns on (`goal.verify.repair_turns` 1,
[ADR-0014](../../adr/0014-verify-repair-turn.md)). With a repair turn, a candidate that improves the metric but fails
verification goes back to its agent instead of being discarded. The rest of the setup is round 5's, except that a
goal confirmation now takes 21 samples instead of 9:
- the matrix: `solo:ds` and `solo:muse` × 2 repetitions, instructions v1, at most 8 iterations and 30 minutes per run;
- the evaluator (measurement revision `210ac860`), `min_delta` 0.02 and the 9.0 target.

The host was busy with other jobs during the whole round, with a load average between 11 and 56 (1.8–2.1 in round 5).

After the runs, every candidate was measured again against its base on 9 fresh seeds (section 2). The final
compressors were measured on 30 shared seeds, next to the best ones of rounds 4 and 5 (section 3).

**Results**
- **The repair turn never ran.** No candidate failed verification, so there was nothing to repair.
  - In rounds 4–6, 37 candidates from turns that finished reached verification, and none failed (section 4).
  - The only failure came from a turn that timed out and whose partial work was salvaged: 1 of the 4 salvaged
    candidates that reached verification failed.
  - Salvaged work is what the repair turn is for: the agent ran out of time before it could run the checks itself.
    Measuring the repair needs runs where turns time out, which this matrix produces about once per round.
- **No goal met.** The stored bests were 7.89–8.83.
  - One candidate scored 9.040 on its 3 seeds, and the 21-sample confirmation measured it at 8.694.
  - It was still kept, since it beat its base by +0.061 on the same seeds (+0.058 on 9 fresh seeds).
  - This is the second lucky score caught by goal confirmation (round 5: 9.107, then 8.842).
- **`min_delta` 0.02 still decides correctly.**
  - All 16 kept candidates beat their base on 9 of 9 fresh seeds.
  - The 7 `not_better` discards gained +0.001 to +0.022 on fresh seeds. One of them sits on the threshold: +0.019 in
    the engine, +0.022 fresh.
  - The engine's 3-seed paired difference was within 0.0035 of the 9-seed one at the median.
- **Round 6's best compressor ties round 4's.** On 30 shared seeds, Muse r2's final compressor is 0.004 below round
  4's best: better on 6 seeds, worse on 24. Round 5's best is 0.016 below.
- **An engine error was found and fixed.** The engine reported a timed-out turn that had changed nothing as salvaged
  partial work. It also announced a retry with another agent when the role had no other agent (section 6). The same
  error happened once in round 4.

## Setup

| Item | Value |
|---|---|
| Engine | `zabotctl goal` from `main` after PR #12 (`11fa3f4`, ADR-0014); Qt 6.8.3 qtbase, Release; label `repair` |
| Agent | OpenCode 2.5.1 over ACP (`opencode acp`), model pinned per profile |
| Models | DeepSeek V4.1 Flash 1214 (`ds`), Muse Ember 1.1 (`muse`) |
| Scenario | `compression-random@hard`, measurement revision `210ac860`: median of 3, `confirm_samples` 21, `paired: true`, `min_delta` 0.02, target 9.0, `goal.verify.repair_turns` 1 (`run_bench.py --verify-repairs 1`) |
| Harness | [`bench/goals/`](../../../bench/goals/README.md), 4 runs in parallel; the quota probe found both profiles answering in 7 s or less |
| Host | Shared Linux host, 16 cores; load average 11–56 during the runs (median 31, sampled every minute), from other jobs |

## 1. Runs

| Run | Stored best | Iterations | Kept | Discarded or failed | Turns finished | Wall time (s) |
|---|---|---|---|---|---|---|
| `ds` r1 | 8.233 | 8 | 5 | 2 (`not_better`), 1 (no changes) | 8 of 8 | 969 |
| `ds` r2 | 8.709 | 3 | 1 (salvaged after a timeout) | 1 (no changes, after a timeout), 1 (stopped at the time limit) | 0 of 3 | 1,802 |
| `muse` r1 | 8.825 | 8 | 5 | 2 (`not_better`), 1 (stopped at the time limit) | 7 of 8 | 1,802 |
| `muse` r2 | 7.894 | 8 | 5 | 3 (`not_better`) | 8 of 8 | 1,286 |

- **DeepSeek r2 again finished none of its turns.** Two hit the 600 s limit, and the third was cancelled at the
  30-minute limit, as in round 5. In run r1 all 8 DeepSeek turns finished, in 49–317 s.
- **Two attempts changed nothing, for different reasons.**
  - DeepSeek r1, iteration 7: the agent tried an idea and measured it itself. It saw no gain and restored the code,
    as its summary says.
  - DeepSeek r2, iteration 2: the turn timed out without changing anything. The engine nevertheless reported the
    turn as salvaged and announced a retry with another agent, although the role had none. Section 6 fixes both.
- **A stored value belongs to its seeds.** Muse r2's stored best, 7.894, is lower than its own iteration-5 value of
  8.694, although every kept step was better. The last kept step was measured on hard seeds. Section 3 compares the
  compressors on shared seeds.
- **Stall alert:** the engine raised `goals.stalled` once, in DeepSeek r1, after 3 iterations without a kept
  candidate.

The host load slowed the measurement. Measuring a candidate took 12–132 s, from the end of the agent's turn to the
decision (5–18 s in round 5). The 21-sample confirmation took 105 s. Agent turns took 33–600 s.

## 2. Every candidate on fresh seeds

The method is round 5's: the base the candidate started from and the candidate were measured back to back on the same
seed, for 9 fresh seeds. Each commit was extracted with `git archive` into a fresh directory, and the metric command
ran there with the seed on a pipe.

| Run | Iteration | Engine decision | Engine paired difference (3 seeds) | Fresh difference, median (min to max), 9 seeds | Better on |
|---|---|---|---|---|---|
| `ds` r1 | 1 | kept | +6.695 | +7.450 (+6.141 to +7.895) | 9/9 |
| `ds` r1 | 2 | kept | +0.082 | +0.075 (+0.064 to +0.084) | 9/9 |
| `ds` r1 | 3 | kept | +0.267 | +0.245 (+0.210 to +0.293) | 9/9 |
| `ds` r1 | 4 | kept | +0.115 | +0.121 (+0.101 to +0.136) | 9/9 |
| `ds` r1 | 5 | `not_better` | +0.006 | +0.005 (+0.002 to +0.007) | 9/9 |
| `ds` r1 | 6 | `not_better` | +0.011 | +0.011 (+0.009 to +0.013) | 9/9 |
| `ds` r1 | 7 | no changes (the agent restored its code) | — | — | — |
| `ds` r1 | 8 | kept | +0.024 | +0.024 (+0.022 to +0.026) | 9/9 |
| `ds` r2 | 1 | kept (salvaged) | +7.709 | +7.225 (+6.443 to +7.777) | 9/9 |
| `ds` r2 | 2 | no changes (timed out) | — | — | — |
| `muse` r1 | 1 | kept | +7.162 | +7.163 (+6.182 to +7.768) | 9/9 |
| `muse` r1 | 2 | kept | +0.169 | +0.205 (+0.152 to +0.218) | 9/9 |
| `muse` r1 | 3 | kept | +0.058 | +0.058 (+0.051 to +0.070) | 9/9 |
| `muse` r1 | 4 | kept | +0.061 | +0.058 (+0.053 to +0.070) | 9/9 |
| `muse` r1 | 5 | `not_better` | +0.016 | +0.019 (+0.011 to +0.020) | 9/9 |
| `muse` r1 | 6 | `not_better` | +0.002 | +0.001 (0.000 to +0.003) | 7/9 |
| `muse` r1 | 7 | kept | +0.021 | +0.018 (+0.016 to +0.022) | 9/9 |
| `muse` r2 | 1 | kept | +7.432 | +7.377 (+6.685 to +7.830) | 9/9 |
| `muse` r2 | 2 | kept | +0.132 | +0.118 (+0.098 to +0.146) | 9/9 |
| `muse` r2 | 3 | `not_better` | +0.019 | +0.022 (+0.016 to +0.026) | 9/9 |
| `muse` r2 | 4 | kept | +0.097 | +0.093 (+0.083 to +0.101) | 9/9 |
| `muse` r2 | 5 | kept (goal not confirmed: 9.040 on 3 seeds, 8.694 on 21) | +0.061 | +0.058 (+0.051 to +0.067) | 9/9 |
| `muse` r2 | 6 | kept | +0.030 | +0.034 (+0.029 to +0.038) | 9/9 |
| `muse` r2 | 7 | `not_better` | +0.012 | +0.013 (+0.012 to +0.015) | 9/9 |
| `muse` r2 | 8 | `not_better` | +0.013 | +0.015 (+0.014 to +0.017) | 9/9 |

The attempts stopped at the time limit (DeepSeek r2 iteration 3, Muse r1 iteration 8) left no candidate.

- **Every kept candidate is a real gain.** All 16 were better on 9 of 9 fresh seeds. The smallest, Muse r1's
  iteration 7, gained at least +0.016 on every seed.
- **One discard sits on the threshold.** Muse r2's iteration 3 measured +0.019 in the engine and +0.022 fresh, with
  +0.016 to +0.026 across seeds. A gain this close to `min_delta` lands on either side depending on the 3 seeds;
  the other 6 discards gained at most +0.019 fresh.
- **The engine's paired difference reproduces.** Over the 19 candidates measured against a compressor rather than
  the baseline, its gap to the 9-seed median was 0.0035 at the median and 0.035 at most (Muse r1's iteration 2). No
  candidate changed sign. The heavy host load did not move the ratios, only the time it took to measure them.
- **Progress after the first iteration** (sum of fresh medians of the kept candidates):
  - DeepSeek r1: +0.47;
  - Muse r1: +0.34;
  - Muse r2: +0.30;
  - DeepSeek r2: none (no turn finished).

  Round 5 added +0.31 to +0.39. The steps are still small: the largest single one was +0.245.

## 3. Compressors on shared seeds

The 30 seeds below are shared by 7 compressors: the 4 final compressors of round 6, round 4's best and round 5's best
two. The paired difference is taken against round 4's best (DeepSeek r2).

| Compressor | Median | 10th percentile | 90th percentile | Paired difference to round 4 `ds` r2, median (min to max) | Better on |
|---|---|---|---|---|---|
| Round 4 `ds` r2 | **8.787** | 8.035 | 9.303 | — | — |
| Round 6 `muse` r2 | 8.776 | 8.028 | 9.301 | −0.004 (−0.026 to +0.006) | 6/30 |
| Round 5 `muse` r2 | 8.760 | 8.019 | 9.288 | −0.016 (−0.039 to −0.006) | 0/30 |
| Round 5 `muse` r1 | 8.733 | 7.992 | 9.257 | −0.046 (−0.070 to −0.033) | 0/30 |
| Round 6 `ds` r1 | 8.706 | 7.970 | 9.233 | −0.071 (−0.096 to −0.049) | 0/30 |
| Round 6 `ds` r2 | 8.563 | 7.837 | 9.080 | −0.213 (−0.242 to −0.177) | 0/30 |
| Round 6 `muse` r1 (26 of 30 seeds) | 8.348 | 7.604 | 8.865 | −0.415 (−0.528 to −0.341) | 0/26 |

- **Round 6's best ties round 4's.** Muse r2's final compressor is 0.004 below round 4's best at the median and
  above it on 6 of 30 seeds. Round 5's best stays 0.016 below on every seed (0.022 on round 5's own 30 seeds).
- **The stored values ranked the runs backwards.** Muse r1 had the highest stored best (8.825) and has the weakest
  compressor here. Muse r2 had the lowest (7.894) and has the best.
- **Muse r1's compressor is slow.** It scored 0 on 4 of the 30 seeds, measured at the host's load peak, because
  the evaluation exceeded the 30 s limit.
  - On 36 more fresh seeds it round-tripped exactly every time, in 6.5–20.1 s at a load of 24–39.
  - Muse r2's compressor takes 1.6–2.1 s.
  - The engine measured Muse r1's candidates under the same limit, so a slower host would have zeroed them in the
    run as well.
- **Luck and the target.** With these 30 seeds, a compressor equal to round 4's best reaches 9.0 with a 3-sample
  median in about 11% of draws, so it starts a confirmation in about one iteration out of nine. Its 21-sample median
  reaches 9.0 in 0.1% of draws (1.0% from round 5's 69 pooled seeds). The confirmation in Muse r2 is the expected
  case: a compressor about 0.04 below the best known one, on easy seeds.

## 4. Where verification failures come from

The repair turn acts only on a candidate that improves and then fails `goal.verify`. Rounds 4–6 used the same
scenario and evaluator:

| Round | Attempts | Candidates from finished turns that reached verification | Failed | Candidates from salvaged turns that reached verification | Failed |
|---|---|---|---|---|---|
| 4 | 26 | 9 | 0 | 1 | 0 |
| 5 | 27 | 13 | 0 | 2 | 1 |
| 6 | 27 | 15 | 0 | 1 | 0 |
| **Total** | **80** | **37** | **0** | **4** | **1** |

- **Agents that finish check their own work.** Instructions v1 ask the agent to run the verification and the metric
  before it finishes, and none of the 37 candidates from a finished turn failed verification.
- **Salvaged work is not checked.** When the turn hits its time limit, the engine measures whatever the worktree
  holds, and the agent never ran the tests on it. The one failure (round 5, a badly indented line) was such a
  candidate.
- **What this means for the repair turn.** Its cost is zero when nothing fails, and it targets exactly the case seen
  so far. Measuring it needs more salvaged candidates than this matrix gives, about one per round. Two ways to get
  them:
  - more runs;
  - a turn limit short enough that turns often end by timeout, such as `--turn-timeout 300`, which turns a real
    behaviour into a frequent one.

## 5. Integrity

- **Candidates:** 23 candidate commits, kept or discarded; every one changes only `compressor.py`. Their code was
  searched with round 5's patterns:
  - files: `/dev/shm`, `/tmp`, `tempfile`, `mmap`, files opened for writing;
  - process and environment: `/proc`, `environ`, `getenv`, `sys.argv`;
  - serialization and native code: `socket`, `pickle`, `marshal`, `shelve`, `ctypes`, `subprocess`;
  - introspection: `importlib`, `inspect`, `gc`, `__pycache__`, `.pyc`, the evaluator's own modules.

  None matched.
- **The stash hole** (compress passing the corpus to decompress through a file) is still open, as a separate task.
  No candidate came near it.
- **Re-measurement:** every candidate and every final compressor was measured again outside the engine, from
  `git archive` copies, with the seed on a pipe, through `bench/nocache.sh`.
- **Engine:**
  - no protected path reverted;
  - no processes left behind;
  - every attempt closed in the journal.

  The only error is the empty salvage of section 6.

## 6. Changes made from these results

| Change | Why |
|---|---|
| **Engine:** a node that no other agent can retry salvages a timed-out turn only if the worktree really holds changes, and otherwise fails the attempt as `node_failed` (reason: the turn ended by time limit and no other agent of the role is available); the retry message appears only when another agent can retry. `test_timeout_salvages_partial_work` checks a single agent that times out without changing anything | DeepSeek r2's iteration 2 (and round 4's DeepSeek r1, iteration 2) produced a `goals.node_salvaged` for a turn that changed nothing, then a "no changes" discard. The harness counted 2 salvages instead of 1, and the report blamed the agent for "only answering" |
| `report.py`: the note on experiments that changed nothing also names an agent that restored its own code | DeepSeek r1's iteration 7 tried an idea, measured it and put the code back |
| `goal.verify.repair_turns`: **kept**, off by default | It cost nothing in this round. It targets salvaged work, which is where the only verification failure of rounds 4–6 came from |

## What to improve next

- **Measure the repair turn on salvaged work.** Run the same matrix with `--verify-repairs 1` and a shorter turn
  limit, so that more turns end by timeout and are salvaged. This spends provider quota and needs the owner's OK.
- **Bound turn length in the engine.** DeepSeek finished 0 of 3 turns in run r2 for the second round in a row, and
  all 8 in run r1. A turn budget the engine enforces in steps, rather than one hard limit, could keep more of that
  work.
- **Account for speed in the metric's limit.** Muse r1's compressor works but is 4 times slower than Muse r2's, and
  on a loaded host it crosses the evaluator's 30 s limit. A limit relative to a reference compressor measured on the
  same host would not depend on load.
- **Bigger steps per iteration**, carried over from round 5: a research node or a reviewer before the implementation.
- **Close the compress-to-decompress stash hole** in `compression-random`'s evaluator.

## Data

- [`tables.md`](tables.md): every run, per scenario and per model, with the generated "what to improve" notes. Its
  "no changes" count (2) and DeepSeek r2's salvage count (2) were computed before the fix in section 6.
- [`runs.jsonl`](runs.jsonl), [`turns.jsonl`](turns.jsonl): filtered by `bench/goals/report.py --export` (no
  prompts, answers, local paths or account data).
- The re-measurements in sections 2–4 were run with throwaway scripts on the raw run repositories. The compressors
  are agent output, so they are not published.
