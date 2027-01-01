---
id: arch-self-evolution
title: Self-evolution process ("autoevolução") for the RSI orchestrator
status: current
updated: 2027-01-01
related: [ADR-0027, ADR-0010, ADR-0015, arch-continuous-goals, arch-orchestrator]
---

# Self-Evolution Process ("Autoevolução")

Zabot uses a closed-loop, measurable self-evolution cycle to harden its RSI orchestrator ([ADR-0027](../adr/0027-dynamic-rsi-loop-and-model-pool.md)) and multi-provider model pool against real bugs, sandbox edge cases, and regressions.

All agent execution stays strictly inside native ACP agents (`INV-01`) and isolated temporary repositories and `ZABOT_DATA_DIR` folders (`INV-15`).

## 4-Stage Cycle

1. **Stress-Run (`tools/self_evolve.py run`)**
   - Copies read-only benchmark projects listed in [`bench/rsi/suite.json`](../../bench/rsi/suite.json) into fresh temporary git repositories.
   - Runs each scenario through `zabotctl rsi start` with `bwrap` + `zabot-sandbox` enabled and the declared provider/model `--pool`.
   - Default stress suite covers:
     - `steps`: sequential multi-wave hill-climbing (`value.txt` `30 -> <=15`, max `-3` per step, `verify.sh` checks `HEAD~1`).
     - `compression-random`: stochastic metric (`samples=3`, `confirm_samples=9`, `min_delta=0.02`, CSPRNG stdin seeds).
     - `refactor-hard`: line-count minimization with a rounding trap (`round(3.25, 1) == 3.2`).
     - `security`: fixing path traversal, shell injection, SQL injection, and unsafe `eval`.
     - `bugs`: multi-file bug-fix sweep (8 failing tests across 2 modules).
     - `knapsack` and `routes`: classic exact and heuristic optimization.

2. **Independent Verification & Forensic Classification**
   - Checks out `refs/zabot/run/<id>/head` in a clean detached worktree, verifies zero diff on protected paths (`bench/`, `tests/`), re-runs `verify_cmd`, re-runs `metric_cmd` with fresh CSPRNG stdin seeds, and checks for leftover uncleaned slots under `<data>/workspaces` or `<runDir>/integration`.
   - Classifies every anomaly into structured signatures (`commit_error`, `merge_or_cas_failure`, `protected_tamper`, `mcp_hub_idle_wave`, `timeout_or_hang`, `cooldown_or_quota`, `verify_repair_exhausted`, `slot_or_worktree_leak`, `unverified_claim`, `wave_regression`, `stall_triggered`, `limit_reached`, `setup_failed`).
   - Computes a deterministic **Fitness Score (`0..1000`)**:
     - Up to `700` points for independently verified `goal_met` rate.
     - Up to `150` points for monotonic progress / improvement over baseline.
     - Up to `150` points for engine hygiene (minus penalties for commit errors, slot leaks, unverified claims, idle waves, timeouts, and setup failures).
   - Recomputes progress from the independent finite measurement. A missing or contradictory
     `verified_goal_met` flag cannot earn credit. Legacy rows without a direction require distinct baseline
     and target values to infer it. A failed verification, a protected change,
     a leaked worktree, an unverified claim or a timeout blocks credit. Invalid telemetry counters are ignored
     independently so a damaged measurement does not discard other valid tasks.
   - Outputs `fitness=<score>` on stdout plus `evolution-report.json` and `evolution-report.md`. Each file is
     atomically replaced. Both formats redact common credential patterns in diagnostic strings. The Markdown
     renderer also escapes table separators. Review local reports and raw logs before sharing.
   - [Offline reporting contracts](../../tests/goals/test_harness_contracts.py) exercise malformed evidence,
     truncated events, bounded-memory telemetry, report rendering and cleanup on a failed replacement.

3. **Targeted Fix & Regression Test**
   - Separates model mistakes from real Zabot engine defects using the ranked anomaly report and run logs.
   - Fixes root causes in `src/core/` or `src/tools/`, compiled with `-DZABOT_WARNINGS_AS_ERRORS=ON`.
   - Adds a deterministic offline regression test in `tests/orchestrator/tst_orchestrator.cpp` or `tests/orchestrator/test_rsi_e2e.py`.

4. **Re-Run & Fitness Comparison**
   - Re-runs the affected scenarios through `tools/self_evolve.py run` and records the `Cycle 1 -> Cycle 2` fitness delta under `docs/benchmarks/`.

## Usage

```bash
# Run the full stress battery with a declared model pool
python3 tools/self_evolve.py run \
  --zabotctl ./build-goals/zabotctl \
  --suite bench/rsi/suite.json \
  --scenarios steps,compression-random,refactor-hard,security,bugs \
  --pool opencode-go/deepseek-v4.1-flash \
  --pool opencode/deepseek-v4.1-flash-free \
  --auto-profile value \
  --out /tmp/zabot-evolve-out

# Offline harness sanity check (also registered in CTest as self_evolve_unit)
python3 -I tools/self_evolve.py self-test
```

Because `tools/self_evolve.py run` prints `fitness=<score>` on stdout, it can also serve directly as `--metric-cmd` for meta-RSI optimization loops targeting Zabot itself.

## Durable offline validation

The harness locks its output directory and atomically replaces the JSON and Markdown reports after
each scenario. Use `run --resume` with the same suite, pool and limits to continue from the JSON
report. The recorded signature covers selected scenarios and execution parameters. Fitness history
contains cumulative scores and independently checked revisions. A partially completed scenario can
run again. Independent checks require bubblewrap, a read-only detached checkout, a fresh network
namespace, the expected ref, unchanged protected paths, successful verification and **all** requested
metric samples. A failed verification, leaked slot or protected edit earns no progress credit.

The offline regression below runs the real goal CLI on a temporary copy of this harness with four
seeded defects. A scripted ACP agent proposes one fix per turn. Protected checks exercise finite
metrics and fitness eligibility. The test kills the runner, simulates 21 days of elapsed time in
a 35-day budget, appends torn records and resumes. It checks commit counts, cost accounting,
the unchanged evaluator and byte-for-byte restoration. This is a deterministic recovery test.
It provides no measurement of real multi-week uptime or autonomous model quality.

```bash
ZABOT_DATA_DIR="$(mktemp -d)" python3 -I tests/goals/test_goal_loop.py --zabotctl build-goals/zabotctl -k harness_weekly
```
