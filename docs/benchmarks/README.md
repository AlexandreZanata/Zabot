---
id: benchmarks
title: Continuous-goal benchmarks with real agents
status: current
updated: 2027-01-01
related: [ADR-0010, ADR-0004, ADR-0005, arch-continuous-goals]
---

# Benchmarks with real agents

Measured runs of the continuous-goal engine (`zabotctl goal`, ADR-0010) with **real native agents through ACP**.
The harness lives in [`bench/goals/`](../../bench/goals/README.md); this folder keeps the **filtered** results.

## Reports

| Date | Report | Agents | Runs |
|---|---|---|---|
| 2026-12-18 | [OpenCode Go: DeepSeek V4.1 Flash, Muse Ember 1.1 and free models](2026-12-18-opencode-go/REPORT.md) | OpenCode 2.5.1 (`opencode acp`) | 149 |
| 2026-12-19 | [Round 2: variance, metric v4, generalization, asynchronous lanes, goal confirmation](2026-12-19-round-2/REPORT.md) | OpenCode 2.5.1 (`opencode acp`) | 62 |
| 2026-12-19 | [Round 3: instructions v3, `pairs@hard` recalibrated, quota probe](2026-12-19-round-3/REPORT.md) | OpenCode 2.5.1 (`opencode acp`) | 8 |
| 2026-12-19 | [Round 4: paired measurement on `compression-random@hard`, `min_delta` and target recalibrated](2026-12-19-round-4/REPORT.md) | OpenCode 2.5.1 (`opencode acp`) | 4 |
| 2026-12-19 | [Round 5: `min_delta` 0.02 and target 9.0 checked, goal confirmation resized, salvaged work credited](2026-12-19-round-5/REPORT.md) | OpenCode 2.5.1 (`opencode acp`) | 4 |
| 2026-12-19 | [Round 6: repair turns on, where verification failures come from, empty salvage fixed](2026-12-19-round-6/REPORT.md) | OpenCode 2.5.1 (`opencode acp`) | 4 |
| 2026-12-31 | [RSI Research Round 4: 20 live paired runs, proof/counterproof and efficiency A/B](2026-12-31-rsi-research-round4-20-runs-report.md) | OpenCode 2.5.1 (pool) | 20 |
| 2027-01-01 | [Adaptive teams, single-author controls and harness reliability](2027-01-01-adaptive-harness/REPORT.md) | OpenCode Go (Muse Ember 1.1 and DeepSeek V4.1 Flash) | 20 matched windows |

## Method

- **Matrix:** scenario (optionally its `hard` variant) × structure (graph, roles and models) × instruction version ×
  repetitions. Each run is a real `zabotctl goal run` in a fresh copy of the scenario's repository, with a temporary
  `ZABOT_DATA_DIR` (INV-15) and the bubblewrap sandbox on.
- **Measured by Zabot, never by the agent:** the metric and `goal.verify` run after the engine commits the lane;
  `bench/`, `tests/` and `.zabot/` are protected paths, restored before every measurement.
- **What is recorded per run:** status and goal, time to goal, iterations, best value, turns and their latency
  (p50/p90, first event, first text), tool calls, tokens, agent failures by kind (`failed`, `quota`, `timeout`,
  `exited`), lane outcomes by reason code (`kind`), protected paths reverted, peak RSS, processes left behind, and host
  load (the benchmark host is shared, so timing metrics are noisy).
- **Quota probe:** before a batch, the harness sends one short turn to every real profile it will use and skips
  the runs whose profiles answer with a quota error (round 3 on).
- **Teaching rounds:** after each round the instructions (`instructions-vN.md`), the scenarios (when an agent found a
  way to game the metric) and the engine are improved, and the next round measures the effect.

## Publishing rules

- Only metrics and short reason codes are published: no prompts, agent answers, local paths, user names, account
  data or tokens. `bench/goals/report.py --export` applies the redaction; the raw folder (`raw/`) is never committed.
- Results are comparable only within the same scenario version: every run records the scenario's measurement
  revision (`metric_rev`) and the engine build (`engine`), and the tables split by them when they differ (e.g.
  `primes`/`pairs` metric v1 → v2 → v3).
- Timing metrics compare against a reference implementation measured under the same load (time ratio), because the
  benchmark host is shared and absolute milliseconds swung 2× with its load.
