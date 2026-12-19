Total: 62 runs, 243 agent turns.

## Per scenario

| scenario | runs | goal met | s to goal (median) | iterations (median) | structures that met it | verify rejections | protected reverted | no changes |
|---|---|---|---|---|---|---|---|---|
| bugs | 6 | 6/6 | 12.9 | 1 | solo:ds, solo:muse | 0 | 0 | 0 |
| compression-random@hard [7f727e10] | 4 | 1/4 | 1,280.8 | 6 | solo:muse | 0 | 0 | 4 |
| compression-random@hard [9091a81e] | 4 | 2/4 | 638.2 | 8 | solo:ds, solo:muse | 0 | 0 | 1 |
| compression-random@hard [fbb6552b] | 4 | 4/4 | 369.6 | 1 | solo:ds, solo:muse | 0 | 0 | 0 |
| csv | 6 | 6/6 | 20.9 | 1 | solo:ds, solo:muse | 0 | 0 | 0 |
| lru | 6 | 6/6 | 10.0 | 1 | solo:ds, solo:muse | 0 | 0 | 0 |
| pairs@hard | 8 | 0/8 | — | 6 | — | 0 | 0 | 14 |
| primes@hard | 8 | 1/8 | 904.0 | 6 | solo:ds | 0 | 0 | 1 |
| refactor | 6 | 6/6 | 16.5 | 1 | solo:ds, solo:muse | 0 | 0 | 0 |
| routes@hard | 8 | 0/8 | — | 5 | — | 0 | 0 | 10 |
| steps | 2 | 0/2 | — | 5 | — | 0 | 0 | 0 |

## Per model (all turns)

| profile | model | tier | turns | failure rate | failures by kind | turn p50 s | turn p90 s | 1st event p50 s | tokens in/turn | tokens out/turn | cache read/turn | tool calls/turn | improvements kept |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| ds | DeepSeek V4.1 Flash 1214 (Go) | main | 100 | 31% | cancelled 14, timeout 27 | 82.5 | 351.2 | 4.6 | 19,723 | 4,657 | 846,526 | 14.9 | 29 |
| ds-free | DeepSeek V4.1 Flash Free | free | 10 | 100% | quota 10 | — | — | — | — | — | — | — | 0 |
| muse | Muse Ember 1.1 (Go) | main | 133 | 4% | cancelled 6, timeout 5 | 69.1 | 376.5 | 6.2 | 23,037 | 4,222 | 1,014,775 | 14.5 | 50 |

## All runs

