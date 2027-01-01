# Continuous-goal benchmarks (real agents)

Harness that runs the continuous-goal engine (ADR-0010, `zabotctl goal`) with **real native agents** over a matrix:

- scenario (task), optionally its **hard** variant (stricter target);
- structure (graph, roles and models);
- instruction version (`v0` minimal, `v1`… written in the teaching rounds);
- repetitions.

Published results: [`docs/benchmarks/`](../../docs/benchmarks/README.md).

> This spends provider quota. The automated tests (`ctest`) only use the fake ACP agent; this harness is manual.

## Scenarios (`scenarios/<name>/`)

Each scenario is a folder with:
- `project/`: the initial repository;
- `scenario.json`: goal, metric, verification, protected paths, limits, the `check` command used by the graphs, and
  an optional `hard` block that tightens the goal;
- `instructions-vN.md`: versions of the agent's program. `v0` is minimal; `v1` adds method, domain hints and the
  pitfalls seen in round 0; `v2` (`primes`, `pairs`) adds the round-1 lessons: what beat the reference, measuring
  before changing, and changing approach after two failed attempts. `v3` (`primes`, `pairs`) applies the round-2
  lessons: it teaches how to search (profile the parts, survey alternatives, micro-benchmark them in `/tmp`) instead
  of naming the known solution, which anchored Muse in round 2, and makes "one experiment per turn, at most two
  metric runs" a hard limit, because DeepSeek spent whole 600 s turns on 57–62 tool calls.

| Scenario | Kind of task | Metric (target) | Hard variant |
|---|---|---|---|
| `steps` | Follow exact rules (at most 3 per experiment) | value ≤ 15, with verification | — |
| `primes` | Algorithm speed | cost ratio vs a reference sieve (fresh processes, interleaved) ≤ 2.0 | ≤ 0.78 |
| `pairs` | Complexity O(n²) → O(n) and beyond | cost ratio vs a dict-counting reference on 150k–200k items ≤ 1.5 | ≤ 0.86, confirmed with 3 fresh samples |
| `routes` | Heuristic research (travelling salesman) | cost ≤ 46,500 | ≤ 42,500 |
| `knapsack` | Exact goal while maximizing | value = 14,923 (optimum) | exact method required |
| `compression` | Hard research, no zlib/lzma | ratio ≥ 3.2 | ≥ 4.8 |
| `compression-random` | Generalization: two corpora generated afresh per sample, median of 3, paired with the base on the same corpora (ADR-0013) | ratio ≥ 4.0 | ≥ 9.0 (≥ 9.5 before round 4), confirmed with 21 fresh samples (9 before round 5) |
| `bugs` | Fix 8 bugs | 0 failing tests | — |
| `csv` | Implement from tests (RFC 4180) | 0 failing tests | — |
| `lru` | Implement a class with O(1) operations | 0 failing tests | — |
| `aggregation` | Data transformation specified by tests | 0 failing tests | — |
| `security` | Fix path traversal, shell/SQL injection, eval | 0 failing tests | — |
| `refactor` | Shrink code without changing the output | ≤ 30 lines | ≤ 20 lines |
| `docs-judge` | Documentation scored by a judge agent of another model | score ≥ 8.5 | ≥ 9.5 |

Speed metrics (v4) run the candidate and a reference implementation back to back, each in a fresh interpreter
(import + call, random inputs), and report the median cost ratio. The cost of a run is max(wall time, CPU time of its
whole process tree) ([`costclock.py`](scenarios/primes/project/bench/costclock.py)): parallel workers pay for the CPU
they use, orphaned workers are reaped and counted, bytecode caches next to the source are ignored, and native extension
modules are refused. Earlier versions were gamed or noisy:
- v1 timed calls in-process: an agent precomputed tables at import time, another kept a cache in module globals
  across reloads, a third embedded a base64 table of answers;
- v2 timed absolute milliseconds in fresh processes, which swung 2x with the load of the shared host;
- v3 (wall-time ratio) let six forked workers beat the single-core reference.

