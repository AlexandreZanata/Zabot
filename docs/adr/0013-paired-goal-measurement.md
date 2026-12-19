---
id: ADR-0013
title: Paired measurement in the continuous-goal engine (common random numbers)
status: accepted
date: 2026-12-19
related: [ADR-0010, ADR-0012, arch-continuous-goals]
supersedes: null
---

# ADR-0013 — Paired measurement in the continuous-goal engine

> Adds an opt-in comparison rule to ADR-0010, item 3, and to the proposals of ADR-0012, item 3. Without
> `goal.metric.paired` nothing changes, except that every metric run now receives a seed on its standard input.

## Context
- **How a candidate is compared today.** `GoalEngine::measureSamples` runs `goal.metric.command` `samples` times and
  aggregates the values (median by default). The result is compared with `m_state.bestMetric`, a value measured once,
  when that best was kept (`GoalEngine::beats`, `improves`, `qualifies` in `src/core/goals/GoalEngine.cpp`).
- **Randomized metrics compare different inputs.** On `bench/goals/scenarios/compression-random` every metric sample
  generates two corpora from a new random seed, including a random vocabulary size, so the compressibility of the
  input changes from sample to sample. In the round-2 benchmarks
  ([REPORT, section 3](../benchmarks/2026-12-19-round-2/REPORT.md#3-generalization-compression-random)):
  - single samples of one compressor ranged 8.5–10.4;
  - the median of 3 still moved about ±0.5, five times `goal.metric.min_delta` (0.1);
  - so a candidate measured on easy corpora beat a best measured on hard ones, and some "improvements" kept along the
    way were noise.
- **What exists does not cover it.**
  - More `samples` shrink the spread only with √n: bringing ±0.5 down to ±0.05 needs about 100 runs per measurement.
  - Goal confirmation (`goal.metric.confirm_samples`, `GoalEngine::confirmCandidate`) re-measures only a candidate
    that meets the target, at the end of the run. The keeps along the way are still decided by noise.
- **Most of that noise is shared.** A corpus that is easy for one compressor is easy for the other. Measuring the
  candidate and the reference on the **same inputs** cancels the shared part (common random numbers, a standard
  variance-reduction technique). What remains is how much the difference between the two programs varies from input
  to input, which is far smaller. A check on the scenario's own corpus generator (2026-12-19, 30 seeds, two
  standard-library compressors as stand-ins for a candidate and a best, median of 3):

  | Compressors compared | Difference, inputs not shared (sd) | Difference, same inputs (sd) |
  |---|---|---|
  | Two LZMA variants that differ in one model parameter (true difference about 0.01) | −0.39 … +0.38 (0.255) | −0.01 … 0.00 (0.003) |
  | zlib against bz2 (different algorithms, true difference about 2.0) | +1.61 … +2.28 (0.262) | +1.80 … +2.13 (0.114) |

  Without shared inputs, a change worth 0.01 moved by more than `min_delta` (0.1), in either direction, in 7 of the
  10 comparisons; with shared inputs it never did. The closer two candidates are, as successive research attempts usually
  are, the more of the noise is shared.
- **Timing metrics have the same problem in time.** `best` was measured minutes or hours earlier, under another host
  load. A reference measured right next to the candidate cancels that drift too.
- **Asynchronous lanes (ADR-0012).** Proposals are serialized and `best` advances by CAS, but `best` can move between
  a candidate's measurement and its proposal. The goal confirmation already holds the proposal while it measures, so
  `best` cannot move under it.
- **The agents must not predict the inputs.** In round 1 a format-specific compressor fitted to the fixed corpus
  scored 6.13 there and 2.0–2.3 on fresh corpora. Inputs that an agent can know in advance get fitted.
- **The code under measurement must not recover the seed either.** It runs while its seed is in use: the metric
  generates the inputs from the seed and then runs that code on them. Code that recovers the seed can rebuild the
  inputs instead of processing them; a compressor stores only the seed and its decompressor regenerates the corpus. The
  first implementation of this ADR passed the seed in an environment variable, and the metric removed it from its own
  environment before running the candidate. Review (2026-12-19) showed that this is not enough: `/proc/self/environ`
  keeps a process's initial environment, and `/proc/<ppid>/environ` holds the parents'. A probe compressor that read
  them scored a ratio of 15639 on `compression-random`. A seed must therefore be **unpredictable when the code is
  committed and unrecoverable by that code when it is measured**. Code under measurement runs as the same user as the
  metric, so it can read:
  - the environment and command line of every process it can see;
  - their open files, standard input included (`/proc/<pid>/fd`);
  - their memory, when ptrace rules allow;
  - files the run writes (journal, logs) when they are visible;
  - the inputs themselves. A small seed space can be searched exhaustively from them, and the output of a seeded
    Mersenne Twister reveals its state.

## Decision
1. **Every run of a command metric gets a seed, on its standard input only.**
   - **What a seed is.** A 64-bit seed is drawn from the system CSPRNG (`QRandomGenerator::system()->generate64()`)
     when the measurement starts, that is after the candidate's code is committed. Each sample gets its own seed; the
     baseline, candidates, combinations and goal confirmations all draw fresh seeds.
   - **How it is delivered.** The engine writes the seed in decimal, followed by a newline, to the standard input of
     `goal.metric.command` and closes it. Before this ADR that input was `/dev/null`. The seed is not in the
     environment (`/proc/<pid>/environ`) or in the arguments (`/proc/<pid>/cmdline`): both stay readable by the
     processes that inherit them or can see them.
   - **Always a pipe, drained by the metric.** Standard input is a pipe (`QProcess`), never a seekable file: whatever
     holds a regular file as standard input lets any process that can open its `/proc/<pid>/fd/0` read the seed again
     from the start, a wrapper script's included. Bytes read from a pipe are gone.
   - **Using it.** A metric with random inputs derives them from the seed; a metric that ignores it is unaffected.
   - **Where it is never written.** Seeds are never written to the worktree, a prompt, a log or the journal. The
     journal names the seeds of a reference by a digest (`seeds_digest`, SHA-256 of the decimal seeds joined by
     `,`): a later measurement on the same seeds (the current best at the proposal, item 2.2) runs code under test
     that may be able to read the journal. 64 bits make both the digest and the inputs useless for searching the
     seed.
   - **The sandbox.** With the sandbox (ADR-0010), every metric command runs in its own PID namespace with a private
     `/tmp`, so the engine and the other lanes' processes are invisible to it. Without the sandbox
     (`sandbox.mode: none`), all processes run as one user with nothing between them, and there is no guarantee.
2. **`goal.metric.paired`** (boolean, default `false`, command metrics only). When true, a candidate is only compared
   with a reference measured **on the candidate's seeds**:
   1. **Against its base, in the lane.** After a candidate is measured on seeds S, the lane's worktree is reset to the
      commit the candidate was built on (the best its attempt started from, or for a combination the best it was
      replayed onto), the metric runs again with the same seeds in the same order (same `samples`, same
      `aggregate`), and the worktree is reset back to the candidate. This runs outside the proposal queue, so other
      lanes keep proposing (ADR-0012). The verdict "beats its base by `min_delta` on S" replaces the comparison with
      a stored value wherever the engine asks whether a candidate improved: it gates `goal.verify` and the replay onto
      a newer best. If the reference cannot be measured, the attempt fails with `metric_failed`.
   2. **Against a best that moved, at the proposal.** When best is still the candidate's base, step 1 already gave
      the comparison. When best moved and the candidate is replayed onto it (ADR-0012), the combination is measured
      and gets its own step 1 against the best it was replayed onto. When an option is compared with a best that is
      not its base (`replaced`, or the standalone candidate next to a combination), the engine measures the current
      best on that option's seeds **while it holds the proposal**, like the goal confirmation, so best cannot move
      between the reference and the CAS. Options that did not beat their own base, or failed `goal.verify`, are not
      measured again.
   3. **Decision.** An option qualifies when it beats its base and the current best, each on the option's own seeds
      (one measurement when the base is the best), and passed `goal.verify`. Among qualifying options, the one with
      the larger gain over the current best on its seeds wins; on a tie, the one that does not replace `best` wins
      (as in ADR-0012). A stop during a proposal-time reference ends the attempt as `stopped`; a failed one, when no
      other option qualifies, as `metric_failed`.
   4. **Stored values do not change meaning.** `best`'s value (`run.json`, history, target check, the `metric` of
      events) is still the kept candidate's own aggregate on its seeds, or the confirmation's fresh value. Values from
      different measurements are no longer compared with each other.
