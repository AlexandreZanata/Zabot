---
id: benchmark-adaptive-harness-20270101
title: Adaptive teams and harness reliability
status: current
updated: 2027-01-01
related: [arch-continuous-goals, arch-self-evolution, ADR-0010, ADR-0027]
---

# Adaptive teams and harness reliability

A single author delivered the highest final throughput in three of four matched blocks. Adaptive teams
matched the solo count of accepted changes (22 each) and beat every fixed multi-agent team in every
block. Keep adaptive cooperation opt-in. Prefer a single author for similar short optimization tasks.

## Continuous run

The separate [continuous campaign](campaign.json) ran from 07:51:41 to 19:49:51 on 2027-01-01
(UTC−04:00), for 11 h 58 min 9 s. Its owner shortened the original 24-hour window. Shutdown
started at the requested cutoff of 19:49:48. The interrupted last turn counted as a failed attempt.
The final report, saved state, Git best ref and journal agreed. The supervisor, comparison services
and cutoff timer were disabled after the stop.

| Attempts | Accepted | Discarded | Failed or interrupted | Resumes |
|---:|---:|---:|---:|---:|
| 109 | 47 | 43 | 19 | 7 |

One writing lane rotated between the two Go models. The audit checked all 126 primary ACP turns,
including 109 successful turns, 10 timeouts and 7 cancellations. The agent and monitor turns together
reported 368,942,845 tokens, including 357,166,352 cached reads. These counts include cache activity and cannot determine billed costs.
The comparison trials below have separate usage. Recovery included a service restart and storage
interruptions. A 21-day recovery test used a simulated clock offset and torn journal and result files.
This campaign does not establish weeks of unattended uptime or a full machine reboot.

The baseline index was 100.1415. Search used three paired samples, a minimum gain of three index
points and five confirmation samples. The latest accepted revision (iteration 106) scored 769.4585
in its own window. The highest recorded index was 771.4394 (iteration 94). Each decision uses fresh
paired inputs, so stored indices can fall even after an accepted change.

On nine new common inputs, iteration 106 won six comparisons with a median paired advantage of 0.61%.
Its median index was 747.0256 versus 752.2736 for iteration 94. The median of paired ratios and the
ratio of medians answer different questions. Both experimental revisions passed the 40 contracts and
the isolated harness self-test. The shipping code has its own separate measurement below.

## Matched trials

Each of four blocks ran an adaptive team and four fixed controls for 25 minutes each. The designated
author was DeepSeek V4.1 Flash in blocks 1 and 3 and Muse Ember 1.1 in blocks 2 and 4. Both profiles used
OpenCode Go over native ACP. The fixed controls rotated order. The adaptive and solo runs started within
four seconds of each other in each block. They shared host and provider capacity with other work.
Their isolated copies started from the same reliable harness. A separate evaluator checked the resulting
revisions on five common held-out inputs per block.

| Team | Block 1 | Block 2 | Block 3 | Block 4 | Accepted | OK turns | Model unavailable | Cancelled |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 420.47 | 396.09 | 458.36 | 424.33 | 22 | 27 | 0 | 4 |
| 3 | 380.40 | 289.47 | 321.78 | 99.98 | 10 | 55 | 4 | 2 |
| 5 | 341.17 | 99.84 | 101.63 | 100.58 | 2 | 61 | 14 | 1 |
| 10 | 364.86 | 327.23 | 344.13 | 343.02 | 11 | 169 | 4 | 6 |
| Adaptive | 433.99 | 343.94 | 390.64 | 393.85 | 22 | 48 | 1 | 4 |

Block columns show median CPU throughput indices. A value near 100 means the harness runs at about
the speed of the initial reliable version. Accepted changes are counted per independent run. They may
overlap across runs.

| Fixed control | Adaptive throughput delta | Wins by ≥3% | First improvement delta (paired blocks) | ACP token ratio (fully metered blocks) |
|---|---:|---:|---:|---:|
| 1 | −10.77% | 1/4 | +188.27 s (4) | 0.67× (3) |
| 3 | +19.88% | 4/4 | +99.60 s (3) | 0.80× (2) |
| 5 | +264.16% | 4/4 | −604.56 s (1) | unavailable (0) |
| 10 | +12.76% | 4/4 | −200.40 s (4) | unavailable (0) |

Throughput uses the median of five paired ratios in each block and then the median across blocks.
Time deltas subtract the control time from adaptive time and require a gain in both runs.
Token ratios include reported cache usage and exclude pairs with any unmetered turns.
The 3% win threshold is descriptive. Four independent blocks offer limited evidence.

The adaptive scheduler selected three agents for 7 of 25 recorded cycles and one agent for 18.
The author reported using analysis in seven cycles and review in two. Unanimous approval saved
three integration turns. These attributions are self-reports. The five- and ten-agent adaptive
paths have fake-ACP coverage only. The fixed arms exercised those team sizes with real agents.

Four interrupted fixed runs were excluded and repeated after storage pressure disrupted the schedule.
Two reached their time limit after a restart. All four remain marked ineligible in the data.
Muse configuration refusals happened before prompting and were counted as failures. They affected
the five-agent arm particularly heavily. Three of its four eligible windows produced no improvements.
The large difference against five agents cannot be attributed to cooperation alone.

### Replay the comparison

From the repository root, use the filtered [adaptive](adaptive.json) and [control](controls.json) bundles.

```sh
out=docs/benchmarks/2027-01-01-adaptive-harness
python3 -I bench/goals/compare_adaptive.py "$out/adaptive.json" "$out/controls.json"
```

The start and deadline fields are milliseconds relative to the earliest trial start. Input identifiers
digest the ordered five-input lists, checked for exact equality before export. The bundles omit
prompts, model responses, credentials, checkout paths and internal run identifiers.

## What ships

The reliability exercise went from **1/40** to **40/40** targeted contracts. The reviewed
[reference](https://github.com/AlexandreZanata/Zabot/commit/3c043ac94fe65d28b33f96f9a14e5c278630ad4b)
serves as the performance baseline. The integrated implementation keeps one streaming path for telemetry,
avoids work after sample limits are reached, indexes first-seen scenario IDs, and validates independent
measurements before awarding credit. It keeps atomic report replacement and redacts common credential
patterns. Experimental shortcuts that duplicated validators or depended on private Python APIs stayed
in the isolated research repository.

A differential check of 1,800 mutated inputs matched the reliable reference in 1,798 cases.
Two intentionally stricter decisions withheld credit for a missing success flag and an ambiguous
direction when the baseline equaled the target. Both have dedicated regression cases in
[the offline contracts](../../../tests/goals/test_harness_contracts.py).

### CPU throughput of the integrated implementation

The [replay script](../../../bench/goals/harness_throughput.py) uses 800–1,399 synthetic records
per input. It checks equal outputs on these workloads and alternates six batches for each implementation.
For each function, the speed ratio divides median reference CPU time by median candidate CPU time.
The index is 100 times the geometric mean of all six ratios for one input.

| Function | Median speed ratio |
|---|---:|
| Telemetry aggregation | 2.69× |
| Evidence scoring | 3.86× |
| Markdown rendering | 5.56× |
| Anomaly classification | 3.41× |
| Pool aggregation | 1.68× |
| Anomaly summaries | 3.23× |

Across [nine deterministic inputs](throughput.json) on CPython 3.12.3, the median index was **318.91**
(range 315.50–325.38). This measures local CPU work. It does not predict end-to-end agent latency,
application responsiveness or provider cost. Follow the [replay instructions](../../../bench/goals/README.md#offline-reporting-throughput)
to measure another host.
