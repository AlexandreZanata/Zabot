Total: 4 runs, 26 agent turns.

## Per scenario

| scenario | runs | goal met | s to goal (median) | iterations (median) | structures that met it | verify rejections | protected reverted | no changes |
|---|---|---|---|---|---|---|---|---|
| compression-random@hard | 4 | 0/4 | — | 8 | — | 0 | 0 | 1 |

## Per model (all turns)

| profile | model | tier | turns | failure rate | failures by kind | turn p50 s | turn p90 s | 1st event p50 s | tokens in/turn | tokens out/turn | cache read/turn | tool calls/turn | improvements kept |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| ds | DeepSeek V4.1 Flash 1214 (Go) | main | 10 | 38% | cancelled 2, timeout 3 | 192.1 | 458.8 | 2.6 | 32,007 | 5,553 | 697,036 | 11 | 3 |
| muse | Muse Ember 1.1 (Go) | main | 16 | 0% | — | 89.7 | 336.5 | 15.4 | 25,532 | 5,176 | 1,701,075 | 13.6 | 6 |

## All runs

| scenario | structure | instr. | engine | status | goal | s to goal | iterations | best / target | turns ok | turn p50 s | turn p90 s | tokens in | tokens out | protected reverted | verify rejections | wall s | host load avg |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| compression-random@hard | solo:ds | v1 | paired | limit_reached | no | — | 6 | 8.793 / 9.5 | 4/6 | 192.1 | 435.3 | 156,902 | 38,032 | 0 | 0 | 1,800.5 | 34.4 |
| compression-random@hard | solo:ds | v1 | paired | limit_reached | no | — | 4 | 8.395 / 9.5 | 1/4 | 458.8 | 458.8 | 275,795 | 32,700 | 0 | 0 | 1,801.0 | 34.4 |
| compression-random@hard | solo:muse | v1 | paired | limit_reached | no | — | 8 | 8.329 / 9.5 | 8/8 | 76.0 | 89.7 | 184,220 | 37,055 | 0 | 0 | 980.1 | 31.5 |
| compression-random@hard | solo:muse | v1 | paired | limit_reached | no | — | 8 | 8.465 / 9.5 | 8/8 | 143.4 | 176.8 | 224,303 | 45,765 | 0 | 0 | 1,731.8 | 34.5 |

## Teaching rounds (same scenario and structure, different instructions or engine)

_No scenario/structure pair has two instruction or engine versions yet._

## Resilience and resources

_No resilience runs._

## What to improve in each run

- **compression-random@hard · solo:ds · v1 · engine paired · `92cb95`** (limit_reached, 1,800.5 s): Goal not met in 6 iterations (best 8.793, target 9.5): give approach hints in the instructions, use a graph with research/review, or allow more iterations. Slow turns (p90 435.3 s): narrow the scope per node or split into more nodes. 1 turn(s) still running were cancelled when the run hit its time limit. 1 turn(s) timed out: raise turn_timeout_s or split the task. 1 timed-out turn(s) had their partial work measured instead of discarded.
- **compression-random@hard · solo:ds · v1 · engine paired · `a49fbe`** (limit_reached, 1,801.0 s): Goal not met in 4 iterations (best 8.395, target 9.5): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 1 experiment(s) changed nothing: the agent only answered; instruct it to always apply the change to the files. Slow turns (p90 458.8 s): narrow the scope per node or split into more nodes. 1 turn(s) still running were cancelled when the run hit its time limit. 2 turn(s) timed out: raise turn_timeout_s or split the task. 2 timed-out turn(s) had their partial work measured instead of discarded.
- **compression-random@hard · solo:muse · v1 · engine paired · `8f108f`** (limit_reached, 980.1 s): Goal not met in 8 iterations (best 8.329, target 9.5): give approach hints in the instructions, use a graph with research/review, or allow more iterations. Many discards (6 vs 2 kept): weak hypotheses; use a structure with a research step or a monitor, and make the history more visible. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified.
- **compression-random@hard · solo:muse · v1 · engine paired · `ec6fa5`** (limit_reached, 1,731.8 s): Goal not met in 8 iterations (best 8.465, target 9.5): give approach hints in the instructions, use a graph with research/review, or allow more iterations. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified.