3. **Goal confirmation decides the target only.** `confirm_samples` still measures the candidate alone, on fresh
   seeds, and the goal is met only when the fresh value meets the target. With `paired` the confirmation does not
   re-decide the improvement, which the paired comparison already settled on common seeds: the candidate is kept with
   the fresh value either way, and `unconfirmed` happens only when the fresh runs fail. Without `paired`, the
   confirmation is unchanged.
4. **Journal.** The new event `goals.reference_measured` records every reference: the candidate and its value, the
   reference commit and its value (or the error), `against` (`base` or `best`), the digest of the seeds
   (`seeds_digest`, item 1) and the number of samples.
   With `paired`, `goals.candidate_kept` adds `reference_metric`, the replaced best's value on the kept candidate's
   seeds.
5. **The agents are told.** With `paired`, the goal block of every prompt says that the candidate and the best are
   measured on the same freshly drawn inputs at each comparison, so values from different measurements are not
   comparable; history rows carry the reference value next to the reason.
6. **Metric authors keep the seed away from the code under test.** A metric that lets the candidate's code reach the
   seed, or the state of the input generator, lets that code rebuild the inputs. For example, a decompressor could
   regenerate the corpus from the seed instead of decoding it. The engine cannot enforce this; the protected paths
   keep the agents from changing the metric. A metric with random inputs:
   - reads standard input (the pipe) to the end before any code under test runs, so nothing is left in it for a
     wrapper's `/proc/<pid>/fd/0`;
   - makes the process that holds the seed non-dumpable (`prctl(PR_SET_DUMPABLE, 0)`) before reading it. Processes of
     the same user can then no longer read its memory, environment or open files through `/proc` or ptrace;
   - runs the code under test only in child processes that never held the seed, and removes the files it hands them
     before the next call;
   - never prints or writes the seed;
   - derives the inputs with a generator whose output reveals neither the seed nor a state that regenerates the rest:
     a keyed hash in counter mode, not a seeded Mersenne Twister.

   `compression-random`'s `bench/evaluate.py` does all of this: BLAKE2b in counter mode keyed by the seed, with
   compress and decompress each in a fresh interpreter.

