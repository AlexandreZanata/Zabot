Total: 4 runs, 27 agent turns.

## Per scenario

| scenario | runs | goal met | s to goal (median) | iterations (median) | structures that met it | verify rejections | protected reverted | no changes |
|---|---|---|---|---|---|---|---|---|
| compression-random@hard | 4 | 0/4 | — | 8 | — | 0 | 0 | 2 |

## Per model (all turns)

| profile | model | tier | turns | failure rate | failures by kind | turn p50 s | turn p90 s | 1st event p50 s | tokens in/turn | tokens out/turn | cache read/turn | tool calls/turn | improvements kept |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| ds | DeepSeek V4.1 Flash 1214 (Go) | main | 11 | 20% | cancelled 1, timeout 2 | 72.2 | 108.0 | 17.5 | 20,274 | 3,888 | 1,455,531 | 17.5 | 6 |
| muse | Muse Ember 1.1 (Go) | main | 16 | 0% | cancelled 1 | 90.1 | 276.1 | 8.4 | 19,626 | 4,213 | 1,091,353 | 11.7 | 10 |

## All runs

| scenario | structure | instr. | engine | status | goal | s to goal | iterations | best / target | turns ok | turn p50 s | turn p90 s | tokens in | tokens out | protected reverted | verify rejections | wall s | host load avg |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| compression-random@hard | solo:ds | v1 | repair | limit_reached | no | — | 8 | 8.233 / 9 | 8/8 | 72.2 | 108.0 | 162,194 | 31,104 | 0 | 0 | 969.1 | 21.8 |
| compression-random@hard | solo:ds | v1 | repair | limit_reached | no | — | 3 | 8.709 / 9 | 0/3 | — | — | 230,298 | 41,232 | 0 | 0 | 1,802.3 | 31.6 |
| compression-random@hard | solo:muse | v1 | repair | limit_reached | no | — | 8 | 7.894 / 9 | 8/8 | 80.9 | 101.0 | 159,869 | 28,830 | 0 | 0 | 1,286.2 | 25.3 |
| compression-random@hard | solo:muse | v1 | repair | limit_reached | no | — | 8 | 8.825 / 9 | 7/8 | 144.6 | 262.2 | 134,525 | 34,373 | 0 | 0 | 1,802.0 | 31.6 |

## Teaching rounds (same scenario and structure, different instructions or engine)

_No scenario/structure pair has two instruction or engine versions yet._

## Resilience and resources

_No resilience runs._

## What to improve in each run

- **compression-random@hard · solo:ds · v1 · engine repair · `f8c881`** (limit_reached, 969.1 s): Goal not met in 8 iterations (best 8.233, target 9): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 1 experiment(s) changed nothing: the agent only answered, or tried an idea and restored the code itself; read its summary, and instruct it to leave its best change in the files. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified.
- **compression-random@hard · solo:ds · v1 · engine repair · `c17cf3`** (limit_reached, 1,802.3 s): Goal not met in 3 iterations (best 8.709, target 9): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 1 experiment(s) changed nothing: the agent only answered, or tried an idea and restored the code itself; read its summary, and instruct it to leave its best change in the files. 1 turn(s) still running were cancelled when the run hit its time limit. 2 turn(s) timed out: raise turn_timeout_s or split the task. 2 timed-out turn(s) had their partial work measured instead of discarded.
- **compression-random@hard · solo:muse · v1 · engine repair · `452100`** (limit_reached, 1,286.2 s): Goal not met in 8 iterations (best 7.894, target 9): give approach hints in the instructions, use a graph with research/review, or allow more iterations.
- **compression-random@hard · solo:muse · v1 · engine repair · `fd681e`** (limit_reached, 1,802.0 s): Goal not met in 8 iterations (best 8.825, target 9): give approach hints in the instructions, use a graph with research/review, or allow more iterations. Slow turns (p90 262.2 s): narrow the scope per node or split into more nodes. 1 turn(s) still running were cancelled when the run hit its time limit.
