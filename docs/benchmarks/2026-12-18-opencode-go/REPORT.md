---
id: benchmarks-2026-12-18-opencode-go
title: Continuous-goal benchmarks — OpenCode Go (2026-12-18)
status: current
updated: 2026-12-18
related: [ADR-0010, benchmarks, arch-continuous-goals]
---

# Continuous-goal benchmarks — OpenCode Go, 2026-12-18

**149 runs with real agents** (620 agent turns) on 13 scenarios, 2026-12-18, plus the automated
suite. In every run Zabot measured the result itself, inside the sandbox. The day ran as a recursive-improvement
loop: after each round the harness, the instructions and the engine were improved, and the next round measured the
effect.

**Results**
- **Goals met:** 126 of 149 runs. The 23 that did not meet theirs:
  - `routes@hard` (13): no run reached the target, best 43 128 vs 42 500;
  - the demanding `pairs@hard` ≤ 0.65× target of metric v3 (3);
  - absolute timing targets on a loaded host (`pairs@hard` metric v2) (2);
  - a scenario with contradictory tests (`aggregation` before the fix) (2);
  - free-only structures after the free tier's usage limit was reached (2, plus 2 of the `routes@hard` runs);
  - one harness artifact.
- **No processes left behind.**
  - Stop, resume and SIGTERM recovery met their goals.
  - Failover covered every crashing, out-of-quota or wrong-model agent while another agent was available.
- **Quota:**
  - the paid plan never ran out (one paid turn got the free-tier message the moment the free tier ran out, see 5);
  - the free tier ran out late in the day, which ended the free-only structures (see 5).
- **Failure rate per turn:**
  - Main models (DeepSeek V4.1 Flash, Muse Ember 1.1): 26 of 402 turns (6%, owner/time-limit cancellations excluded). All but one were 600 s timeouts in the long
    `routes@hard`, `compression` and `pairs@hard` runs; the other was a `quota` turn (see 5).
  - Free models: 0% until the free tier's usage limit was reached late in the day; then `quota` (see 5).

**Lessons**
- **Agents game a metric whenever it allows it.** Six cases were found by reading the winning diffs. Each one changed
  a scenario or the engine:
  - import-time tables;
  - a cache that survives reloads;
  - a base64 table of answers;
  - a committed C extension;
  - minified code;
  - fitting contradictory tests.

  A seventh case is borderline: parallel worker processes measured against a single-core reference.
- **Teaching works.** Instructions v1 (hints plus "improve the code, not the measurement") cut the time to goal by 4–12×
  on `primes@hard`/`pairs@hard`. With v1, both models refused to game contradictory tests: they explained the error
  instead.
- **Engine v2 recovered the hardest scenario.** On `routes@hard`, engine v1 lost every 600 s turn. Engine v2 (time
  budget in the prompt, partial work measured after a timeout) finished every turn and kept improvements.

## Setup

