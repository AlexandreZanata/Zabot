Total: 8 runs, 40 agent turns.

## Per scenario

| scenario | runs | goal met | s to goal (median) | iterations (median) | structures that met it | verify rejections | protected reverted | no changes |
|---|---|---|---|---|---|---|---|---|
| pairs@hard | 4 | 0/4 | — | 6 | — | 0 | 0 | 1 |
| primes@hard | 4 | 0/4 | — | 6 | — | 0 | 0 | 2 |

## Per model (all turns)

| profile | model | tier | turns | failure rate | failures by kind | turn p50 s | turn p90 s | 1st event p50 s | tokens in/turn | tokens out/turn | cache read/turn | tool calls/turn | improvements kept |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| ds | DeepSeek V4.1 Flash 1214 (Go) | main | 16 | 42% | cancelled 4, timeout 5 | 90.8 | 225.3 | 1.9 | 10,849 | 5,173 | 549,888 | 13.6 | 5 |
| muse | Muse Ember 1.1 (Go) | main | 24 | 0% | — | 94.1 | 174.1 | 9.3 | 21,597 | 3,898 | 884,751 | 11.2 | 6 |

## All runs

| scenario | structure | instr. | engine | status | goal | s to goal | iterations | best / target | turns ok | turn p50 s | turn p90 s | tokens in | tokens out | protected reverted | verify rejections | wall s | host load avg |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| pairs@hard | solo:ds | v3 | main | limit_reached | no | — | 3 | 0.915 / 0.86 | 1/3 | 55.7 | 55.7 | 67,498 | 13,860 | 0 | 0 | 1,081.4 | 23.4 |
| pairs@hard | solo:ds | v3 | main | limit_reached | no | — | 5 | 0.881 / 0.86 | 3/5 | 66.0 | 138.3 | 39,308 | 17,211 | 0 | 0 | 1,081.8 | 23.6 |
| pairs@hard | solo:muse | v3 | main | limit_reached | no | — | 6 | 0.915 / 0.86 | 6/6 | 90.9 | 138.8 | 146,387 | 16,971 | 0 | 0 | 692.3 | 16.5 |
| pairs@hard | solo:muse | v3 | main | limit_reached | no | — | 6 | 0.895 / 0.86 | 6/6 | 94.1 | 169.5 | 106,368 | 16,311 | 0 | 0 | 696.3 | 16.4 |
| primes@hard | solo:ds | v3 | main | limit_reached | no | — | 5 | 0.8 / 0.78 | 3/5 | 225.3 | 382.9 | 73,399 | 41,091 | 0 | 0 | 1,441.6 | 18.8 |
| primes@hard | solo:ds | v3 | main | limit_reached | no | — | 3 | 1.076 / 0.78 | 0/3 | — | — | 153,401 | 54,485 | 0 | 0 | 1,441.8 | 18.9 |
| primes@hard | solo:muse | v3 | main | limit_reached | no | — | 6 | 0.89 / 0.78 | 6/6 | 70.3 | 121.3 | 129,157 | 31,409 | 0 | 0 | 550.2 | 13.6 |
| primes@hard | solo:muse | v3 | main | limit_reached | no | — | 6 | 0.875 / 0.78 | 6/6 | 60.9 | 111.9 | 136,437 | 28,866 | 0 | 0 | 590.0 | 14.3 |

## Teaching rounds (same scenario and structure, different instructions or engine)

_No scenario/structure pair has two instruction or engine versions yet._

## Resilience and resources

_No resilience runs._

## What to improve in each run

- **pairs@hard · solo:ds · v3 · engine main · `df90b1`** (limit_reached, 1,081.4 s): Goal not met in 3 iterations (best 0.915, target 0.86): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 1 experiment(s) changed nothing: the agent only answered; instruct it to always apply the change to the files. 1 turn(s) still running were cancelled when the run hit its time limit. 1 turn(s) timed out: raise turn_timeout_s or split the task. 1 timed-out turn(s) had their partial work measured instead of discarded.
- **pairs@hard · solo:ds · v3 · engine main · `173903`** (limit_reached, 1,081.8 s): Goal not met in 5 iterations (best 0.881, target 0.86): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 1 turn(s) still running were cancelled when the run hit its time limit. 1 turn(s) timed out: raise turn_timeout_s or split the task. 1 timed-out turn(s) had their partial work measured instead of discarded.
- **pairs@hard · solo:muse · v3 · engine main · `08cc37`** (limit_reached, 692.3 s): Goal not met in 6 iterations (best 0.915, target 0.86): give approach hints in the instructions, use a graph with research/review, or allow more iterations. Many discards (5 vs 1 kept): weak hypotheses; use a structure with a research step or a monitor, and make the history more visible. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified.
- **pairs@hard · solo:muse · v3 · engine main · `31b782`** (limit_reached, 696.3 s): Goal not met in 6 iterations (best 0.895, target 0.86): give approach hints in the instructions, use a graph with research/review, or allow more iterations. Many discards (5 vs 1 kept): weak hypotheses; use a structure with a research step or a monitor, and make the history more visible. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified.
- **primes@hard · solo:ds · v3 · engine main · `3d9db7`** (limit_reached, 1,441.6 s): Goal not met in 5 iterations (best 0.8, target 0.78): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 1 experiment(s) changed nothing: the agent only answered; instruct it to always apply the change to the files. Slow turns (p90 382.9 s): narrow the scope per node or split into more nodes. 1 turn(s) still running were cancelled when the run hit its time limit. 1 turn(s) timed out: raise turn_timeout_s or split the task. 1 timed-out turn(s) had their partial work measured instead of discarded.
- **primes@hard · solo:ds · v3 · engine main · `e7bc6b`** (limit_reached, 1,441.8 s): Goal not met in 3 iterations (best 1.076, target 0.78): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 1 experiment(s) changed nothing: the agent only answered; instruct it to always apply the change to the files. 1 turn(s) still running were cancelled when the run hit its time limit. 2 turn(s) timed out: raise turn_timeout_s or split the task. 2 timed-out turn(s) had their partial work measured instead of discarded.
- **primes@hard · solo:muse · v3 · engine main · `115f3a`** (limit_reached, 550.2 s): Goal not met in 6 iterations (best 0.89, target 0.78): give approach hints in the instructions, use a graph with research/review, or allow more iterations. Many discards (4 vs 2 kept): weak hypotheses; use a structure with a research step or a monitor, and make the history more visible. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified.
- **primes@hard · solo:muse · v3 · engine main · `72e365`** (limit_reached, 590.0 s): Goal not met in 6 iterations (best 0.875, target 0.78): give approach hints in the instructions, use a graph with research/review, or allow more iterations. Many discards (4 vs 2 kept): weak hypotheses; use a structure with a research step or a monitor, and make the history more visible. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified.
