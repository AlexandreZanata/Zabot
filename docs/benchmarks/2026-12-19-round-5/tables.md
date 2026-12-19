Total: 4 runs, 27 agent turns.

## Per scenario

| scenario | runs | goal met | s to goal (median) | iterations (median) | structures that met it | verify rejections | protected reverted | no changes |
|---|---|---|---|---|---|---|---|---|
| compression-random@hard | 4 | 0/4 | — | 8 | — | 1 | 0 | 0 |

## Per model (all turns)

| profile | model | tier | turns | failure rate | failures by kind | turn p50 s | turn p90 s | 1st event p50 s | tokens in/turn | tokens out/turn | cache read/turn | tool calls/turn | improvements kept |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| ds | DeepSeek V4.1 Flash 1214 (Go) | main | 11 | 20% | cancelled 1, timeout 2 | 113.7 | 236.1 | 2.2 | 17,748 | 5,651 | 1,848,352 | 14.4 | 3 |
| muse | Muse Ember 1.1 (Go) | main | 16 | 6% | timeout 1 | 80.7 | 398.9 | 11.9 | 26,279 | 5,350 | 1,902,541 | 15.3 | 10 |

## All runs

| scenario | structure | instr. | engine | status | goal | s to goal | iterations | best / target | turns ok | turn p50 s | turn p90 s | tokens in | tokens out | protected reverted | verify rejections | wall s | host load avg |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| compression-random@hard | solo:ds | v1 | paired | limit_reached | no | — | 8 | 7.998 / 9 | 8/8 | 113.7 | 236.1 | 141,990 | 45,209 | 0 | 0 | 1,340.4 | 1.9 |
| compression-random@hard | solo:ds | v1 | paired | limit_reached | no | — | 3 | 8.166 / 9 | 0/3 | — | — | 378,647 | 45,822 | 0 | 0 | 1,801.3 | 2.1 |
| compression-random@hard | solo:muse | v1 | paired | limit_reached | no | — | 8 | 8.842 / 9 | 8/8 | 100.4 | 123.5 | 222,772 | 40,689 | 0 | 0 | 1,159.6 | 1.8 |
| compression-random@hard | solo:muse | v1 | paired | limit_reached | no | — | 8 | 8.415 / 9 | 7/8 | 70.5 | 147.7 | 240,351 | 60,185 | 0 | 1 | 1,694.6 | 2.0 |

## Teaching rounds (same scenario and structure, different instructions or engine)

_No scenario/structure pair has two instruction or engine versions yet._

## Resilience and resources

_No resilience runs._

## What to improve in each run

- **compression-random@hard · solo:ds · v1 · engine paired · `ae591e`** (limit_reached, 1,340.4 s): Goal not met in 8 iterations (best 7.998, target 9): give approach hints in the instructions, use a graph with research/review, or allow more iterations. Slow turns (p90 236.1 s): narrow the scope per node or split into more nodes. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified.
- **compression-random@hard · solo:ds · v1 · engine paired · `d38af1`** (limit_reached, 1,801.3 s): Goal not met in 3 iterations (best 8.166, target 9): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 1 turn(s) still running were cancelled when the run hit its time limit. 2 turn(s) timed out: raise turn_timeout_s or split the task. 2 timed-out turn(s) had their partial work measured instead of discarded.
- **compression-random@hard · solo:muse · v1 · engine paired · `88c688`** (limit_reached, 1,159.6 s): Goal not met in 8 iterations (best 8.842, target 9): give approach hints in the instructions, use a graph with research/review, or allow more iterations.
- **compression-random@hard · solo:muse · v1 · engine paired · `3933ee`** (limit_reached, 1,694.6 s): Goal not met in 8 iterations (best 8.415, target 9): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 1 candidate(s) improved the metric but failed verification: state the rule in the instructions and ask the agent to run the checks before finishing. 1 turn(s) timed out: raise turn_timeout_s or split the task. 1 timed-out turn(s) had their partial work measured instead of discarded. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified.