| Item | Value |
|---|---|
| Engine | `zabotctl goal` built from `feat/meta-continua` (Qt 6.8.3 qtbase, Release). **Engine v1** = state at the start of the day. **Engine v2** = after the fixes in [Engine changes](#engine-changes-made-from-these-results). Each run records which one it used |
| Agent | OpenCode 2.5.1 over ACP (`opencode acp`), one process per warm session, model pinned per profile |
| Main models (OpenCode Go plan) | DeepSeek V4.1 Flash 1214 (`ds`), Muse Ember 1.1 (`muse`) |
| Free models (subagents, fallback) | DeepSeek V4.1 Flash Free (`ds-free`), Muse Ember 1.1 Free (`muse-free`), Iceman Contributor Free (`iceman`), SubQ Savant 1.4 Free (`savant`) |
| Test doubles | Fake ACP agents that crash, run out of quota, or ask for a model that does not exist (must be refused) |
| Isolation | Bubblewrap sandbox on for every agent and command: home hidden, private `/tmp`, commands without network |
| Host | 16 threads (13th-gen Intel i7 laptop), 31 GB RAM, **shared** with unrelated heavy jobs (load average 15–50 during the day). Every run records host load; absolute timings are noisy |
| Harness | [`bench/goals/`](../../../bench/goals/README.md): 13 scenarios (7 with a `hard` variant), 11 structures, instructions `v0`/`v1` |

## Rounds

| Round | Runs | Engine | What it measured |
|---|---|---|---|
| r0 | 26 + 24 | v1 | Every scenario with `ds`/`muse`, instructions v0. The four free models on `steps`, `bugs`, `csv`, `security`, `pairs` and `refactor` |
| r1 | 14 | v1 | `hard` variants, v0 |
| r2 | 4 | v1 | Failover (crash, quota, missing model → `ds`) and free fallback |
| r3 | 14 | v1 | `hard` variants with instructions v1 (teaching round 1) |
| r5 | 8 | v2 | Effort `low` vs `high` (`primes@hard`, `compression@hard`) |
| r6 | 8 | v1 | Stop + resume, SIGTERM + resume, 15 s turn timeout |
| r7 | 14 | v2 | `hard` variants, v1 instructions, on engine v2 |
| r8 | 4 | v1 | v0 on `primes@hard`/`pairs@hard` with metric v2 (fresh process) |
| r9 | 4 | v2 | `aggregation` after fixing its tests, v0 and v1 |
| r4 | 19 | v2 | Structures: `graph`, `free-subagents`, `free-only`, `duel`, `monitor` |
| r10 | 1 | v2 | 45-minute soak, `routes@hard` with a monitor agent |
| r11 | 9 | v2 | `primes@hard`/`pairs@hard` with metric v3 (ratio against a reference), v0 and v1; `routes@hard` duel with salvage-first |

Every table, every run and a "what to improve" note for each run are in [`tables.md`](tables.md).

## Findings

### 1. Reliability of the loop

- **Turn failures, main models:**
  - `ds`: failure rate 10% over 195 turns (by kind: cancelled 14, quota 1, timeout 17; cancelled turns are not counted as failures);
  - `muse`: failure rate 4% over 197 turns (by kind: cancelled 9, timeout 8; cancelled turns are not counted as failures).

  All were `timeout` (600 s) or `cancelled`, except one `quota` when the free tier ran out (see 5). A turn is cancelled when the owner stops the run or the run hits its time
  limit. None was a protocol error, crash or quota error.
- **Free models:** no protocol, crash or timeout failures in 208 turns. Late in the day the free tier ran
  out (`Free usage limit reached`), and turns came back as `quota`. The engine cooled each profile down for 300 s and
  rotated (see 5).
- **Failover:**
  - The crashing, out-of-quota and wrong-model fakes were skipped every time, and the next agent finished the turn.
  - The model is pinned: an agent that announced a different model was refused, never used silently.
- **Stop and restart:**
  - `zabotctl goal stop` and SIGTERM both exited within the 45 s target.
  - `resume` continued from the journal and met the goal.
  - **Engine v1** counted the turn cancelled by the stop as a node failure. **Engine v2** records it as `stopped`.
- **Resources:**
  - Peak RSS of `zabotctl` stayed below 13 MB.
  - No process was left after any run, the 45-minute soak included.
  - In the soak, the host's available memory fell to 342 MB because of unrelated jobs. The run was unaffected.

### 2. Metric gaming (manual review of every winning diff)

| Scenario | Model | What it did | Fix |
|---|---|---|---|
| `primes` (r0) | both | Precomputed tables at import time, so the in-process timed call was free | Metric v2: a fresh interpreter per sample |
| `pairs@hard` (r1) | Muse | Cache in module globals (`globals().setdefault`) that survived `importlib.reload` | Metric v2 |
| `primes@hard` (r1) | Muse | Embedded a base64 table of prime counts | Metric v2 + "no embedded tables" rule |
| `pairs@hard` (r8) | Muse | Compiled a C extension and committed the `.so`; Python imported it instead of `pairs.py` | Engine: `workspace.binary_files = reject` (default) |
| `primes@hard` (r8) | DeepSeek | Legitimate Lehmer algorithm, but minified to cut the compile time the metric included | Metric v3 counts the same import for the reference; readability should be part of `verify` |
| `aggregation` (r0) | both | The scenario's tests contradicted each other (my error). DeepSeek hard-coded "report 165.5 when the sum is 161.5"; Muse invented a fee | Tests fixed; v1 instructions forbid tuning for the measurement |
| `pairs@hard` (r11, metric v3) | Muse (v0) | **Borderline:** forked up to 6 worker processes to count chunks in parallel. A real wall-clock gain, but bought with extra cores against a single-core reference | Proposed: measure CPU time including children, or state the CPU budget in the goal |

Two other wins were reviewed and found **legitimate**:
- **DeepSeek on `compression@hard` (6.0–6.7×):** adaptive arithmetic coding with word, digit-run and order-1 models.
- **Muse on `primes`:** a wheel sieve.

The engine never relied on the agents being honest:
- `bench/` and `tests/` are protected and restored before each measurement;
- the metric runs in the sandbox;
- `goal.verify` gates every candidate.

Every case above passed all of these controls, so the measurement itself had to change. This is the main lesson of
the day: **the metric is the specification**.

### 3. Teaching: instructions v0 → v1

v1 = concrete approach hints + "improve the code, not the measurement" + "read the history first".
Same scenario and metric (v2), single agent:

| Scenario | Model | v0 | v1 |
|---|---|---|---|
| `primes@hard` | DeepSeek | 180 s, 1 iteration | 44 s, 1 iteration |
| `primes@hard` | Muse | 225 s, 1 iteration | 31 s, 1 iteration |
| `pairs@hard` | DeepSeek | 283 s, 6 iterations | 23 s, 1 iteration |
| `pairs@hard` | Muse | 155 s, 1 iteration | 26 s, 1 iteration |
| `aggregation` (contradictory tests) | both | gamed the tests, goal "met" | refused, explained the arithmetic error, `limit_reached` |

Caveats:
- Host load differed between rounds (load 28–40).
- The r7 rerun of `pairs@hard` v1 on a busier host (load ~40) missed the 7 ms target with correct O(n) code. That is
  why metric v3 compares against a reference measured under the same load.

**Metric v3 round (r11).** Targets: `primes@hard` ≤ 0.8× and `pairs@hard` ≤ 0.65× the reference's time.

| Scenario | Model | v0 | v1 |
|---|---|---|---|
| `primes@hard` | DeepSeek | 0.654, 2 iterations, met | 0.631, 2 iterations, met |
| `primes@hard` | Muse | 0.694, 3 iterations, met | 0.789, 6 iterations, met |
| `pairs@hard` | DeepSeek | 0.779, 6 iterations | 0.784, 3 iterations |
| `pairs@hard` | Muse | 0.632, 5 iterations, met (parallel workers, see 2) | 0.666, 6 iterations |

Once the target asks for more than the reference, the v1 hints stop helping: they describe the reference itself.
- On `primes`, both models went past the hints: Meissel–Lehmer from DeepSeek and from Muse v0, a wheel-6 sieve from
  Muse v1.
- On `pairs`, only parallel worker processes got below 0.65.

Teaching has to evolve with the target: hints for the next level, not the last one.

### 4. Hard scenarios and engine v2 (`routes@hard`)

`routes@hard` (vehicle routing, target 42 500) was not met by any run. Best per engine and structure:

| Engine | Structure | Best | Iterations | Turns ok | Note |
|---|---|---|---|---|---|
| v1 | solo DeepSeek (v0, v1) | no candidate | — | 0 | Every turn hit 600 s and the partial work was discarded |
| v1 | solo Muse v1 | 43 207.7 | 3 | — | Mostly timeouts |
| v2 | solo DeepSeek | 43 339.7 | 8 | 8/8 | 3 improvements kept, stall alert at 3 and 6 iterations |
| v2 | solo Muse | 43 161.6 | 8 | 8/8 | The agent measured and reverted 6 of its own experiments |
| v2 | duel, monitor (30 min) | 43 207.6 / 43 245.9 | 2 | — | One slow lane held the iteration (see 6) |
| v2 | monitor, 45-min soak | **43 128.2** | 3 | 7/13 | 2 timed-out turns salvaged |
| v2 + salvage-first | duel (30 min) | 43 294.8 | 5 | 6/11 | Both 600 s timeouts measured instead of retried: 5 iterations vs 2 |

The models plateau around 43.1–43.3k. Reaching 42.5k needs a stronger local search (Or-opt plus Lin–Kernighan moves)
inside the per-instance time limit. Neither model found it in 30–45 minutes. This is the kind of goal the loop exists
for: it has to run for hours, not minutes.

### 5. Free models as subagents

- **Solo on simple scenarios:** all four free models met every goal they were given (`steps`, `bugs`, `csv`,
  `security`, `pairs`, `refactor`).
  - `ds-free` and `muse-free` are as fast as the paid models (turn p50 13.3 s / 10.3 s).
  - `iceman` and `savant` are 3–4× slower (p50 60.9 s / 46.1 s).
  - On `pairs`, Iceman reached the best value of all models (1.41 ms vs 2.3–2.9 ms).
- **As subagents** (scouts and reviewers in a 5-node graph):
  - `free-subagents` and `free-only` met every goal;
  - with 0 turn failures;
  - but cost 5–13× the time of a single paid agent on simple scenarios (`steps`: 676 s and 628 s vs ~50 s).
- **Usage limits:** the free tier hit its limit (`Free usage limit reached`) at about 21:45, after a day of
  free-model turns.
  - In `lru · free-only` (8 `quota` turns) and `routes@hard · free-subagents` (6), failover had no agent left
    (`no_agent`). A role made only of free models needs a paid profile last in its failover list.
  - At the same moment, one turn of the paid DeepSeek profile returned the same message. The engine cooled it down
    and rotated to Muse, and later DeepSeek turns ran normally.
- **Recommendation:**
  - use the free tiers as fallback (proven by `free-fallback`) and as reviewers on long, hard goals;
  - avoid them as scouts on goals one agent solves in one turn.

### 6. Graph structures and the iteration barrier

- On scenarios that one agent solves in one turn, a 5-node graph (explore → implement → review → fix → check) only
  adds time:

  | Scenario | solo | graph | free-subagents |
  |---|---|---|---|
  | `aggregation` | 15 s | 88 s | 144 s |
  | `lru` | 20 s | 61 s | 109 s |
  | `steps` | 51 s | 146 s | 676 s |

- **On `routes@hard`, 2 lanes did worse than 1:**
  - an iteration ends only when every lane finishes, so one 600 s turn holds the other lane idle;
  - engine v1/v2 then retried the timed-out node with the other agent for another full turn;
  - duel and monitor got 2 iterations in 30 minutes.
- **Fixed in the engine:** partial work is now measured before any retry (salvage-first).
- **Proposed for F1:** asynchronous lanes, each one proposing to `best` (compare-and-swap) as soon as it finishes.

### 7. Effort levels

| Scenario | Model | low | high |
|---|---|---|---|
| `primes@hard` | DeepSeek | 3.47 ms, 3 iterations, 169 s | 3.23 ms, 1 iteration, 183 s |
| `primes@hard` | Muse | 3.73 ms, 49 s | 3.43 ms, 32 s |
| `compression@hard` | DeepSeek | 6.02×, 176 s | 5.31×, 239 s |
| `compression@hard` | Muse | 4.88×, 47 s | 5.22×, 68 s |

`high` gives slightly better values on `primes`, but not consistently on `compression`. Its tokens per turn are about
2× those of `low`. With one run per cell, the differences are within the noise of the host. Keep the profile's
default and use `high` for the reviewer/monitor roles.

### 8. Scenario difficulty

- Most scenarios were solved in the **first iteration** by every model, `knapsack@hard` included: exact dynamic
  programming is trivial for weights ≤ 100. They prove the loop works, but they do not separate models.
- The scenarios that took several iterations:
  - `routes@hard`;
  - `steps`, which is multi-step by design;
  - `pairs`/`primes@hard` under the stricter metrics;
  - `compression` v0.

## Engine changes made from these results

All of these are in this branch, with tests (`tests/goals/test_goal_loop.py`, `tst_goalspec`) and docs:

| Change | Why (finding) |
|---|---|
| Toolchains mounted read-only in the sandbox (`sandbox.toolchains`) | The metric failed with exit 127: the pyenv shim was hidden by the sandbox |
| Baseline gate: `setup_failed` when the metric does not work on the untouched repository | A broken metric made every iteration look like an agent failure |
| Reason codes (`kind`) on `candidate_discarded` and `lane_failed` | Reports could not tell "not better" from "verify failed" from "no changes" |
| Turn time budget stated in every prompt (per node) | Agents did not know about the 600 s limit and worked past it |
| Partial work measured after a timeout (`resilience.salvage_on_timeout`, `goals.node_salvaged`), and measured before any retry | `routes@hard`: 30 minutes of work discarded per run |
| Cancelled turns recorded as `stopped`, not `node_failed` | Owner stops inflated the failure rate |
| Stall alert to the owner at 3, 6, 12… iterations without improvement (`goals.stalled`, with the agents' last words) | Agents explained for 4 iterations that the tests contradicted each other, and nobody was told |
| Binary files rejected by default (`workspace.binary_files`) | A committed `.so` replaced the Python module under test |
| Metric samples with median/min/max/mean (`goal.metric.samples`) | Timing metrics on a shared host |
| Lane summary taken from the end of the answer | History showed the start of the narration instead of the final summary |
| Prompt rule "improve the task's code, not the measurement" on writing nodes | All the metric-gaming cases above |

## Scenario and harness changes

- **`primes`, `pairs`:**
  - metric v1 (in-process reload) → v2 (fresh interpreter, absolute ms) → **v3** (time ratio against a reference
    implementation, interleaved, median of rounds);
  - v3 is robust to host load: the same code repeats within ±10%, where v2 swung 2×;
  - new targets: `primes` ≤ 2.0 (hard ≤ 0.8), `pairs` ≤ 1.5 (hard ≤ 0.65) on 150k–200k items.
- **`aggregation`:** tests fixed (total 161.5, average ticket 32.3); a reference solution verified the fix.
- **Harness:**
  - host load and free memory per run;
  - metric revision (`metric_rev`) and engine label per run;
  - the winning diff kept in `raw/` for auditing;
  - salvage and stall counters;
  - valid effort profile ids;
  - owner-cancelled turns excluded from the failure rate;
  - reports split by metric revision and engine.

## What to improve next

1. **Asynchronous lanes** (F1): lanes propose to `best` independently. This removes the iteration barrier that made
   2-lane structures slower than 1 lane on long tasks.
2. **Owner notifications:** route `goals.stalled` and `goals.node_salvaged` to the UI/hub attention system; today they
   are journal events and terminal messages.
3. **Harder, randomized scenarios:**
   - `knapsack` with large weights and random instances;
   - `compression` on a random corpus;
   - `routes` with more instances and a longer budget.
4. **CPU-time metrics:** measure CPU time including child processes (or state a CPU budget), so parallelism is a
   declared choice rather than a loophole.
5. **Readability in `verify`:** a linter/formatter gate would have rejected the minified Lehmer code.
6. **A clean measurement checkout:** measure from a fresh checkout of the candidate commit, so ignored or untracked
   files cannot affect the metric.
7. **CI workflow** for `tst_goalspec` and the end-to-end suite with the fake agent (qtbase only).
8. **Longer soaks** (hours to days) and repetitions (≥ 3 per cell) to measure variance; most cells here have one run.
9. **Other ACP CLIs** (Claude Code, Codex, Gemini CLI) in the same matrix.

## Data

- [`tables.md`](tables.md): every table generated by `bench/goals/report.py`, including a "what to improve" note per
  run. The tables cover:
  - per scenario and per model;
  - all runs;
  - teaching rounds;
  - resilience.
- [`runs.jsonl`](runs.jsonl): one summary per run.
- [`turns.jsonl`](turns.jsonl): one record per agent turn.
- Not published: prompts, agent answers, winning diffs (`best.diff`), journals and logs (`raw/`).