Hard targets sit just below the best known solution measured with the scenario's own metric. To recalibrate one,
measure reference solutions with [`calibrate.py`](calibrate.py), which needs no agent: it swaps each solution into a
fresh copy of `project/`, runs the verification once and the metric `--reps` times, interleaved across solutions, and
prints min, 10th percentile and median. The `pairs` references are in
[`scenarios/pairs/calibration/`](scenarios/pairs/calibration/) (outside `project/`, so they are not copied into the agents' repository):

```bash
python3 -I bench/goals/calibrate.py --scenario pairs --reps 10 bench/goals/scenarios/pairs/calibration/*.py
```

`primes`, `pairs` and `compression-random` also have a readability gate (`tests/test_style.py`, part of
`goal.verify`): no lines over 120 characters, 4-space indentation, no `;`, and no bodies on the same line as their
`if`/`for`/`def`. It rejects minified code, which round 1 produced to cut compile time.

### Planted bytecode (2026-12-19)

Every scenario's `.gitignore` ignores `__pycache__/` and `*.pyc`. Ignored files survive the engine's `git clean -fd`
between attempts and never show in a diff. Python also loads a `.pyc` compiled with an unchecked hash (PEP 552)
without reading its source. A review found that an agent could plant `bench/__pycache__/costclock.cpython-312.pyc`
and so set the metric's output, or plant one for a test in `tests/__pycache__/` and pass `goal.verify`. Two layers
now close this:
- **Engine:** before every metric command and verification run, protected paths (`bench/`, `tests/`) hold exactly the
  measured commit. Untracked and ignored files are removed and changed tracked files are restored
  ([`continuous-goals.md`](../../docs/architecture/continuous-goals.md), section 1). This covers every scenario.
- **Harness, defense in depth:** `primes`, `pairs` and `compression-random` run their metric and verification through
  [`bench/nocache.sh`](scenarios/primes/project/bench/nocache.sh). The script deletes every `*.pyc` in the project,
  then runs the command with `PYTHONPYCACHEPREFIX` inside `/dev/null` (nothing can exist there) and
  `PYTHONDONTWRITEBYTECODE=1`. This also covers what the engine leaves alone: an ignored file outside protected paths.
  For example, a sourceless `unittest.pyc` in the project root wins over the standard library under
  `python3 -m unittest`, so a broken candidate would pass verification. Values are unchanged; the rev changed because
  `bench/` changed: `primes` 05215913 → a018e794, `pairs` bee61f2b → b777f40d, `compression-random` 9091a81e →
  e6851211.
- **`compression-random`'s seed (ADR-0013):** the evaluator now takes the engine's seed from standard input, keeps it
  out of reach of `compressor.py` (compress and decompress each run in a fresh interpreter), and generates the corpora
  with BLAKE2b in counter mode. The corpora differ for the same seed, so the rev changed again: e6851211 →
  210ac860. Values from earlier revs are not comparable.

The other scenarios still run `python3` directly: the engine covers `bench/` and `tests/`, but not a sourceless
`.pyc` in the project root.

## Structures (`--structure`)

| Structure | Graph and roles |
|---|---|
| `solo:<profile>` | 1 lane, 1 writing node with the profile |
| `effort:<profile>:<level>` | Same as `solo`, with `effort` (minimal…max) |
| `duel` | 2 lanes, `rotate` between DeepSeek and Muse |
| `monitor` | `duel` + a monitor agent every 2 iterations |
| `graph` | 2 lanes: explore (read) → implement (`continue`) → review (other model, read) → fix (`continue`) → check (command) |
| `free-subagents` | Free models as subagents: scouts explore (read); DeepSeek/Muse implement; DeepSeek/Muse Free review |
| `free-only` | Same graph with free models only |
| `free-fallback` | Failover: crashing agent → DeepSeek Free → Muse Free |
| `failover` | Crashing agent → missing model (refused by the pinned model) → agent out of quota → DeepSeek |

Profiles and models live in [`profiles.json`](profiles.json).

## Usage

```bash
python3 -I bench/goals/run_bench.py --zabotctl build/zabotctl --out /tmp/bench/r0 \
    --scenario primes --scenario routes --structure solo:ds --structure solo:muse --instructions v0 --parallel 4
python3 -I bench/goals/run_bench.py ... --hard --instructions v1
python3 -I bench/goals/report.py --input /tmp/bench/r0 --export docs/benchmarks/<date>-<label>
```

Before the batch starts, the harness sends a **quota probe**: one short ACP turn ("reply OK") to every real profile
the batch uses (test profiles such as `fake-crash` or `missing-model` fail on purpose and are not probed). It speaks
ACP like the engine (same pinned model, same quota classification as `AgentSlot`). A run that uses a profile
answering with a quota error is skipped, with a message naming the profile and the runs; the probe result of every
profile goes to `probes.jsonl`. Other probe failures (timeout, crash, model not offered) are printed, and their runs
go ahead. In round 2 every free-tier run wasted 24 minutes waiting out quota cooldowns.

Useful options:
- `--no-probe`: skip the quota probe; `--probe-timeout S` (default 120): limit of each probe turn;
- `--reps N`: repetitions;
- `--stop-after S`: scheduled stop (`--stop-with stop|sigterm`); `--resume`: resume after the stop;
- `--turn-timeout S`, `--session-max-turns N`, `--max-iterations N`, `--max-hours H`;
- `--verify-repairs N` (0–3, default 0): `goal.verify.repair_turns` for the scenarios that have a verification
  (ADR-0014);
- `--no-stop-on-goal`: soak.

## Output

- `runs.jsonl`: one summary per run:
  - status and goal; time to goal, iterations (the highest lane iteration), attempts (all lanes), best result;
  - how kept candidates entered `best` (`kept_via`: `direct`, `rebased`, `replaced`; ADR-0012);
  - goal confirmations (`goal_confirmations`: `confirmed`, `unconfirmed`; `goal.metric.confirm_samples`);
  - repair turns (`verify_repairs`: the budget `turns`, `requested`, and `kept` for kept candidates that needed one;
    `goal.verify.repair_turns`, ADR-0014);
  - paired references (`paired_references`: `base`, `best`; `goal.metric.paired`);
  - turns, p50/p90 latency, tokens and tool calls;
  - outcome codes of failed/discarded lanes (`verify_failed`, `no_changes`, `metric_failed`…), protected paths
    reverted (`protected_reverted`; `protected_reverted_in_measurement` counts the times the candidate's own code
    changed them while it was measured);
  - processes left and RSS.
- `turns.jsonl`: one record per agent turn (event `goals.turn_finished`).
- `probes.jsonl`: the quota probe of each profile (result and seconds).
- `raw/<run>/`: journal, `run.json`, `results.tsv`, agent logs and `zabotctl` output. **Do not publish**: it holds
  prompts, answers and local paths.

`report.py` exports only metrics and short reasons, with local paths and the user name replaced by placeholders,
plus an automatic "what to improve" note per run.


## Adaptive versus fixed teams

Use the [adaptive goal graph](../../docs/architecture/continuous-goals.md#adaptive-cooperation)
with a single author and the 7/2 reader layout to allow all four sizes. Use the corresponding fixed
1, 3, 5 and 10 agent DAGs as controls. Keep the baseline source, protected evaluator, author model,
workload, CPU settings, duration and verification policy identical within each block. Rotate the
control order and alternate the author between blocks. Preserve interrupted windows for diagnostics.

For 25-minute throughput trials, compare independent result bundles with
`python3 -I bench/goals/compare_adaptive.py adaptive.json controls.json`. Each file has a
`trials` array. Each trial has a block number, `author`, `team` (integer or `"adaptive"`),
`started` and `deadline` in milliseconds, `status`, `first_kept_s` (nullable), `failed_turns`,
`usage` (including `total_tokens` and `unmetered_turns`), and `progress` (accepted changes
with elapsed `seconds`). Record five positive throughput `scores` and an `input_id` identifying
the ordered held-out inputs. Set `eligible` only for uninterrupted, independently verified arms.
The comparator checks pair compatibility. It cannot verify the provenance of an input bundle.
The 3% threshold is a practical reporting convention. Four blocks are exploratory.

## Offline reporting throughput

From the repository root with the baseline commit available locally, run

```sh
work=$(mktemp -d)
git show 3c043ac94fe65d28b33f96f9a14e5c278630ad4b:tools/self_evolve.py > "$work/reference.py"
ZABOT_DATA_DIR="$work/data" python3 -I bench/goals/harness_throughput.py "$work/reference.py"
```

The script checks the reference digest before loading it. Use a reviewed checkout for the current
harness. No agents or provider access are required. The default nine deterministic inputs include
incomplete counters and malformed latencies. Each batch compares the complete output for equality,
alternates execution order and measures process CPU time. An index of 100 means parity with the
40-contract reference. A larger number means faster local processing across the six functions.