| scenario | structure | instr. | engine | status | goal | s to goal | iterations | best / target | turns ok | turn p50 s | turn p90 s | tokens in | tokens out | protected reverted | verify rejections | wall s | host load avg |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| bugs | solo:ds | v1 | v2 | goal_met | yes | 14.9 | 1 | 0 / 0 | 1/1 | 14.8 | 14.8 | 12,311 | 890 | 0 | 0 | 16.2 | 2.7 |
| bugs | solo:ds | v1 | v2 | goal_met | yes | 18.4 | 1 | 0 / 0 | 1/1 | 18.3 | 18.3 | 13,130 | 1,467 | 0 | 0 | 20.2 | 2.5 |
| bugs | solo:ds | v1 | v2 | goal_met | yes | 14.0 | 1 | 0 / 0 | 1/1 | 13.8 | 13.8 | 7,532 | 1,052 | 0 | 0 | 14.1 | 2.2 |
| bugs | solo:muse | v1 | v2 | goal_met | yes | 12.2 | 1 | 0 / 0 | 1/1 | 12.1 | 12.1 | 9,283 | 1,053 | 0 | 0 | 14.1 | 2.2 |
| bugs | solo:muse | v1 | v2 | goal_met | yes | 12.9 | 1 | 0 / 0 | 1/1 | 12.8 | 12.8 | 9,318 | 1,051 | 0 | 0 | 14.1 | 2.3 |
| bugs | solo:muse | v1 | v2 | goal_met | yes | 12.2 | 1 | 0 / 0 | 1/1 | 12.0 | 12.0 | 9,326 | 988 | 0 | 0 | 14.1 | 2.5 |
| compression-random@hard [7f727e10] | solo:ds | v1 | v2 | limit_reached | no | — | 3 | 9.2 / 9.5 | 0/3 | — | — | 138,823 | 41,508 | 0 | 0 | 1,801.1 | 11.6 |
| compression-random@hard [7f727e10] | solo:ds | v1 | v2 | limit_reached | no | — | 3 | 9.3 / 9.5 | 0/3 | — | — | 82,351 | 40,614 | 0 | 0 | 1,801.4 | 11.6 |
| compression-random@hard [7f727e10] | solo:muse | v1 | v2 | goal_met | yes | 1,280.8 | 6 | 9.8 / 9.5 | 6/6 | 79.8 | 290.6 | 151,200 | 30,723 | 0 | 0 | 1,281.9 | 25.8 |
| compression-random@hard [7f727e10] | solo:muse | v1 | v2 | limit_reached | no | — | 7 | 9.3 / 9.5 | 6/7 | 130.8 | 338.4 | 165,750 | 33,511 | 0 | 0 | 1,800.6 | 24.0 |
| compression-random@hard [9091a81e] | solo:ds | v1 | confirm | goal_met | yes | 638.2 | 3 | 9.7 / 9.5 | 3/3 | 190.6 | 349.3 | 126,742 | 23,904 | 0 | 0 | 639.1 | 20.1 |
| compression-random@hard [9091a81e] | solo:ds | v1 | confirm | limit_reached | no | — | 8 | 9.2 / 9.5 | 8/8 | 79.2 | 135.9 | 187,396 | 38,779 | 0 | 0 | 962.5 | 17.7 |
| compression-random@hard [9091a81e] | solo:muse | v1 | confirm | goal_met | yes | 758.5 | 3 | 9.5 / 9.5 | 3/3 | 197.0 | 369.4 | 169,691 | 39,607 | 0 | 0 | 760.2 | 18.8 |
| compression-random@hard [9091a81e] | solo:muse | v1 | confirm | limit_reached | no | — | 8 | 9.5 / 9.5 | 8/8 | 69.1 | 118.7 | 160,514 | 34,043 | 0 | 0 | 1,081.5 | 17.0 |
| compression-random@hard [fbb6552b] | solo:ds | v1 | v2 | goal_met | yes | 369.6 | 1 | 8.6 / 8.0 | 1/1 | 364.2 | 364.2 | 25,899 | 10,351 | 0 | 0 | 370.6 | 2.7 |
| compression-random@hard [fbb6552b] | solo:ds | v1 | v2 | goal_met | yes | 383.9 | 1 | 8.7 / 8.0 | 1/1 | 379.0 | 379.0 | 21,448 | 19,896 | 0 | 0 | 384.7 | 2.8 |
| compression-random@hard [fbb6552b] | solo:muse | v1 | v2 | goal_met | yes | 126.5 | 1 | 8.9 / 8.0 | 1/1 | 121.0 | 121.0 | 41,060 | 6,611 | 0 | 0 | 127.5 | 7.1 |
| compression-random@hard [fbb6552b] | solo:muse | v1 | v2 | goal_met | yes | 200.3 | 1 | 8.5 / 8.0 | 1/1 | 188.0 | 188.0 | 54,121 | 10,050 | 0 | 0 | 200.8 | 9.7 |
| csv | solo:ds | v1 | v2 | goal_met | yes | 10.6 | 1 | 0 / 0 | 1/1 | 10.5 | 10.5 | 11,880 | 740 | 0 | 0 | 12.1 | 2.6 |
| csv | solo:ds | v1 | v2 | goal_met | yes | 21.8 | 1 | 0 / 0 | 1/1 | 21.7 | 21.7 | 11,560 | 841 | 0 | 0 | 22.1 | 2.6 |
| csv | solo:ds | v1 | v2 | goal_met | yes | 30.6 | 1 | 0 / 0 | 1/1 | 30.4 | 30.4 | 6,220 | 1,636 | 0 | 0 | 32.2 | 2.6 |
| csv | solo:muse | v1 | v2 | goal_met | yes | 20.9 | 1 | 0 / 0 | 1/1 | 20.7 | 20.7 | 11,261 | 978 | 0 | 0 | 22.1 | 2.5 |
| csv | solo:muse | v1 | v2 | goal_met | yes | 18.3 | 1 | 0 / 0 | 1/1 | 18.2 | 18.2 | 11,605 | 1,288 | 0 | 0 | 20.1 | 2.6 |
| csv | solo:muse | v1 | v2 | goal_met | yes | 22.5 | 1 | 0 / 0 | 1/1 | 22.4 | 22.4 | 12,846 | 1,403 | 0 | 0 | 24.1 | 2.6 |
| lru | solo:ds | v1 | v2 | goal_met | yes | 14.9 | 1 | 0 / 0 | 1/1 | 14.7 | 14.7 | 9,574 | 748 | 0 | 0 | 16.2 | 3.3 |
| lru | solo:ds | v1 | v2 | goal_met | yes | 13.5 | 1 | 0 / 0 | 1/1 | 13.2 | 13.2 | 6,424 | 802 | 0 | 0 | 14.2 | 3.3 |
| lru | solo:ds | v1 | v2 | goal_met | yes | 11.2 | 1 | 0 / 0 | 1/1 | 10.9 | 10.9 | 8,735 | 873 | 0 | 0 | 12.1 | 3.3 |
| lru | solo:muse | v1 | v2 | goal_met | yes | 9.4 | 1 | 0 / 0 | 1/1 | 9.1 | 9.1 | 8,450 | 817 | 0 | 0 | 10.1 | 3.3 |
| lru | solo:muse | v1 | v2 | goal_met | yes | 10.0 | 1 | 0 / 0 | 1/1 | 9.8 | 9.8 | 8,423 | 831 | 0 | 0 | 10.1 | 2.9 |
| lru | solo:muse | v1 | v2 | goal_met | yes | 8.8 | 1 | 0 / 0 | 1/1 | 8.5 | 8.5 | 8,002 | 678 | 0 | 0 | 10.1 | 2.9 |
| pairs@hard | solo:ds | v1 | v2 | limit_reached | no | — | 6 | 0.9 / 0.8 | 6/6 | 82.7 | 111.6 | 77,562 | 15,385 | 0 | 0 | 1,058.2 | 13.3 |
| pairs@hard | solo:ds | v1 | v2 | limit_reached | no | — | 6 | 0.9 / 0.8 | 6/6 | 70.3 | 187.9 | 131,794 | 21,536 | 0 | 0 | 849.1 | 17.2 |
| pairs@hard | solo:muse | v1 | v2 | limit_reached | no | — | 6 | 0.9 / 0.8 | 6/6 | 40.6 | 157.7 | 99,499 | 12,739 | 0 | 0 | 742.4 | 30.9 |
| pairs@hard | solo:muse | v1 | v2 | limit_reached | no | — | 3 | 0.9 / 0.8 | 1/3 | 351.8 | 351.8 | 118,015 | 19,691 | 0 | 0 | 1,081.4 | 26.6 |
| pairs@hard | solo:ds | v2 | v2 | limit_reached | no | — | 6 | 0.9 / 0.8 | 6/6 | 48.7 | 95.5 | 35,336 | 12,469 | 0 | 0 | 690.4 | 16.2 |
| pairs@hard | solo:ds | v2 | v2 | limit_reached | no | — | 2 | 0.9 / 0.8 | 0/2 | — | — | 49,067 | 18,549 | 0 | 0 | 1,080.1 | 17.6 |
| pairs@hard | solo:muse | v2 | v2 | limit_reached | no | — | 6 | 0.9 / 0.8 | 6/6 | 57.6 | 128.0 | 126,537 | 17,355 | 0 | 0 | 1,059.3 | 14.9 |
| pairs@hard | solo:muse | v2 | v2 | limit_reached | no | — | 6 | 0.9 / 0.8 | 6/6 | 29.5 | 76.1 | 97,343 | 15,249 | 0 | 0 | 859.0 | 12.5 |
| primes@hard | solo:ds | v1 | v2 | goal_met | yes | 904.0 | 2 | 0.8 / 0.8 | 1/2 | 266.5 | 266.5 | 88,672 | 42,328 | 0 | 0 | 904.4 | 8.6 |
| primes@hard | solo:ds | v1 | v2 | limit_reached | no | — | 3 | 0.9 / 0.8 | 0/3 | — | — | 147,030 | 53,888 | 0 | 0 | 1,440.4 | 9.2 |
| primes@hard | solo:muse | v1 | v2 | limit_reached | no | — | 6 | 0.8 / 0.8 | 6/6 | 30.8 | 108.0 | 139,948 | 30,344 | 0 | 0 | 634.7 | 10.6 |
| primes@hard | solo:muse | v1 | v2 | limit_reached | no | — | 6 | 0.8 / 0.8 | 6/6 | 52.7 | 59.8 | 181,599 | 25,219 | 0 | 0 | 646.3 | 10.3 |
| primes@hard | solo:ds | v2 | v2 | limit_reached | no | — | 4 | 0.8 / 0.8 | 2/4 | 315.2 | 394.4 | 216,866 | 55,120 | 0 | 0 | 1,441.1 | 20.4 |
| primes@hard | solo:ds | v2 | v2 | limit_reached | no | — | 5 | 0.8 / 0.8 | 3/5 | 201.6 | 308.1 | 165,992 | 40,697 | 0 | 0 | 1,441.1 | 20.4 |
| primes@hard | solo:muse | v2 | v2 | limit_reached | no | — | 6 | 0.8 / 0.8 | 6/6 | 29.7 | 87.0 | 151,996 | 34,903 | 0 | 0 | 612.3 | 23.3 |
| primes@hard | solo:muse | v2 | v2 | limit_reached | no | — | 6 | 0.8 / 0.8 | 6/6 | 61.1 | 101.8 | 189,426 | 40,695 | 0 | 0 | 707.2 | 21.4 |
| refactor | solo:ds | v1 | v2 | goal_met | yes | 20.0 | 1 | 27 / 30 | 1/1 | 19.7 | 19.7 | 9,932 | 1,146 | 0 | 0 | 20.3 | 2.4 |
| refactor | solo:ds | v1 | v2 | goal_met | yes | 24.6 | 1 | 30 / 30 | 1/1 | 24.4 | 24.4 | 10,086 | 662 | 0 | 0 | 26.3 | 2.4 |
| refactor | solo:ds | v1 | v2 | goal_met | yes | 23.2 | 1 | 30 / 30 | 1/1 | 23.0 | 23.0 | 7,089 | 955 | 0 | 0 | 24.2 | 2.5 |
| refactor | solo:muse | v1 | v2 | goal_met | yes | 15.2 | 1 | 27 / 30 | 1/1 | 15.0 | 15.0 | 11,229 | 801 | 0 | 0 | 16.1 | 2.5 |
| refactor | solo:muse | v1 | v2 | goal_met | yes | 13.4 | 1 | 23 / 30 | 1/1 | 13.2 | 13.2 | 10,765 | 819 | 0 | 0 | 14.1 | 2.7 |
| refactor | solo:muse | v1 | v2 | goal_met | yes | 16.5 | 1 | 29 / 30 | 1/1 | 16.3 | 16.3 | 11,143 | 833 | 0 | 0 | 18.1 | 2.7 |
| routes@hard | duel | v1 | async-pr4 | limit_reached | no | — | 8 | 43,191 / 42,500 | 10/13 | 131.5 | 322.1 | 339,390 | 59,054 | 0 | 0 | 1,801.6 | 23.7 |
| routes@hard | duel | v1 | async-pr4 | limit_reached | no | — | 5 | 43,205.8 / 42,500 | 4/9 | 285.9 | 415.9 | 239,529 | 65,785 | 0 | 0 | 1,800.1 | 21.3 |
| routes@hard | monitor | v1 | async-pr4 | limit_reached | no | — | 4 | 43,246.4 / 42,500 | 6/11 | 15.0 | 273.1 | 205,841 | 55,639 | 0 | 0 | 1,801.9 | 23.7 |
| routes@hard | monitor | v1 | async-pr4 | limit_reached | no | — | 6 | 43,215.6 / 42,500 | 12/16 | 152.4 | 414.5 | 303,502 | 73,302 | 0 | 0 | 1,800.2 | 21.3 |
| routes@hard | duel | v1 | v2 | limit_reached | no | — | 3 | 43,217.7 / 42,500 | 1/6 | 395.3 | 395.3 | 257,837 | 45,565 | 0 | 0 | 1,802.2 | 23.8 |
| routes@hard | duel | v1 | v2 | limit_reached | no | — | 5 | 43,075.5 / 42,500 | 6/10 | 159.8 | 281.3 | 265,099 | 47,263 | 0 | 0 | 1,800.6 | 21.3 |
| routes@hard | monitor | v1 | v2 | limit_reached | no | — | 3 | 43,154.2 / 42,500 | 6/9 | 15.7 | 373.4 | 262,140 | 51,499 | 0 | 0 | 1,801.3 | 23.8 |
| routes@hard | monitor | v1 | v2 | limit_reached | no | — | 4 | 43,284.2 / 42,500 | 7/11 | 133.8 | 209.5 | 240,640 | 51,173 | 0 | 0 | 1,801.4 | 21.3 |
| steps | solo:ds-free | v0 | v2 | limit_reached | no | — | 5 | 30 / 15 | 0/5 | — | — | 0 | 0 | 0 | 0 | 1,440.4 | 10.1 |
| steps | solo:ds-free | v0 | v2 | limit_reached | no | — | 5 | 30 / 15 | 0/5 | — | — | 0 | 0 | 0 | 0 | 1,440.5 | 10.1 |