## Consequences
- **Benefits:**
  - a keep reflects the code, not the inputs: `min_delta` compares like with like;
  - timing metrics benefit too: the reference runs next to the candidate, on the same host state;
  - the replay decision of ADR-0012 ("the candidate improved on its own base") is paired as well;
  - in the common case (best did not move) the comparison needs no extra wait in the proposal queue;
  - auditable pairing: references measured on the same seeds have the same `seeds_digest`.
- **Costs and what is lost:**
  - every measured candidate and combination costs twice the metric runs (`samples` for the candidate, `samples` for
    the reference) and two more worktree resets; on `compression-random` (3 samples), 6 runs per candidate instead
    of 3;
  - a comparison with a best that moved adds `samples` runs while the proposal is held, so other lanes' proposals
    wait for them (as they wait for a goal confirmation);
  - the remaining noise is the candidate-by-input interaction on `samples` seeds; selecting among many candidates can
    still keep one that did well on its seeds by chance, only much less often;
  - history values from different measurements can look like regressions (best 9.4, then a kept 9.3 that beat best
    on its own inputs); the history row and `goals.candidate_kept` carry the reference value to explain it;
  - every metric command now gets its seed on standard input instead of `/dev/null`, also without `paired`; a metric
    that reads standard input for something else would read the seed;
  - a measurement cannot be replayed from the journal, which keeps only the seeds' digest;
  - metrics with random inputs carry the obligations of item 6, and one that ignores them can be gamed. The engine
    cannot check it; `tests/goals/test_goal_loop.py` keeps a probe that checks `compression-random`'s evaluator;
  - the reference runs in the lane's worktree after `git reset --hard` and `git clean -fd`, like every measurement:
    files that git ignores survive the reset, for the reference as for the candidate;
  - `min_delta` keeps its meaning but not its scale. A value chosen for unpaired noise is far too coarse once both
    sides see the same inputs. On `compression-random`, after the first iteration, a candidate's paired difference
    varied by at most 0.13 across seeds, while unpaired medians moved by ±0.5. With `min_delta` 0.1, all 12 real
    gains of 0.02–0.09 in round 4 were discarded, and both Muse runs stalled. A paired metric needs its own
    `min_delta`, measured from paired differences.
- **Affected invariants:** none changed. INV-10: every step is event-driven, no polling; INV-07: references run in the
  lane's own worktree and sandbox; INV-01: no model is called to measure.

