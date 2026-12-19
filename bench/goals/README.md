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
  pitfalls seen in round 0.

| Scenario | Kind of task | Metric (target) | Hard variant |
|---|---|---|---|
| `steps` | Follow exact rules (at most 3 per experiment) | value ≤ 15, with verification | — |
| `primes` | Algorithm speed | time ratio vs a reference sieve (fresh processes, interleaved) ≤ 2.0 | ≤ 0.8 |
| `pairs` | Complexity O(n²) → O(n) and beyond | time ratio vs a dict-counting reference on 150k–200k items ≤ 1.5 | ≤ 0.65 |
| `routes` | Heuristic research (travelling salesman) | cost ≤ 46,500 | ≤ 42,500 |
| `knapsack` | Exact goal while maximizing | value = 14,923 (optimum) | exact method required |
| `compression` | Hard research, no zlib/lzma | ratio ≥ 3.2 | ≥ 4.8 |
| `bugs` | Fix 8 bugs | 0 failing tests | — |
| `csv` | Implement from tests (RFC 4180) | 0 failing tests | — |
| `lru` | Implement a class with O(1) operations | 0 failing tests | — |
| `aggregation` | Data transformation specified by tests | 0 failing tests | — |
| `security` | Fix path traversal, shell/SQL injection, eval | 0 failing tests | — |
| `refactor` | Shrink code without changing the output | ≤ 30 lines | ≤ 20 lines |
| `docs-judge` | Documentation scored by a judge agent of another model | score ≥ 8.5 | ≥ 9.5 |

Speed metrics (v3) time the candidate and a reference implementation back to back, each in a fresh interpreter
(import + call, random inputs), and report the median time ratio. Earlier versions were gamed or noisy: v1 timed calls
in-process (an agent precomputed tables at import time, another kept a cache in module globals across reloads, a third
embedded a base64 table of answers); v2 timed absolute milliseconds in fresh processes, which swung 2x with the load
of the shared host.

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

Useful options:
- `--reps N`: repetitions;
- `--stop-after S`: scheduled stop (`--stop-with stop|sigterm`); `--resume`: resume after the stop;
- `--turn-timeout S`, `--session-max-turns N`, `--max-iterations N`, `--max-hours H`;
- `--no-stop-on-goal`: soak.

## Output

- `runs.jsonl`: one summary per run:
  - status and goal; time to goal, iterations (the highest lane iteration), attempts (all lanes), best result;
  - how kept candidates entered `best` (`kept_via`: `direct`, `rebased`, `replaced`; ADR-0012);
  - goal confirmations (`goal_confirmations`: `confirmed`, `unconfirmed`; `goal.metric.confirm_samples`);
  - turns, p50/p90 latency, tokens and tool calls;
  - outcome codes of failed/discarded lanes (`verify_failed`, `no_changes`, `metric_failed`…), protected paths
    reverted;
  - processes left and RSS.
- `turns.jsonl`: one record per agent turn (event `goals.turn_finished`).
- `raw/<run>/`: journal, `run.json`, `results.tsv`, agent logs and `zabotctl` output. **Do not publish**: it holds
  prompts, answers and local paths.

`report.py` exports only metrics and short reasons, with local paths and the user name replaced by placeholders,
plus an automatic "what to improve" note per run.