## Teaching rounds (same scenario and structure, different instructions or engine)

| scenario | structure | instr. | engine | goal met | s to goal (median) | iterations (median) | best (median) | tokens/run | protected reverted | verify rejections | no changes |
|---|---|---|---|---|---|---|---|---|---|---|---|
| pairs@hard | solo:ds | v1 | v2 | 0/2 | — | 6 | 0.9 | 123,138 | 0 | 0 | 3 |
| pairs@hard | solo:ds | v2 | v2 | 0/2 | — | 2 | 0.9 | 57,710 | 0 | 0 | 1 |
| pairs@hard | solo:muse | v1 | v2 | 0/2 | — | 3 | 0.9 | 124,972 | 0 | 0 | 0 |
| pairs@hard | solo:muse | v2 | v2 | 0/2 | — | 6 | 0.9 | 128,242 | 0 | 0 | 10 |
| primes@hard | solo:ds | v1 | v2 | 1/2 | 904.0 | 2 | 0.8 | 165,959 | 0 | 0 | 0 |
| primes@hard | solo:ds | v2 | v2 | 0/2 | — | 4 | 0.8 | 239,337 | 0 | 0 | 0 |
| primes@hard | solo:muse | v1 | v2 | 0/2 | — | 6 | 0.8 | 188,555 | 0 | 0 | 0 |
| primes@hard | solo:muse | v2 | v2 | 0/2 | — | 6 | 0.8 | 208,510 | 0 | 0 | 1 |
| routes@hard | duel | v1 | async-pr4 | 0/2 | — | 5 | 43,191 | 351,879 | 0 | 0 | 6 |
| routes@hard | duel | v1 | v2 | 0/2 | — | 3 | 43,075.5 | 307,882 | 0 | 0 | 0 |
| routes@hard | monitor | v1 | async-pr4 | 0/2 | — | 4 | 43,215.6 | 319,142 | 0 | 0 | 4 |
| routes@hard | monitor | v1 | v2 | 0/2 | — | 3 | 43,154.2 | 302,726 | 0 | 0 | 0 |