## Alternatives considered
| Alternative | Why not |
|---|---|
| Re-measure `best` on the candidate's seeds at the proposal, for every candidate | Holds the proposal queue for `samples` runs per candidate, so with several lanes every proposal waits; and the replay decision ("did the candidate improve on its own base?") stays unpaired. Measuring the base in the lane, outside the queue, gives both; the proposal measures only when best moved |
| Fixed seeds for the whole run | No extra runs, but every candidate is selected on the same inputs, so the search fits them (round 1's fixed corpus); and seeds reused across attempts can leak: a candidate's code that writes the seed into a file git ignores, which survives the reset, hands it to the next attempt's agent |
| New seeds per best (best re-measured once when it changes; candidates measured on its seeds) | One extra measurement per keep instead of per candidate, but seeds are reused by all attempts of one best (same leak), and with asynchronous lanes a candidate measured on an older best's seeds needs a new reference anyway |
| Measure candidate and best interleaved at the proposal (A/B/A/B) | Best against drift, but repeats the candidate's measurement and holds the queue for 2 × `samples` runs |
| A statistical test on the paired differences (sign test, t-test) | Needs a confidence parameter and more samples to have any power; the paired aggregate with `min_delta` keeps today's semantics. It can be added later on top of the paired values |
| Many more `samples` | The spread shrinks only with √n (about 100 runs to reach ±0.05 on `compression-random`); pairing removes the shared part instead |
| Paired goal confirmation (best measured again on the confirmation's seeds) | Doubles the confirmation's runs; the confirmation decides the target, a property of the candidate alone, and every other keep is decided on `samples` paired seeds, so a confirmed candidate follows the same rule |
| Pairing on by default | Doubles the measurement cost of every goal, including deterministic metrics that gain nothing from it |
| The seed in an environment variable (`ZABOT_GOAL_SEED`, this ADR's first implementation) | `/proc/<pid>/environ` keeps the initial environment of the metric's processes, so removing the variable inside the metric does not hide it from the code it runs. A probe compressor read it and scored 15639 on `compression-random` |
| The seed as a command-line argument | `/proc/<pid>/cmdline` is readable by every process that can see the metric's processes |
| A seed file that the metric reads and deletes | It needs a path visible inside the sandbox, readable until the metric deletes it, and cleanup when the metric fails. Standard input has no path, and reading it consumes it |
| 32-bit seeds | A fast input generator can be searched exhaustively from its output (2³² seeds), and so can a digest of the seed in the journal; 64 bits cannot |

## Verification
- AC-F1-24 in [`docs/plan/phases.md`](../plan/phases.md), covered by `tests/goals/test_goal_loop.py` with the fake ACP
  agent:
  - `test_paired_measurement_ignores_lucky_inputs` — a metric whose noise belongs to the seed (one seed is "easy" by
    5): without `paired` a worse candidate measured on the easy seed is kept; with `paired` the reference on the same
    seeds exposes it and it is discarded, a real improvement is kept with `reference_metric`, the reference runs with
    the candidate's seeds in order, and a goal confirmation adds no reference;
  - `test_paired_measurement_with_async_lanes` — with asynchronous lanes, a candidate whose base is no longer the
    best is compared with a reference of the current best measured on its own seeds while the proposal is held, and
    the ADR-0012 outcomes (`replaced`, `rebase_conflict`, a linear `best`) hold.
  - `test_candidate_code_cannot_recover_the_seed`: a probe compressor (`tests/fakes/seed_probe_compressor.py`) looks
    for the seed everywhere listed in the context and scores a huge ratio when it finds it; installed by the fake
    agent in `compression-random`, it scores about 1, both alone with the evaluator and through the engine in the
    sandbox. A control shows that it does find a seed placed in its environment (the leak of the first
    implementation).
- `tests/goals/tst_goalspec.cpp`: `goal.metric.paired` defaults to false, parses, and is refused with a judge metric.
- With real agents (accepted on 2026-12-19): 4 runs on `compression-random@hard` with `paired: true`
  ([round-4 report](../benchmarks/2026-12-19-round-4/REPORT.md)). Every candidate was re-measured against the commit it
  started from on 9 fresh seeds. All 10 kept candidates held up, better on 9 of 9 seeds each. The engine's paired
  differences on 3 seeds matched the fresh ones within 0.08 (median 0.01), with no sign flipped. The final compressors
  matched round 2's on shared seeds. The round also showed that `min_delta` has to be set for the paired noise, which
  is much smaller (Consequences): the 12 candidates discarded as `not_better` were all real gains of 0.02–0.09.