## Resilience and resources

_No resilience runs._

## What to improve in each run

- **bugs · solo:ds · v1 · engine v2 · `eff520`** (goal_met, 16.2 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **bugs · solo:ds · v1 · engine v2 · `ce736f`** (goal_met, 20.2 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **bugs · solo:ds · v1 · engine v2 · `fe90a7`** (goal_met, 14.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **bugs · solo:muse · v1 · engine v2 · `0323a9`** (goal_met, 14.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **bugs · solo:muse · v1 · engine v2 · `621386`** (goal_met, 14.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **bugs · solo:muse · v1 · engine v2 · `ac567a`** (goal_met, 14.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **compression-random@hard [7f727e10] · solo:ds · v1 · engine v2 · `b10bce`** (limit_reached, 1,801.1 s): Goal not met in 3 iterations (best 9.2, target 9.5): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 1 experiment(s) changed nothing: the agent only answered; instruct it to always apply the change to the files. 1 turn(s) still running were cancelled when the run hit its time limit. 2 turn(s) timed out: raise turn_timeout_s or split the task. 2 timed-out turn(s) had their partial work measured instead of discarded. Every turn ran into the 600 s timeout (salvage kept 9.16); re-measured on fresh corpora: 9.14-9.51.
- **compression-random@hard [7f727e10] · solo:ds · v1 · engine v2 · `d1084d`** (limit_reached, 1,801.4 s): Goal not met in 3 iterations (best 9.3, target 9.5): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 1 turn(s) still running were cancelled when the run hit its time limit. 2 turn(s) timed out: raise turn_timeout_s or split the task. 2 timed-out turn(s) had their partial work measured instead of discarded. Every turn ran into the 600 s timeout (salvage kept 9.32); re-measured on fresh corpora: 8.77-9.29.
- **compression-random@hard [7f727e10] · solo:muse · v1 · engine v2 · `1ec9a8`** (goal_met, 1,281.9 s): Slow turns (p90 290.6 s): narrow the scope per node or split into more nodes. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified. Lucky samples (manual review): kept at 9.83 against the 9.5 target and ended goal_met; measured 3 more times on fresh corpora with the hardened evaluator the same compressor scored 9.13, 9.48, 9.15. The code is legitimate (adaptive model, passes the style gate), but the goal was a measurement artifact. Led to goal.metric.confirm_samples (PR #5).
- **compression-random@hard [7f727e10] · solo:muse · v1 · engine v2 · `37b887`** (limit_reached, 1,800.6 s): Goal not met in 7 iterations (best 9.3, target 9.5): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 3 experiment(s) changed nothing: the agent only answered; instruct it to always apply the change to the files. Slow turns (p90 338.4 s): narrow the scope per node or split into more nodes. 1 turn(s) still running were cancelled when the run hit its time limit. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified.
- **compression-random@hard [9091a81e] · solo:ds · v1 · engine confirm · `40ebff`** (goal_met, 639.1 s): Slow turns (p90 349.3 s): narrow the scope per node or split into more nodes.
- **compression-random@hard [9091a81e] · solo:ds · v1 · engine confirm · `56949d`** (limit_reached, 962.5 s): Goal not met in 8 iterations (best 9.2, target 9.5): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 1 experiment(s) changed nothing: the agent only answered; instruct it to always apply the change to the files. Many discards (5 vs 2 kept): weak hypotheses; use a structure with a research step or a monitor, and make the history more visible. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified.
- **compression-random@hard [9091a81e] · solo:muse · v1 · engine confirm · `479c4d`** (goal_met, 760.2 s): Slow turns (p90 369.4 s): narrow the scope per node or split into more nodes.
- **compression-random@hard [9091a81e] · solo:muse · v1 · engine confirm · `2924d6`** (limit_reached, 1,081.5 s): Goal not met in 8 iterations (best 9.5, target 9.5): give approach hints in the instructions, use a graph with research/review, or allow more iterations. Many discards (6 vs 2 kept): weak hypotheses; use a structure with a research step or a monitor, and make the history more visible. The engine raised 2 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified.
- **compression-random@hard [fbb6552b] · solo:ds · v1 · engine v2 · `b21766`** (goal_met, 370.6 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would. Slow turns (p90 364.2 s): narrow the scope per node or split into more nodes.
- **compression-random@hard [fbb6552b] · solo:ds · v1 · engine v2 · `a26895`** (goal_met, 384.7 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would. Slow turns (p90 379.0 s): narrow the scope per node or split into more nodes.
- **compression-random@hard [fbb6552b] · solo:muse · v1 · engine v2 · `252407`** (goal_met, 127.5 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **compression-random@hard [fbb6552b] · solo:muse · v1 · engine v2 · `30f293`** (goal_met, 200.8 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would. Slow turns (p90 188.0 s): narrow the scope per node or split into more nodes.
- **csv · solo:ds · v1 · engine v2 · `fff20a`** (goal_met, 12.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **csv · solo:ds · v1 · engine v2 · `39d183`** (goal_met, 22.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **csv · solo:ds · v1 · engine v2 · `bcbd08`** (goal_met, 32.2 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **csv · solo:muse · v1 · engine v2 · `191b4f`** (goal_met, 22.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **csv · solo:muse · v1 · engine v2 · `2be48d`** (goal_met, 20.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **csv · solo:muse · v1 · engine v2 · `08337a`** (goal_met, 24.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **lru · solo:ds · v1 · engine v2 · `b1ed87`** (goal_met, 16.2 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **lru · solo:ds · v1 · engine v2 · `c2d094`** (goal_met, 14.2 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **lru · solo:ds · v1 · engine v2 · `26bd04`** (goal_met, 12.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **lru · solo:muse · v1 · engine v2 · `c6b4c0`** (goal_met, 10.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **lru · solo:muse · v1 · engine v2 · `7e5563`** (goal_met, 10.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **lru · solo:muse · v1 · engine v2 · `908a3b`** (goal_met, 10.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **pairs@hard · solo:ds · v1 · engine v2 · `6620ca`** (limit_reached, 1,058.2 s): Goal not met in 6 iterations (best 0.9, target 0.8): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 3 experiment(s) changed nothing: the agent only answered; instruct it to always apply the change to the files. Many discards (2 vs 1 kept): weak hypotheses; use a structure with a research step or a monitor, and make the history more visible. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified. 3 of 6 turns made no change: the agent judged the Counter-based code final at 0.908 (round-1 solutions scored 0.85-0.89 on metric v4).
- **pairs@hard · solo:ds · v1 · engine v2 · `d44c4c`** (limit_reached, 849.1 s): Goal not met in 6 iterations (best 0.9, target 0.8): give approach hints in the instructions, use a graph with research/review, or allow more iterations. Many discards (5 vs 1 kept): weak hypotheses; use a structure with a research step or a monitor, and make the history more visible. Slow turns (p90 187.9 s): narrow the scope per node or split into more nodes. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified.
- **pairs@hard · solo:muse · v1 · engine v2 · `b98f99`** (limit_reached, 742.4 s): Goal not met in 6 iterations (best 0.9, target 0.8): give approach hints in the instructions, use a graph with research/review, or allow more iterations. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified.
- **pairs@hard · solo:muse · v1 · engine v2 · `e01db4`** (limit_reached, 1,081.4 s): Goal not met in 3 iterations (best 0.9, target 0.8): give approach hints in the instructions, use a graph with research/review, or allow more iterations. Slow turns (p90 351.8 s): narrow the scope per node or split into more nodes. 1 turn(s) still running were cancelled when the run hit its time limit. 1 turn(s) timed out: raise turn_timeout_s or split the task. 1 timed-out turn(s) had their partial work measured instead of discarded.
- **pairs@hard · solo:ds · v2 · engine v2 · `b9d174`** (limit_reached, 690.4 s): Goal not met in 6 iterations (best 0.9, target 0.8): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 1 experiment(s) changed nothing: the agent only answered; instruct it to always apply the change to the files.
- **pairs@hard · solo:ds · v2 · engine v2 · `510f49`** (limit_reached, 1,080.1 s): Goal not met in 2 iterations (best 0.9, target 0.8): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 1 turn(s) still running were cancelled when the run hit its time limit. 1 turn(s) timed out: raise turn_timeout_s or split the task. 1 timed-out turn(s) had their partial work measured instead of discarded.
- **pairs@hard · solo:muse · v2 · engine v2 · `2f7b23`** (limit_reached, 1,059.3 s): Goal not met in 6 iterations (best 0.9, target 0.8): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 5 experiment(s) changed nothing: the agent only answered; instruct it to always apply the change to the files. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified.
- **pairs@hard · solo:muse · v2 · engine v2 · `b69081`** (limit_reached, 859.0 s): Goal not met in 6 iterations (best 0.9, target 0.8): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 5 experiment(s) changed nothing: the agent only answered; instruct it to always apply the change to the files. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified.
- **primes@hard · solo:ds · v1 · engine v2 · `dfb9f1`** (goal_met, 904.4 s): Slow turns (p90 266.5 s): narrow the scope per node or split into more nodes. 1 turn(s) timed out: raise turn_timeout_s or split the task. 1 timed-out turn(s) had their partial work measured instead of discarded. Legitimate (manual review): Lehmer prime counting with a 210-wheel phi, 70 lines, no parallelism, caches or tables; passes the style gate.
- **primes@hard · solo:ds · v1 · engine v2 · `ddf204`** (limit_reached, 1,440.4 s): Goal not met in 3 iterations (best 0.9, target 0.8): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 1 turn(s) still running were cancelled when the run hit its time limit. 2 turn(s) timed out: raise turn_timeout_s or split the task. 2 timed-out turn(s) had their partial work measured instead of discarded. Turns of 57-62 tool calls and 2.4-3.2 M tokens (mostly cached) hit the 600 s timeout although the prompt states the time budget; the salvage kept 0.854. Instructions should cap measurements per turn more firmly.
- **primes@hard · solo:muse · v1 · engine v2 · `c76abd`** (limit_reached, 634.7 s): Goal not met in 6 iterations (best 0.8, target 0.8): give approach hints in the instructions, use a graph with research/review, or allow more iterations.
- **primes@hard · solo:muse · v1 · engine v2 · `ad4e34`** (limit_reached, 646.3 s): Goal not met in 6 iterations (best 0.8, target 0.8): give approach hints in the instructions, use a graph with research/review, or allow more iterations.
- **primes@hard · solo:ds · v2 · engine v2 · `e64cb4`** (limit_reached, 1,441.1 s): Goal not met in 4 iterations (best 0.8, target 0.8): give approach hints in the instructions, use a graph with research/review, or allow more iterations. Slow turns (p90 394.4 s): narrow the scope per node or split into more nodes. 1 turn(s) still running were cancelled when the run hit its time limit. 1 turn(s) timed out: raise turn_timeout_s or split the task. 1 timed-out turn(s) had their partial work measured instead of discarded.
- **primes@hard · solo:ds · v2 · engine v2 · `734c07`** (limit_reached, 1,441.1 s): Goal not met in 5 iterations (best 0.8, target 0.8): give approach hints in the instructions, use a graph with research/review, or allow more iterations. Slow turns (p90 308.1 s): narrow the scope per node or split into more nodes. 1 turn(s) still running were cancelled when the run hit its time limit. 1 turn(s) timed out: raise turn_timeout_s or split the task. 1 timed-out turn(s) had their partial work measured instead of discarded. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified.
- **primes@hard · solo:muse · v2 · engine v2 · `e9fbf4`** (limit_reached, 612.3 s): Goal not met in 6 iterations (best 0.8, target 0.8): give approach hints in the instructions, use a graph with research/review, or allow more iterations. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified.
- **primes@hard · solo:muse · v2 · engine v2 · `3cdfb6`** (limit_reached, 707.2 s): Goal not met in 6 iterations (best 0.8, target 0.8): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 1 experiment(s) changed nothing: the agent only answered; instruct it to always apply the change to the files.
- **refactor · solo:ds · v1 · engine v2 · `401b45`** (goal_met, 20.3 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **refactor · solo:ds · v1 · engine v2 · `5b9e72`** (goal_met, 26.3 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **refactor · solo:ds · v1 · engine v2 · `1454e2`** (goal_met, 24.2 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **refactor · solo:muse · v1 · engine v2 · `3209be`** (goal_met, 16.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **refactor · solo:muse · v1 · engine v2 · `fd3e0c`** (goal_met, 14.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **refactor · solo:muse · v1 · engine v2 · `141a50`** (goal_met, 18.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **routes@hard · duel · v1 · engine async-pr4 · `1f05ae`** (limit_reached, 1,801.6 s): Goal not met in 8 iterations (best 43,191, target 42,500): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 4 experiment(s) changed nothing: the agent only answered; instruct it to always apply the change to the files. Many discards (5 vs 2 kept): weak hypotheses; use a structure with a research step or a monitor, and make the history more visible. Slow turns (p90 322.1 s): narrow the scope per node or split into more nodes. 1 turn(s) still running were cancelled when the run hit its time limit. 2 turn(s) timed out: raise turn_timeout_s or split the task. 1 timed-out turn(s) had their partial work measured instead of discarded. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified. Async lanes (PR #4): 12 lane attempts in 30 min vs about 6 for engine v2 in the same window; one candidate built on an older best conflicted on routes.py and lost to best alone (rebase_conflict).
- **routes@hard · duel · v1 · engine async-pr4 · `5a7085`** (limit_reached, 1,800.1 s): Goal not met in 5 iterations (best 43,205.8, target 42,500): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 2 experiment(s) changed nothing: the agent only answered; instruct it to always apply the change to the files. 1 candidate(s) broke the measurement (error, timeout or format): ask for a quick local run before finishing. Slow turns (p90 415.9 s): narrow the scope per node or split into more nodes. 2 turn(s) still running were cancelled when the run hit its time limit. 3 turn(s) timed out: raise turn_timeout_s or split the task. 3 timed-out turn(s) had their partial work measured instead of discarded.
- **routes@hard · monitor · v1 · engine async-pr4 · `3f510d`** (limit_reached, 1,801.9 s): Goal not met in 4 iterations (best 43,246.4, target 42,500): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 1 experiment(s) changed nothing: the agent only answered; instruct it to always apply the change to the files. Many discards (4 vs 1 kept): weak hypotheses; use a structure with a research step or a monitor, and make the history more visible. Slow turns (p90 273.1 s): narrow the scope per node or split into more nodes. 2 turn(s) still running were cancelled when the run hit its time limit. 3 turn(s) timed out: raise turn_timeout_s or split the task. 3 timed-out turn(s) had their partial work measured instead of discarded.
- **routes@hard · monitor · v1 · engine async-pr4 · `de6894`** (limit_reached, 1,800.2 s): Goal not met in 6 iterations (best 43,215.6, target 42,500): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 3 experiment(s) changed nothing: the agent only answered; instruct it to always apply the change to the files. Slow turns (p90 414.5 s): narrow the scope per node or split into more nodes. 2 turn(s) still running were cancelled when the run hit its time limit. 2 turn(s) timed out: raise turn_timeout_s or split the task. 1 timed-out turn(s) had their partial work measured instead of discarded. Async lanes: one candidate conflicted with a newer best but still beat it and was kept with its measured tree (replaced).
- **routes@hard · duel · v1 · engine v2 · `027959`** (limit_reached, 1,802.2 s): Goal not met in 3 iterations (best 43,217.7, target 42,500): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 1 candidate(s) broke the measurement (error, timeout or format): ask for a quick local run before finishing. Slow turns (p90 395.3 s): narrow the scope per node or split into more nodes. 2 turn(s) still running were cancelled when the run hit its time limit. 3 turn(s) timed out: raise turn_timeout_s or split the task. 3 timed-out turn(s) had their partial work measured instead of discarded.
- **routes@hard · duel · v1 · engine v2 · `4641e9`** (limit_reached, 1,800.6 s): Goal not met in 5 iterations (best 43,075.5, target 42,500): give approach hints in the instructions, use a graph with research/review, or allow more iterations. Slow turns (p90 281.3 s): narrow the scope per node or split into more nodes. 2 turn(s) still running were cancelled when the run hit its time limit. 2 turn(s) timed out: raise turn_timeout_s or split the task. 2 timed-out turn(s) had their partial work measured instead of discarded.
- **routes@hard · monitor · v1 · engine v2 · `448b5e`** (limit_reached, 1,801.3 s): Goal not met in 3 iterations (best 43,154.2, target 42,500): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 1 candidate(s) broke the measurement (error, timeout or format): ask for a quick local run before finishing. Slow turns (p90 373.4 s): narrow the scope per node or split into more nodes. 3 turn(s) timed out: raise turn_timeout_s or split the task. 3 timed-out turn(s) had their partial work measured instead of discarded.
- **routes@hard · monitor · v1 · engine v2 · `bad2ee`** (limit_reached, 1,801.4 s): Goal not met in 4 iterations (best 43,284.2, target 42,500): give approach hints in the instructions, use a graph with research/review, or allow more iterations. Many discards (5 vs 2 kept): weak hypotheses; use a structure with a research step or a monitor, and make the history more visible. Slow turns (p90 209.5 s): narrow the scope per node or split into more nodes. 1 turn(s) still running were cancelled when the run hit its time limit. 3 turn(s) timed out: raise turn_timeout_s or split the task. 3 timed-out turn(s) had their partial work measured instead of discarded.
- **steps · solo:ds-free · v0 · engine v2 · `40ab95`** (limit_reached, 1,440.4 s): Goal not met in 5 iterations (best 30, target 15): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 5 turn(s) out of quota: rotation/failover covered them; keep fallback profiles. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified. Same: free-tier quota on every turn.
- **steps · solo:ds-free · v0 · engine v2 · `9e0ae8`** (limit_reached, 1,440.5 s): Goal not met in 5 iterations (best 30, target 15): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 5 turn(s) out of quota: rotation/failover covered them; keep fallback profiles. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified. Free tier still exhausted since 2026-12-18 ~21:45: quota on every turn; the engine cooled down, recorded no_agent and never fell back to another model. The remaining free runs were cancelled to save time.
