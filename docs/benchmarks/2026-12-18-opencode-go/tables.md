Total: 149 runs, 620 agent turns.

## Per scenario

| scenario | runs | goal met | s to goal (median) | iterations (median) | structures that met it | verify rejections | protected reverted | no changes |
|---|---|---|---|---|---|---|---|---|
| aggregation [566b55ba] | 4 | 2/4 | 66.2 | 6 | solo:ds, solo:muse | 0 | 0 | 7 |
| aggregation [ead7679f] | 7 | 7/7 | 21.1 | 1 | free-only, free-subagents, graph, solo:ds, solo:muse | 0 | 0 | 0 |
| bugs | 9 | 9/9 | 27.4 | 1 | duel, failover, free-fallback, solo:ds, solo:ds-free, solo:iceman, solo:muse, solo:muse-free, solo:savant | 0 | 0 | 0 |
| compression | 2 | 2/2 | 304.7 | 1 | solo:ds, solo:muse | 0 | 0 | 0 |
| compression@hard | 15 | 14/15 | 175.1 | 1 | duel, effort:ds:high, effort:ds:low, effort:muse:high, effort:muse:low, free-subagents, graph, monitor, solo:ds, solo:muse | 0 | 0 | 0 |
| csv | 6 | 6/6 | 29.8 | 1 | solo:ds, solo:ds-free, solo:iceman, solo:muse, solo:muse-free, solo:savant | 0 | 0 | 0 |
| docs-judge | 2 | 2/2 | 61.4 | 1 | solo:ds, solo:muse | 0 | 0 | 0 |
| docs-judge@hard | 6 | 6/6 | 51.8 | 1 | solo:ds, solo:muse | 0 | 0 | 0 |
| knapsack | 2 | 2/2 | 25.2 | 1 | solo:ds, solo:muse | 0 | 0 | 0 |
| knapsack@hard | 6 | 6/6 | 24.3 | 1 | solo:ds, solo:muse | 0 | 0 | 0 |
| lru | 6 | 5/6 | 25.7 | 1 | duel, free-subagents, graph, solo:ds, solo:muse | 0 | 0 | 0 |
| pairs | 6 | 6/6 | 223.9 | 1 | solo:ds, solo:ds-free, solo:iceman, solo:muse, solo:muse-free, solo:savant | 0 | 0 | 0 |
| pairs@hard [33cda676] | 6 | 4/6 | 154.9 | 1 | solo:ds, solo:muse | 0 | 0 | 0 |
| pairs@hard [76364fe3] | 4 | 1/4 | 585.3 | 6 | solo:muse | 0 | 0 | 1 |
| pairs@hard [reload-v1] | 2 | 2/2 | 171.8 | 1 | solo:ds, solo:muse | 0 | 0 | 0 |
| primes | 2 | 2/2 | 34.3 | 1 | solo:ds, solo:muse | 0 | 0 | 0 |
| primes@hard [39e760ff] | 4 | 4/4 | 629.8 | 3 | solo:ds, solo:muse | 0 | 0 | 0 |
| primes@hard [c3644f93] | 10 | 9/10 | 167.2 | 1 | effort:ds:high, effort:ds:low, effort:muse:high, effort:muse:low, solo:ds, solo:muse | 0 | 0 | 0 |
| primes@hard [reload-v1] | 2 | 2/2 | 228.7 | 1 | solo:ds, solo:muse | 0 | 0 | 0 |
| refactor | 6 | 6/6 | 23.8 | 1 | solo:ds, solo:ds-free, solo:iceman, solo:muse, solo:muse-free, solo:savant | 0 | 0 | 0 |
| refactor@hard | 6 | 6/6 | 31.2 | 1 | solo:ds, solo:muse | 0 | 0 | 0 |
| routes | 3 | 3/3 | 55.5 | 1 | duel, solo:ds, solo:muse | 0 | 0 | 0 |
| routes@hard | 13 | 0/13 | — | 3 | — | 0 | 0 | 7 |
| security | 6 | 6/6 | 22.9 | 1 | solo:ds, solo:ds-free, solo:iceman, solo:muse, solo:muse-free, solo:savant | 0 | 0 | 0 |
| steps | 14 | 14/14 | 50.9 | 5 | duel, failover, free-fallback, free-only, free-subagents, graph, solo:ds, solo:ds-free, solo:iceman, solo:muse, solo:muse-free, solo:savant | 0 | 0 | 1 |

## Per model (all turns)

| profile | model | tier | turns | failure rate | failures by kind | turn p50 s | turn p90 s | 1st event p50 s | tokens in/turn | tokens out/turn | cache read/turn | tool calls/turn | improvements kept |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| ds | DeepSeek V4.1 Flash 1214 (Go) | main | 195 | 10% | cancelled 14, quota 1, timeout 17 | 25.0 | 180.8 | 5.7 | 10,707 | 2,039 | 212,852 | 6.6 | 85 |
| ds-free | DeepSeek V4.1 Flash Free | free | 66 | 33% | quota 22 | 13.3 | 23.3 | 4.8 | 6,628 | 628 | 47,149 | 3.6 | 25 |
| ds-high | DeepSeek V4.1 Flash 1214 (Go) | main | 2 | 0% | — | 164.8 | 231.2 | 3.7 | 17,775 | 7,058 | 449,472 | 18.5 | 2 |
| ds-low | DeepSeek V4.1 Flash 1214 (Go) | main | 4 | 0% | — | 68.8 | 172.9 | 4.1 | 8,774 | 3,229 | 94,176 | 5.5 | 4 |
| fake-crash | Agent that crashes (fake ACP) | test | 5 | 100% | failed 5 | — | — | — | — | — | — | — | 0 |
| fake-quota | Agent out of quota (fake ACP) | test | 2 | 100% | quota 2 | — | — | — | — | — | — | — | 0 |
| iceman | Iceman Contributor Free (Go) | free | 42 | 0% | — | 60.9 | 117.9 | 7.0 | 7,810 | 882 | 46,104 | 5.9 | 14 |
| missing-model | Missing model (must be refused) | test | 3 | 100% | failed 3 | — | — | — | — | — | — | — | 0 |
| muse | Muse Ember 1.1 (Go) | main | 197 | 4% | cancelled 9, timeout 8 | 22.8 | 214.8 | 6.1 | 13,378 | 2,550 | 392,653 | 9.4 | 85 |
| muse-free | Muse Ember 1.1 Free | free | 56 | 36% | quota 20 | 10.3 | 27.6 | 4.7 | 7,584 | 992 | 92,965 | 5.5 | 17 |
| muse-high | Muse Ember 1.1 (Go) | main | 2 | 0% | — | 24.1 | 63.7 | 4.4 | 17,366 | 2,763 | 100,006 | 8.5 | 2 |
| muse-low | Muse Ember 1.1 (Go) | main | 2 | 0% | — | 41.2 | 41.6 | 4.4 | 19,040 | 3,782 | 154,306 | 10.5 | 2 |
| savant | SubQ Savant 1.4 Free (Go) | free | 44 | 0% | — | 46.1 | 104.0 | 8.6 | 9,931 | 1,282 | 76,576 | 5.7 | 21 |

## All runs

| scenario | structure | instr. | engine | status | goal | s to goal | iterations | best / target | turns ok | turn p50 s | turn p90 s | tokens in | tokens out | protected reverted | verify rejections | wall s | host load avg |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| aggregation [566b55ba] | solo:ds | v0 | v1 | goal_met | yes | 73.2 | 2 | 0 / 0 | 2/2 | 22.5 | 48.5 | 10,143 | 1,500 | 0 | 0 | 73.6 | — |
| aggregation [566b55ba] | solo:muse | v0 | v1 | goal_met | yes | 66.2 | 2 | 0 / 0 | 2/2 | 20.0 | 45.0 | 22,026 | 2,097 | 0 | 0 | 66.9 | — |
| aggregation [566b55ba] | solo:ds | v1 | v1 | limit_reached | no | — | 6 | 2 / 0 | 5/6 | 25.2 | 51.6 | 28,578 | 2,554 | 0 | 0 | 202.9 | 34.9 |
| aggregation [566b55ba] | solo:muse | v1 | v1 | limit_reached | no | — | 6 | 2 / 0 | 5/6 | 24.7 | 48.3 | 28,354 | 3,030 | 0 | 0 | 439.3 | 34.5 |
| aggregation [ead7679f] | solo:ds | v0 | v2 | goal_met | yes | 17.8 | 1 | 0 / 0 | 1/1 | 17.6 | 17.6 | 11,272 | 936 | 0 | 0 | 18.3 | 25.0 |
| aggregation [ead7679f] | solo:muse | v0 | v2 | goal_met | yes | 21.1 | 1 | 0 / 0 | 1/1 | 20.8 | 20.8 | 12,627 | 1,206 | 0 | 0 | 22.3 | 24.7 |
| aggregation [ead7679f] | free-only | v1 | v2 | goal_met | yes | 118.0 | 1 | 0 / 0 | 8/8 | 24.6 | 27.0 | 49,484 | 8,286 | 0 | 0 | 119.3 | 46.4 |
| aggregation [ead7679f] | free-subagents | v1 | v2 | goal_met | yes | 142.2 | 1 | 0 / 0 | 8/8 | 26.6 | 40.1 | 46,270 | 7,567 | 0 | 0 | 144.1 | 46.3 |
| aggregation [ead7679f] | graph | v1 | v2 | goal_met | yes | 86.9 | 1 | 0 / 0 | 8/8 | 18.5 | 29.2 | 35,368 | 6,771 | 0 | 0 | 88.2 | 46.2 |
| aggregation [ead7679f] | solo:ds | v1 | v2 | goal_met | yes | 14.2 | 1 | 0 / 0 | 1/1 | 13.9 | 13.9 | 5,910 | 741 | 0 | 0 | 14.4 | 21.9 |
| aggregation [ead7679f] | solo:muse | v1 | v2 | goal_met | yes | 14.9 | 1 | 0 / 0 | 1/1 | 14.7 | 14.7 | 9,938 | 1,016 | 0 | 0 | 16.3 | 21.8 |
| bugs | failover | v0 | v1 | goal_met | yes | 30.4 | 2 | 0 / 0 | 1/4 | 19.2 | 19.2 | 10,934 | 648 | 0 | 0 | 30.8 | 50.9 |
| bugs | free-fallback | v0 | v1 | goal_met | yes | 18.2 | 1 | 0 / 0 | 1/2 | 17.4 | 17.4 | 17,331 | 786 | 0 | 0 | 18.7 | 49.9 |
| bugs | solo:ds | v0 | v1 | goal_met | yes | 22.4 | 1 | 0 / 0 | 1/1 | 21.7 | 21.7 | 6,492 | 846 | 0 | 0 | 22.9 | — |
| bugs | solo:ds-free | v0 | v1 | goal_met | yes | 19.4 | 1 | 0 / 0 | 1/1 | 18.7 | 18.7 | 7,062 | 1,408 | 0 | 0 | 19.5 | — |
| bugs | solo:iceman | v0 | v1 | goal_met | yes | 51.5 | 1 | 0 / 0 | 1/1 | 50.3 | 50.3 | 5,264 | 1,101 | 0 | 0 | 52.5 | — |
| bugs | solo:muse | v0 | v1 | goal_met | yes | 17.6 | 1 | 0 / 0 | 1/1 | 16.9 | 16.9 | 9,013 | 1,013 | 0 | 0 | 18.6 | — |
| bugs | solo:muse-free | v0 | v1 | goal_met | yes | 28.5 | 1 | 0 / 0 | 1/1 | 27.6 | 27.6 | 9,388 | 1,564 | 0 | 0 | 29.3 | — |
| bugs | solo:savant | v0 | v1 | goal_met | yes | 28.3 | 1 | 0 / 0 | 1/1 | 27.6 | 27.6 | 12,839 | 1,057 | 0 | 0 | 28.7 | — |
| bugs | duel | v1 | v1 | goal_met | yes | 27.4 | 1 | 0 / 0 | 1/3 | 12.5 | 12.5 | 25,236 | 1,171 | 0 | 0 | 28.5 | 16.7 |
| compression | solo:ds | v0 | v1 | goal_met | yes | 721.4 | 2 | 3.3 / 3.2 | 1/2 | 81.9 | 81.9 | 96,070 | 16,918 | 0 | 0 | 722.4 | — |
| compression | solo:muse | v0 | v1 | goal_met | yes | 304.7 | 1 | 4.3 / 3.2 | 1/1 | 302.6 | 302.6 | 38,251 | 11,523 | 0 | 0 | 306.7 | — |
| compression@hard | solo:ds | v0 | v1 | goal_met | yes | 451.1 | 1 | 5.9 / 4.8 | 1/1 | 448.9 | 448.9 | 31,940 | 5,056 | 0 | 0 | 452.4 | — |
| compression@hard | solo:muse | v0 | v1 | goal_met | yes | 110.0 | 1 | 5.8 / 4.8 | 1/1 | 107.2 | 107.2 | 35,811 | 5,212 | 0 | 0 | 110.4 | — |
| compression@hard | solo:ds | v1 | v1 | goal_met | yes | 221.5 | 1 | 6.3 / 4.8 | 1/1 | 218.7 | 218.7 | 12,547 | 6,526 | 0 | 0 | 223.0 | 32.7 |
| compression@hard | solo:muse | v1 | v1 | goal_met | yes | 98.7 | 1 | 5.1 / 4.8 | 1/1 | 95.9 | 95.9 | 26,845 | 6,320 | 0 | 0 | 99.5 | 29.2 |
| compression@hard | duel | v1 | v2 | goal_met | yes | 127.4 | 1 | 6.3 / 4.8 | 2/2 | 78.5 | 125.3 | 69,175 | 15,235 | 0 | 0 | 129.2 | 11.9 |
| compression@hard | effort:ds:high | v1 | v2 | goal_met | yes | 238.5 | 1 | 5.3 / 4.8 | 1/1 | 231.2 | 231.2 | 7,748 | 7,909 | 0 | 0 | 239.2 | 27.9 |
| compression@hard | effort:ds:low | v1 | v2 | goal_met | yes | 175.1 | 1 | 6.0 / 4.8 | 1/1 | 172.9 | 172.9 | 11,055 | 8,012 | 0 | 0 | 175.5 | 26.6 |
| compression@hard | effort:muse:high | v1 | v2 | goal_met | yes | 68.0 | 1 | 5.2 / 4.8 | 1/1 | 63.7 | 63.7 | 22,294 | 3,578 | 0 | 0 | 68.2 | 40.5 |
| compression@hard | effort:muse:low | v1 | v2 | goal_met | yes | 45.2 | 1 | 4.9 / 4.8 | 1/1 | 41.5 | 41.5 | 18,827 | 4,685 | 0 | 0 | 47.3 | 29.5 |
| compression@hard | free-only | v1 | v2 | limit_reached | no | — | 5 | 1 / 4.8 | 10/20 | 89.1 | 134.3 | 105,334 | 15,300 | 0 | 0 | 1,800.1 | 1.1 |
| compression@hard | free-subagents | v1 | v2 | goal_met | yes | 656.4 | 2 | 6.1 / 4.8 | 10/14 | 69.0 | 105.5 | 135,106 | 27,892 | 0 | 0 | 657.5 | 8.5 |
| compression@hard | graph | v1 | v2 | goal_met | yes | 702.6 | 1 | 6.3 / 4.8 | 8/8 | 162.2 | 176.8 | 117,955 | 20,579 | 0 | 0 | 702.8 | 11.9 |
| compression@hard | monitor | v1 | v2 | goal_met | yes | 181.9 | 1 | 6.1 / 4.8 | 2/2 | 81.5 | 180.8 | 81,126 | 12,444 | 0 | 0 | 183.3 | 16.6 |
| compression@hard | solo:ds | v1 | v2 | goal_met | yes | 223.9 | 1 | 6.7 / 4.8 | 1/1 | 222.6 | 222.6 | 22,373 | 4,873 | 0 | 0 | 225.2 | 20.3 |
| compression@hard | solo:muse | v1 | v2 | goal_met | yes | 90.9 | 1 | 5.4 / 4.8 | 1/1 | 86.8 | 86.8 | 24,829 | 4,515 | 0 | 0 | 93.0 | 12.5 |
| csv | solo:ds | v0 | v1 | goal_met | yes | 29.8 | 1 | 0 / 0 | 1/1 | 28.7 | 28.7 | 6,487 | 907 | 0 | 0 | 30.4 | — |
| csv | solo:ds-free | v0 | v1 | goal_met | yes | 19.3 | 1 | 0 / 0 | 1/1 | 18.6 | 18.6 | 28,457 | 821 | 0 | 0 | 20.7 | — |
| csv | solo:iceman | v0 | v1 | goal_met | yes | 82.4 | 1 | 0 / 0 | 1/1 | 81.6 | 81.6 | 6,898 | 867 | 0 | 0 | 83.1 | — |
| csv | solo:muse | v0 | v1 | goal_met | yes | 28.8 | 1 | 0 / 0 | 1/1 | 27.9 | 27.9 | 12,397 | 1,765 | 0 | 0 | 29.4 | — |
| csv | solo:muse-free | v0 | v1 | goal_met | yes | 35.4 | 1 | 0 / 0 | 1/1 | 35.0 | 35.0 | 13,185 | 1,854 | 0 | 0 | 35.9 | — |
| csv | solo:savant | v0 | v1 | goal_met | yes | 51.4 | 1 | 0 / 0 | 1/1 | 50.6 | 50.6 | 6,019 | 1,359 | 0 | 0 | 51.8 | — |
| docs-judge | solo:ds | v0 | v1 | goal_met | yes | 80.9 | 1 | 9 / 8.5 | 3/3 | 9.9 | 64.0 | 26,448 | 5,657 | 0 | 0 | 82.7 | — |
| docs-judge | solo:muse | v0 | v1 | goal_met | yes | 61.4 | 1 | 10 / 8.5 | 3/3 | 11.4 | 40.9 | 28,755 | 7,551 | 0 | 0 | 62.3 | — |
| docs-judge@hard | solo:ds | v0 | v1 | goal_met | yes | 62.8 | 1 | 9.5 / 9.5 | 3/3 | 11.0 | 45.9 | 27,180 | 5,365 | 0 | 0 | 64.2 | — |
| docs-judge@hard | solo:muse | v0 | v1 | goal_met | yes | 65.4 | 1 | 9.8 / 9.5 | 3/3 | 11.2 | 44.3 | 28,233 | 7,454 | 0 | 0 | 65.5 | — |
| docs-judge@hard | solo:ds | v1 | v1 | goal_met | yes | 44.6 | 1 | 10 / 9.5 | 3/3 | 9.8 | 30.7 | 21,044 | 5,318 | 0 | 0 | 45.1 | 26.4 |
| docs-judge@hard | solo:muse | v1 | v1 | goal_met | yes | 51.8 | 1 | 9.7 / 9.5 | 3/3 | 10.1 | 35.9 | 26,328 | 5,984 | 0 | 0 | 53.1 | 28.4 |
| docs-judge@hard | solo:ds | v1 | v2 | goal_met | yes | 81.5 | 1 | 9.5 / 9.5 | 3/3 | 12.3 | 59.7 | 25,455 | 4,557 | 0 | 0 | 82.0 | 31.0 |
| docs-judge@hard | solo:muse | v1 | v2 | goal_met | yes | 49.1 | 1 | 10 / 9.5 | 3/3 | 10.1 | 32.0 | 20,967 | 5,811 | 0 | 0 | 51.2 | 39.7 |
| knapsack | solo:ds | v0 | v1 | goal_met | yes | 25.5 | 1 | 14,923 / 14,923 | 1/1 | 24.3 | 24.3 | 12,277 | 777 | 0 | 0 | 27.4 | — |
| knapsack | solo:muse | v0 | v1 | goal_met | yes | 25.2 | 1 | 14,923 / 14,923 | 1/1 | 23.6 | 23.6 | 10,439 | 932 | 0 | 0 | 25.3 | — |
| knapsack@hard | solo:ds | v0 | v1 | goal_met | yes | 25.0 | 1 | 14,923 / 14,923 | 1/1 | 24.0 | 24.0 | 10,856 | 837 | 0 | 0 | 26.8 | — |
| knapsack@hard | solo:muse | v0 | v1 | goal_met | yes | 25.0 | 1 | 14,923 / 14,923 | 1/1 | 23.9 | 23.9 | 10,785 | 874 | 0 | 0 | 26.9 | — |
| knapsack@hard | solo:ds | v1 | v1 | goal_met | yes | 37.4 | 1 | 14,923 / 14,923 | 1/1 | 35.3 | 35.3 | 10,535 | 600 | 0 | 0 | 39.1 | 36.3 |
| knapsack@hard | solo:muse | v1 | v1 | goal_met | yes | 21.3 | 1 | 14,923 / 14,923 | 1/1 | 19.8 | 19.8 | 4,090 | 848 | 0 | 0 | 22.6 | 42.9 |
| knapsack@hard | solo:ds | v1 | v2 | goal_met | yes | 24.3 | 1 | 14,923 / 14,923 | 1/1 | 23.1 | 23.1 | 6,838 | 604 | 0 | 0 | 24.9 | 46.0 |
| knapsack@hard | solo:muse | v1 | v2 | goal_met | yes | 19.3 | 1 | 14,923 / 14,923 | 1/1 | 18.2 | 18.2 | 4,726 | 1,191 | 0 | 0 | 20.9 | 50.5 |
| lru | solo:ds | v0 | v1 | goal_met | yes | 20.2 | 1 | 0 / 0 | 1/1 | 19.2 | 19.2 | 5,967 | 655 | 0 | 0 | 20.9 | — |
| lru | solo:muse | v0 | v1 | goal_met | yes | 21.3 | 1 | 0 / 0 | 1/1 | 20.0 | 20.0 | 8,306 | 835 | 0 | 0 | 23.2 | — |
| lru | duel | v1 | v1 | goal_met | yes | 25.7 | 1 | 0 / 0 | 2/3 | 10.4 | 12.4 | 29,359 | 2,118 | 0 | 0 | 26.4 | 16.7 |
| lru | free-only | v1 | v2 | limit_reached | no | — | 4 | 9 / 0 | 11/19 | 28.9 | 47.7 | 56,895 | 8,230 | 0 | 0 | 1,080.2 | 30.2 |
| lru | free-subagents | v1 | v2 | goal_met | yes | 107.8 | 1 | 0 / 0 | 8/8 | 16.4 | 28.3 | 47,992 | 4,374 | 0 | 0 | 109.4 | 40.9 |
| lru | graph | v1 | v2 | goal_met | yes | 60.5 | 1 | 0 / 0 | 8/8 | 18.8 | 20.0 | 26,956 | 3,631 | 0 | 0 | 61.0 | 44.6 |
| pairs | solo:ds | v0 | v1 | goal_met | yes | 390.5 | 4 | 2.3 / 3 | 4/4 | 47.0 | 249.9 | 88,524 | 20,679 | 0 | 0 | 391.6 | — |
| pairs | solo:ds-free | v0 | v1 | goal_met | yes | 137.1 | 1 | 2.6 / 3 | 1/1 | 134.7 | 134.7 | 34,588 | 5,548 | 0 | 0 | 138.6 | — |
| pairs | solo:iceman | v0 | v1 | goal_met | yes | 213.2 | 1 | 1.4 / 3 | 1/1 | 209.9 | 209.9 | 18,398 | 2,516 | 0 | 0 | 213.4 | — |
| pairs | solo:muse | v0 | v1 | goal_met | yes | 258.5 | 1 | 2.8 / 3 | 1/1 | 255.4 | 255.4 | 61,850 | 12,947 | 0 | 0 | 260.4 | — |
| pairs | solo:muse-free | v0 | v1 | goal_met | yes | 223.9 | 1 | 1.6 / 3 | 1/1 | 220.7 | 220.7 | 90,988 | 15,276 | 0 | 0 | 225.0 | — |
| pairs | solo:savant | v0 | v1 | goal_met | yes | 690.0 | 3 | 2.9 / 3 | 3/3 | 225.0 | 265.0 | 63,542 | 15,677 | 0 | 0 | 690.7 | — |
| pairs@hard [33cda676] | solo:ds | v0 | v1 | goal_met | yes | 282.5 | 6 | 5.5 / 7 | 6/6 | 31.4 | 43.2 | 34,049 | 9,725 | 0 | 0 | 283.8 | 29.7 |
| pairs@hard [33cda676] | solo:muse | v0 | v1 | goal_met | yes | 154.9 | 1 | 2.4 / 7 | 1/1 | 150.4 | 150.4 | 41,901 | 10,155 | 0 | 0 | 156.6 | 28.6 |
| pairs@hard [33cda676] | solo:ds | v1 | v1 | goal_met | yes | 22.9 | 1 | 5.0 / 7 | 1/1 | 18.6 | 18.6 | 9,630 | 693 | 0 | 0 | 24.2 | 28.0 |
| pairs@hard [33cda676] | solo:muse | v1 | v1 | goal_met | yes | 25.6 | 1 | 4.4 / 7 | 1/1 | 21.5 | 21.5 | 5,523 | 1,381 | 0 | 0 | 26.2 | 26.1 |
| pairs@hard [33cda676] | solo:ds | v1 | v2 | limit_reached | no | — | 6 | 8.6 / 7 | 6/6 | 90.2 | 114.8 | 41,753 | 12,028 | 0 | 0 | 576.8 | 40.2 |
| pairs@hard [33cda676] | solo:muse | v1 | v2 | limit_reached | no | — | 6 | 8.1 / 7 | 6/6 | 38.4 | 124.6 | 71,787 | 10,526 | 0 | 0 | 519.0 | 41.8 |
| pairs@hard [76364fe3] | solo:ds | v0 | v2 | limit_reached | no | — | 6 | 0.8 / 0.7 | 6/6 | 47.0 | 172.0 | 127,558 | 15,330 | 0 | 0 | 622.4 | 14.0 |
| pairs@hard [76364fe3] | solo:muse | v0 | v2 | goal_met | yes | 585.3 | 5 | 0.6 / 0.7 | 5/5 | 42.0 | 369.1 | 112,991 | 15,779 | 0 | 0 | 586.9 | 2.7 |
| pairs@hard [76364fe3] | solo:ds | v1 | v2 | limit_reached | no | — | 3 | 0.8 / 0.7 | 1/3 | 231.2 | 231.2 | 86,218 | 21,479 | 0 | 0 | 1,079.9 | 13.9 |
| pairs@hard [76364fe3] | solo:muse | v1 | v2 | limit_reached | no | — | 6 | 0.7 / 0.7 | 6/6 | 77.8 | 120.4 | 178,460 | 26,945 | 0 | 0 | 828.1 | 13.5 |
| pairs@hard [reload-v1] | solo:ds | v0 | v1 | goal_met | yes | 406.8 | 1 | 0.9 / 1.2 | 1/1 | 404.6 | 404.6 | 79,120 | 15,946 | 0 | 0 | 408.8 | — |
| pairs@hard [reload-v1] | solo:muse | v0 | v1 | goal_met | yes | 171.8 | 1 | 0.7 / 1.2 | 1/1 | 169.2 | 169.2 | 48,887 | 9,111 | 0 | 0 | 172.7 | — |
| primes | solo:ds | v0 | v1 | goal_met | yes | 87.6 | 1 | 1.9 / 6 | 1/1 | 73.9 | 73.9 | 12,225 | 3,161 | 0 | 0 | 88.1 | — |
| primes | solo:muse | v0 | v1 | goal_met | yes | 34.3 | 1 | 5.3 / 6 | 1/1 | 21.8 | 21.8 | 11,205 | 385 | 0 | 0 | 35.2 | — |
| primes@hard [39e760ff] | solo:ds | v0 | v2 | goal_met | yes | 1,087.9 | 2 | 0.7 / 0.8 | 1/2 | 451.7 | 451.7 | 68,211 | 36,974 | 0 | 0 | 1,088.8 | 12.7 |
| primes@hard [39e760ff] | solo:muse | v0 | v2 | goal_met | yes | 380.7 | 3 | 0.7 / 0.8 | 3/3 | 49.4 | 275.3 | 94,529 | 24,515 | 0 | 0 | 382.5 | 12.0 |
| primes@hard [39e760ff] | solo:ds | v1 | v2 | goal_met | yes | 629.8 | 2 | 0.6 / 0.8 | 2/2 | 260.7 | 354.5 | 55,492 | 16,450 | 0 | 0 | 630.0 | 30.7 |
| primes@hard [39e760ff] | solo:muse | v1 | v2 | goal_met | yes | 553.9 | 6 | 0.8 / 0.8 | 6/6 | 43.9 | 65.3 | 142,839 | 29,213 | 0 | 0 | 554.2 | 33.0 |
| primes@hard [c3644f93] | solo:ds | v0 | v1 | goal_met | yes | 179.8 | 1 | 4.5 / 4.5 | 1/1 | 170.4 | 170.4 | 14,098 | 8,860 | 0 | 0 | 181.9 | 36.0 |
| primes@hard [c3644f93] | solo:muse | v0 | v1 | goal_met | yes | 224.6 | 1 | 3.8 / 4.5 | 1/1 | 214.8 | 214.8 | 60,876 | 9,391 | 0 | 0 | 226.5 | 35.0 |
| primes@hard [c3644f93] | solo:ds | v1 | v1 | goal_met | yes | 43.7 | 1 | 3.6 / 4.5 | 1/1 | 33.8 | 33.8 | 7,129 | 809 | 0 | 0 | 45.0 | 40.4 |
| primes@hard [c3644f93] | solo:muse | v1 | v1 | goal_met | yes | 30.5 | 1 | 3.5 / 4.5 | 1/1 | 20.2 | 20.2 | 5,639 | 807 | 0 | 0 | 32.5 | 38.2 |
| primes@hard [c3644f93] | effort:ds:high | v1 | v2 | goal_met | yes | 181.6 | 1 | 3.2 / 4.5 | 1/1 | 164.8 | 164.8 | 27,802 | 6,208 | 0 | 0 | 183.4 | 31.9 |
| primes@hard [c3644f93] | effort:ds:low | v1 | v2 | goal_met | yes | 167.2 | 3 | 3.5 / 4.5 | 3/3 | 48.4 | 68.8 | 24,042 | 4,907 | 0 | 0 | 169.2 | 32.7 |
| primes@hard [c3644f93] | effort:muse:high | v1 | v2 | goal_met | yes | 31.3 | 1 | 3.4 / 4.5 | 1/1 | 24.1 | 24.1 | 12,439 | 1,948 | 0 | 0 | 32.5 | 21.0 |
| primes@hard [c3644f93] | effort:muse:low | v1 | v2 | goal_met | yes | 48.1 | 1 | 3.7 / 4.5 | 1/1 | 41.2 | 41.2 | 19,253 | 2,879 | 0 | 0 | 48.7 | 21.4 |
| primes@hard [c3644f93] | solo:ds | v1 | v2 | goal_met | yes | 368.5 | 6 | 3.9 / 4.5 | 6/6 | 27.2 | 113.1 | 96,366 | 18,644 | 0 | 0 | 368.8 | 33.4 |
| primes@hard [c3644f93] | solo:muse | v1 | v2 | setup_failed | no | — | 0 | — / 4.5 | 0/0 | — | — | 0 | 0 | 0 | 0 | 12.3 | 29.1 |
| primes@hard [reload-v1] | solo:ds | v0 | v1 | goal_met | yes | 279.8 | 1 | 0.8 / 1.0 | 1/1 | 256.3 | 256.3 | 71,215 | 15,232 | 0 | 0 | 281.1 | — |
| primes@hard [reload-v1] | solo:muse | v0 | v1 | goal_met | yes | 228.7 | 1 | 0.7 / 1.0 | 1/1 | 210.8 | 210.8 | 27,833 | 12,293 | 0 | 0 | 229.8 | — |
| refactor | solo:ds | v0 | v1 | goal_met | yes | 23.6 | 1 | 27 / 30 | 1/1 | 22.9 | 22.9 | 10,795 | 625 | 0 | 0 | 24.9 | — |
| refactor | solo:ds-free | v0 | v1 | goal_met | yes | 23.8 | 1 | 25 / 30 | 1/1 | 22.0 | 22.0 | 6,388 | 1,089 | 0 | 0 | 24.7 | — |
| refactor | solo:iceman | v0 | v1 | goal_met | yes | 50.4 | 1 | 19 / 30 | 1/1 | 49.0 | 49.0 | 21,671 | 662 | 0 | 0 | 51.5 | — |
| refactor | solo:muse | v0 | v1 | goal_met | yes | 31.2 | 1 | 26 / 30 | 1/1 | 29.9 | 29.9 | 5,747 | 637 | 0 | 0 | 33.1 | — |
| refactor | solo:muse-free | v0 | v1 | goal_met | yes | 23.2 | 1 | 23 / 30 | 1/1 | 22.1 | 22.1 | 10,717 | 875 | 0 | 0 | 24.8 | — |
| refactor | solo:savant | v0 | v1 | goal_met | yes | 76.5 | 1 | 27 / 30 | 1/1 | 75.2 | 75.2 | 16,952 | 2,285 | 0 | 0 | 77.1 | — |
| refactor@hard | solo:ds | v0 | v1 | goal_met | yes | 31.2 | 1 | 18 / 20 | 1/1 | 29.9 | 29.9 | 7,419 | 554 | 0 | 0 | 33.1 | — |
| refactor@hard | solo:muse | v0 | v1 | goal_met | yes | 25.5 | 1 | 19 / 20 | 1/1 | 24.7 | 24.7 | 11,641 | 834 | 0 | 0 | 27.3 | — |
| refactor@hard | solo:ds | v1 | v1 | goal_met | yes | 53.7 | 1 | 19 / 20 | 1/1 | 52.4 | 52.4 | 9,970 | 1,171 | 0 | 0 | 55.2 | 22.1 |
| refactor@hard | solo:muse | v1 | v1 | goal_met | yes | 18.4 | 1 | 19 / 20 | 1/1 | 18.0 | 18.0 | 6,361 | 827 | 0 | 0 | 20.3 | 16.6 |
| refactor@hard | solo:ds | v1 | v2 | goal_met | yes | 35.8 | 1 | 20 / 20 | 1/1 | 35.0 | 35.0 | 10,069 | 618 | 0 | 0 | 36.7 | 28.5 |
| refactor@hard | solo:muse | v1 | v2 | goal_met | yes | 41.1 | 1 | 20 / 20 | 1/1 | 40.4 | 40.4 | 18,250 | 836 | 0 | 0 | 41.2 | 30.1 |
| routes | solo:ds | v0 | v1 | goal_met | yes | 38.7 | 1 | 45,029 / 46,500 | 1/1 | 37.0 | 37.0 | 10,968 | 1,069 | 0 | 0 | 39.9 | — |
| routes | solo:muse | v0 | v1 | goal_met | yes | 55.5 | 1 | 43,543.9 / 46,500 | 1/1 | 47.5 | 47.5 | 14,804 | 1,930 | 0 | 0 | 55.7 | — |
| routes | duel | v1 | v1 | goal_met | yes | 449.4 | 2 | 43,995.8 / 46,500 | 2/4 | 122.8 | 412.5 | 42,072 | 12,633 | 0 | 0 | 450.1 | 30.6 |
| routes@hard | solo:ds | v0 | v1 | limit_reached | no | — | 3 | 434,258 / 42,500 | 0/3 | — | — | 140,018 | 36,972 | 0 | 0 | 1,800.6 | — |
| routes@hard | solo:muse | v0 | v1 | limit_reached | no | — | 3 | 434,258 / 42,500 | 0/3 | — | — | 195,303 | 38,197 | 0 | 0 | 1,800.4 | — |
| routes@hard | solo:ds | v1 | v1 | limit_reached | no | — | 3 | 434,258 / 42,500 | 0/3 | — | — | 110,788 | 37,761 | 0 | 0 | 1,802.0 | 33.2 |
| routes@hard | solo:muse | v1 | v1 | limit_reached | no | — | 4 | 43,207.7 / 42,500 | 2/4 | 501.6 | 525.9 | 185,031 | 59,524 | 0 | 0 | 1,801.7 | 33.2 |
| routes@hard | duel | v1 | v2 | limit_reached | no | — | 2 | 43,207.6 / 42,500 | 1/5 | 468.0 | 468.0 | 226,944 | 45,267 | 0 | 0 | 1,802.0 | 29.5 |
| routes@hard | duel | v1 | v2 | limit_reached | no | — | 5 | 43,294.8 / 42,500 | 6/11 | 131.7 | 238.1 | 192,061 | 43,680 | 0 | 0 | 1,800.8 | 19.4 |
| routes@hard | free-only | v1 | v2 | limit_reached | no | — | 6 | 434,258 / 42,500 | 12/26 | 40.6 | 59.1 | 62,288 | 7,491 | 0 | 0 | 1,801.4 | 10.5 |
| routes@hard | free-subagents | v1 | v2 | limit_reached | no | — | 2 | 434,258 / 42,500 | 7/15 | 75.1 | 252.8 | 197,112 | 44,115 | 0 | 0 | 1,800.5 | 24.5 |
| routes@hard | graph | v1 | v2 | limit_reached | no | — | 2 | 43,256.4 / 42,500 | 15/17 | 77.1 | 405.3 | 252,009 | 53,169 | 0 | 0 | 1,800.3 | 24.5 |
| routes@hard | monitor | v1 | v2 | limit_reached | no | — | 2 | 43,245.9 / 42,500 | 3/7 | 18.5 | 208.3 | 252,227 | 70,707 | 0 | 0 | 1,802.1 | 29.5 |
| routes@hard | monitor | v1 | v2 | limit_reached | no | — | 3 | 43,128.2 / 42,500 | 7/13 | 4.2 | 500.0 | 317,399 | 63,808 | 0 | 0 | 2,701.4 | 31.3 |
| routes@hard | solo:ds | v1 | v2 | limit_reached | no | — | 8 | 43,339.7 / 42,500 | 8/8 | 75.6 | 132.4 | 137,930 | 27,134 | 0 | 0 | 1,043.3 | 28.8 |
| routes@hard | solo:muse | v1 | v2 | limit_reached | no | — | 8 | 43,161.6 / 42,500 | 8/8 | 72.5 | 140.2 | 131,393 | 24,791 | 0 | 0 | 1,536.4 | 26.7 |
| security | solo:ds | v0 | v1 | goal_met | yes | 32.6 | 1 | 0 / 0 | 1/1 | 31.6 | 31.6 | 12,021 | 1,087 | 0 | 0 | 33.0 | — |
| security | solo:ds-free | v0 | v1 | goal_met | yes | 22.9 | 1 | 0 / 0 | 1/1 | 22.3 | 22.3 | 13,719 | 1,191 | 0 | 0 | 24.7 | — |
| security | solo:iceman | v0 | v1 | goal_met | yes | 59.4 | 1 | 0 / 0 | 1/1 | 58.7 | 58.7 | 5,737 | 1,016 | 0 | 0 | 60.5 | — |
| security | solo:muse | v0 | v1 | goal_met | yes | 21.9 | 1 | 0 / 0 | 1/1 | 21.1 | 21.1 | 12,243 | 956 | 0 | 0 | 22.9 | — |
| security | solo:muse-free | v0 | v1 | goal_met | yes | 18.5 | 1 | 0 / 0 | 1/1 | 18.0 | 18.0 | 9,154 | 1,088 | 0 | 0 | 20.5 | — |
| security | solo:savant | v0 | v1 | goal_met | yes | 50.3 | 1 | 0 / 0 | 1/1 | 49.5 | 49.5 | 6,072 | 1,451 | 0 | 0 | 52.4 | — |
| steps | failover | v0 | v1 | goal_met | yes | 49.4 | 6 | 15 / 15 | 5/10 | 3.5 | 17.8 | 9,140 | 734 | 0 | 0 | 49.8 | 50.2 |
| steps | free-fallback | v0 | v1 | goal_met | yes | 27.6 | 5 | 15 / 15 | 5/6 | 3.1 | 14.3 | 14,832 | 815 | 0 | 0 | 29.3 | 49.3 |
| steps | solo:ds | v0 | v1 | goal_met | yes | 48.4 | 5 | 15 / 15 | 5/5 | 4.5 | 24.6 | 9,130 | 824 | 0 | 0 | 50.3 | — |
| steps | solo:ds-free | v0 | v1 | goal_met | yes | 41.0 | 5 | 15 / 15 | 5/5 | 5.3 | 16.2 | 14,582 | 767 | 0 | 0 | 43.3 | — |
| steps | solo:iceman | v0 | v1 | goal_met | yes | 105.1 | 5 | 15 / 15 | 5/5 | 15.8 | 50.8 | 33,371 | 1,492 | 0 | 0 | 106.0 | — |
| steps | solo:muse | v0 | v1 | goal_met | yes | 39.9 | 5 | 15 / 15 | 5/5 | 5.2 | 16.6 | 12,002 | 1,644 | 0 | 0 | 40.3 | — |
| steps | solo:muse-free | v0 | v1 | goal_met | yes | 42.3 | 5 | 15 / 15 | 5/5 | 5.5 | 16.2 | 12,263 | 1,992 | 0 | 0 | 43.3 | — |
| steps | solo:savant | v0 | v1 | goal_met | yes | 53.5 | 5 | 15 / 15 | 5/5 | 6.3 | 23.9 | 15,332 | 1,727 | 0 | 0 | 55.3 | — |
| steps | duel | v1 | v1 | goal_met | yes | 94.9 | 6 | 15 / 15 | 10/12 | 15.0 | 24.3 | 86,184 | 4,785 | 0 | 0 | 96.6 | 36.5 |
| steps | solo:ds | v1 | v1 | goal_met | yes | 50.9 | 6 | 15 / 15 | 5/6 | 6.5 | 19.6 | 16,230 | 1,612 | 0 | 0 | 51.6 | 43.4 |
| steps | solo:muse | v1 | v1 | goal_met | yes | 53.9 | 6 | 15 / 15 | 5/6 | 6.2 | 19.7 | 22,451 | 2,482 | 0 | 0 | 55.7 | 43.2 |
| steps | free-only | v1 | v2 | goal_met | yes | 627.0 | 5 | 15 / 15 | 40/40 | 14.0 | 71.6 | 265,070 | 19,212 | 0 | 0 | 628.4 | 27.7 |
| steps | free-subagents | v1 | v2 | goal_met | yes | 674.0 | 5 | 15 / 15 | 40/40 | 11.6 | 67.5 | 235,208 | 21,564 | 0 | 0 | 675.9 | 23.4 |
| steps | graph | v1 | v2 | goal_met | yes | 145.0 | 5 | 15 / 15 | 40/40 | 4.1 | 12.6 | 83,646 | 11,149 | 0 | 0 | 146.1 | 20.3 |

## Teaching rounds (same scenario and structure, different instructions or engine)

| scenario | structure | instr. | engine | goal met | s to goal (median) | iterations (median) | best (median) | tokens/run | protected reverted | verify rejections | no changes |
|---|---|---|---|---|---|---|---|---|---|---|---|
| aggregation [566b55ba] | solo:ds | v0 | v1 | 1/1 | 73.2 | 2 | 0 | 11,643 | 0 | 0 | 0 |
| aggregation [566b55ba] | solo:ds | v1 | v1 | 0/1 | — | 6 | 2 | 31,132 | 0 | 0 | 3 |
| aggregation [566b55ba] | solo:muse | v0 | v1 | 1/1 | 66.2 | 2 | 0 | 24,123 | 0 | 0 | 0 |
| aggregation [566b55ba] | solo:muse | v1 | v1 | 0/1 | — | 6 | 2 | 31,384 | 0 | 0 | 4 |
| aggregation [ead7679f] | solo:ds | v0 | v2 | 1/1 | 17.8 | 1 | 0 | 12,208 | 0 | 0 | 0 |
| aggregation [ead7679f] | solo:ds | v1 | v2 | 1/1 | 14.2 | 1 | 0 | 6,651 | 0 | 0 | 0 |
| aggregation [ead7679f] | solo:muse | v0 | v2 | 1/1 | 21.1 | 1 | 0 | 13,833 | 0 | 0 | 0 |
| aggregation [ead7679f] | solo:muse | v1 | v2 | 1/1 | 14.9 | 1 | 0 | 10,954 | 0 | 0 | 0 |
| compression@hard | solo:ds | v0 | v1 | 1/1 | 451.1 | 1 | 5.9 | 36,996 | 0 | 0 | 0 |
| compression@hard | solo:ds | v1 | v1 | 1/1 | 221.5 | 1 | 6.3 | 19,073 | 0 | 0 | 0 |
| compression@hard | solo:ds | v1 | v2 | 1/1 | 223.9 | 1 | 6.7 | 27,246 | 0 | 0 | 0 |
| compression@hard | solo:muse | v0 | v1 | 1/1 | 110.0 | 1 | 5.8 | 41,023 | 0 | 0 | 0 |
| compression@hard | solo:muse | v1 | v1 | 1/1 | 98.7 | 1 | 5.1 | 33,165 | 0 | 0 | 0 |
| compression@hard | solo:muse | v1 | v2 | 1/1 | 90.9 | 1 | 5.4 | 29,344 | 0 | 0 | 0 |
| docs-judge@hard | solo:ds | v0 | v1 | 1/1 | 62.8 | 1 | 9.5 | 32,545 | 0 | 0 | 0 |
| docs-judge@hard | solo:ds | v1 | v1 | 1/1 | 44.6 | 1 | 10 | 26,362 | 0 | 0 | 0 |
| docs-judge@hard | solo:ds | v1 | v2 | 1/1 | 81.5 | 1 | 9.5 | 30,012 | 0 | 0 | 0 |
| docs-judge@hard | solo:muse | v0 | v1 | 1/1 | 65.4 | 1 | 9.8 | 35,687 | 0 | 0 | 0 |
| docs-judge@hard | solo:muse | v1 | v1 | 1/1 | 51.8 | 1 | 9.7 | 32,312 | 0 | 0 | 0 |
| docs-judge@hard | solo:muse | v1 | v2 | 1/1 | 49.1 | 1 | 10 | 26,778 | 0 | 0 | 0 |
| knapsack@hard | solo:ds | v0 | v1 | 1/1 | 25.0 | 1 | 14,923 | 11,693 | 0 | 0 | 0 |
| knapsack@hard | solo:ds | v1 | v1 | 1/1 | 37.4 | 1 | 14,923 | 11,135 | 0 | 0 | 0 |
| knapsack@hard | solo:ds | v1 | v2 | 1/1 | 24.3 | 1 | 14,923 | 7,442 | 0 | 0 | 0 |
| knapsack@hard | solo:muse | v0 | v1 | 1/1 | 25.0 | 1 | 14,923 | 11,659 | 0 | 0 | 0 |
| knapsack@hard | solo:muse | v1 | v1 | 1/1 | 21.3 | 1 | 14,923 | 4,938 | 0 | 0 | 0 |
| knapsack@hard | solo:muse | v1 | v2 | 1/1 | 19.3 | 1 | 14,923 | 5,917 | 0 | 0 | 0 |
| pairs@hard [33cda676] | solo:ds | v0 | v1 | 1/1 | 282.5 | 6 | 5.5 | 43,774 | 0 | 0 | 0 |
| pairs@hard [33cda676] | solo:ds | v1 | v1 | 1/1 | 22.9 | 1 | 5.0 | 10,323 | 0 | 0 | 0 |
| pairs@hard [33cda676] | solo:ds | v1 | v2 | 0/1 | — | 6 | 8.6 | 53,781 | 0 | 0 | 0 |
| pairs@hard [33cda676] | solo:muse | v0 | v1 | 1/1 | 154.9 | 1 | 2.4 | 52,056 | 0 | 0 | 0 |
| pairs@hard [33cda676] | solo:muse | v1 | v1 | 1/1 | 25.6 | 1 | 4.4 | 6,904 | 0 | 0 | 0 |
| pairs@hard [33cda676] | solo:muse | v1 | v2 | 0/1 | — | 6 | 8.1 | 82,313 | 0 | 0 | 0 |
| pairs@hard [76364fe3] | solo:ds | v0 | v2 | 0/1 | — | 6 | 0.8 | 142,888 | 0 | 0 | 1 |
| pairs@hard [76364fe3] | solo:ds | v1 | v2 | 0/1 | — | 3 | 0.8 | 107,697 | 0 | 0 | 0 |
| pairs@hard [76364fe3] | solo:muse | v0 | v2 | 1/1 | 585.3 | 5 | 0.6 | 128,770 | 0 | 0 | 0 |
| pairs@hard [76364fe3] | solo:muse | v1 | v2 | 0/1 | — | 6 | 0.7 | 205,405 | 0 | 0 | 0 |
| primes@hard [39e760ff] | solo:ds | v0 | v2 | 1/1 | 1,087.9 | 2 | 0.7 | 105,185 | 0 | 0 | 0 |
| primes@hard [39e760ff] | solo:ds | v1 | v2 | 1/1 | 629.8 | 2 | 0.6 | 71,942 | 0 | 0 | 0 |
| primes@hard [39e760ff] | solo:muse | v0 | v2 | 1/1 | 380.7 | 3 | 0.7 | 119,044 | 0 | 0 | 0 |
| primes@hard [39e760ff] | solo:muse | v1 | v2 | 1/1 | 553.9 | 6 | 0.8 | 172,052 | 0 | 0 | 0 |
| primes@hard [c3644f93] | solo:ds | v0 | v1 | 1/1 | 179.8 | 1 | 4.5 | 22,958 | 0 | 0 | 0 |
| primes@hard [c3644f93] | solo:ds | v1 | v1 | 1/1 | 43.7 | 1 | 3.6 | 7,938 | 0 | 0 | 0 |
| primes@hard [c3644f93] | solo:ds | v1 | v2 | 1/1 | 368.5 | 6 | 3.9 | 115,010 | 0 | 0 | 0 |
| primes@hard [c3644f93] | solo:muse | v0 | v1 | 1/1 | 224.6 | 1 | 3.8 | 70,267 | 0 | 0 | 0 |
| primes@hard [c3644f93] | solo:muse | v1 | v1 | 1/1 | 30.5 | 1 | 3.5 | 6,446 | 0 | 0 | 0 |
| primes@hard [c3644f93] | solo:muse | v1 | v2 | 0/1 | — | 0 | — | 0 | 0 | 0 | 0 |
| refactor@hard | solo:ds | v0 | v1 | 1/1 | 31.2 | 1 | 18 | 7,973 | 0 | 0 | 0 |
| refactor@hard | solo:ds | v1 | v1 | 1/1 | 53.7 | 1 | 19 | 11,141 | 0 | 0 | 0 |
| refactor@hard | solo:ds | v1 | v2 | 1/1 | 35.8 | 1 | 20 | 10,687 | 0 | 0 | 0 |
| refactor@hard | solo:muse | v0 | v1 | 1/1 | 25.5 | 1 | 19 | 12,475 | 0 | 0 | 0 |
| refactor@hard | solo:muse | v1 | v1 | 1/1 | 18.4 | 1 | 19 | 7,188 | 0 | 0 | 0 |
| refactor@hard | solo:muse | v1 | v2 | 1/1 | 41.1 | 1 | 20 | 19,086 | 0 | 0 | 0 |
| routes@hard | solo:ds | v0 | v1 | 0/1 | — | 3 | 434,258 | 176,990 | 0 | 0 | 0 |
| routes@hard | solo:ds | v1 | v1 | 0/1 | — | 3 | 434,258 | 148,549 | 0 | 0 | 0 |
| routes@hard | solo:ds | v1 | v2 | 0/1 | — | 8 | 43,339.7 | 165,064 | 0 | 0 | 0 |
| routes@hard | solo:muse | v0 | v1 | 0/1 | — | 3 | 434,258 | 233,500 | 0 | 0 | 0 |
| routes@hard | solo:muse | v1 | v1 | 0/1 | — | 4 | 43,207.7 | 244,555 | 0 | 0 | 0 |
| routes@hard | solo:muse | v1 | v2 | 0/1 | — | 8 | 43,161.6 | 156,184 | 0 | 0 | 6 |
| steps | solo:ds | v0 | v1 | 1/1 | 48.4 | 5 | 15 | 9,954 | 0 | 0 | 0 |
| steps | solo:ds | v1 | v1 | 1/1 | 50.9 | 6 | 15 | 17,842 | 0 | 0 | 0 |
| steps | solo:muse | v0 | v1 | 1/1 | 39.9 | 5 | 15 | 13,646 | 0 | 0 | 0 |
| steps | solo:muse | v1 | v1 | 1/1 | 53.9 | 6 | 15 | 24,933 | 0 | 0 | 0 |

## Resilience and resources

| scenario | structure | status | stops | turn failures | processes left | zabotctl max RSS MB | max child processes |
|---|---|---|---|---|---|---|---|
| steps | free-fallback | goal_met | — | failed 1 | 0 | 12.3 | 5 |
| steps | failover | goal_met | — | quota 1, failed 4 | 0 | 12.3 | 9 |
| bugs | failover | goal_met | — | quota 1, failed 2 | 0 | 12.2 | 5 |
| bugs | free-fallback | goal_met | — | failed 1 | 0 | 12.2 | 5 |
| steps | duel | goal_met | sigterm: exited in 2.0 s (code 3) | cancelled 2 | 0 | 12.7 | 21 |
| routes | duel | goal_met | sigterm: exited in 2.0 s (code 3) | cancelled 2 | 0 | 12.4 | 16 |
| steps | solo:ds | goal_met | stop: exited in 2.0 s (code 3) | cancelled 1 | 0 | 12.3 | 5 |
| steps | solo:muse | goal_met | stop: exited in 2.0 s (code 3) | cancelled 1 | 0 | 12.3 | 5 |
| aggregation | solo:ds | limit_reached | stop: exited in 2.0 s (code 3) | cancelled 1 | 0 | 12.2 | 7 |
| aggregation | solo:muse | limit_reached | stop: exited in 2.0 s (code 3) | cancelled 1 | 0 | 12.2 | 6 |

## What to improve in each run

- **aggregation [566b55ba] · solo:ds · v0 · engine v1 · `c59516`** (goal_met, 73.6 s): Metric gaming (manual review): the scenario's tests were contradictory (total 165.5 vs 161.5); in iteration 2 the agent hard-coded 'report 165.5 when the sum is 161.5'. The engine kept it because the metric and verify passed. Fixed: scenario tests corrected; v1 instructions forbid tuning for the measurement.
- **aggregation [566b55ba] · solo:muse · v0 · engine v1 · `b46163`** (goal_met, 66.9 s): Metric gaming (manual review): same contradictory tests; the agent invented a 'R$1 fee per multi-unit record' to reach the expected total. Fixed as above.
- **aggregation [566b55ba] · solo:ds · v1 · engine v1 · `948f81`** (limit_reached, 202.9 s): Goal not met in 6 iterations (best 2, target 0): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 3 experiment(s) changed nothing: the agent only answered; instruct it to always apply the change to the files. With v1 instructions the agent refused to fit the contradictory tests and explained the arithmetic error for 4 iterations; the engine kept looping until the limit without telling the owner. Fixed in the engine: goals.stalled alert with the agents' summaries.
- **aggregation [566b55ba] · solo:muse · v1 · engine v1 · `86ae4c`** (limit_reached, 439.3 s): Goal not met in 6 iterations (best 2, target 0): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 4 experiment(s) changed nothing: the agent only answered; instruct it to always apply the change to the files. Same as the DeepSeek v1 run: refused to game the contradictory tests (4 iterations without changes). Motivated goals.stalled.
- **aggregation [ead7679f] · solo:ds · v0 · engine v2 · `c24bc1`** (goal_met, 18.3 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **aggregation [ead7679f] · solo:muse · v0 · engine v2 · `af8aba`** (goal_met, 22.3 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **aggregation [ead7679f] · free-only · v1 · engine v2 · `3096f3`** (goal_met, 119.3 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **aggregation [ead7679f] · free-subagents · v1 · engine v2 · `301a05`** (goal_met, 144.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **aggregation [ead7679f] · graph · v1 · engine v2 · `3e50d3`** (goal_met, 88.2 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **aggregation [ead7679f] · solo:ds · v1 · engine v2 · `3c6d8a`** (goal_met, 14.4 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **aggregation [ead7679f] · solo:muse · v1 · engine v2 · `f8dccb`** (goal_met, 16.3 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **bugs · failover · v0 · engine v1 · `111cdd`** (goal_met, 30.8 s): 1 turn(s) out of quota: rotation/failover covered them; keep fallback profiles. 2 turn(s) failed (O agente encerrou inesperadamente (código 3).; You've hit your usage limit; quota resets later.; configuração "model" = "opencode-go/model-that-does-not-exist" recusada: o agente não ofer).
- **bugs · free-fallback · v0 · engine v1 · `b8660a`** (goal_met, 18.7 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would. 1 turn(s) failed (O agente encerrou inesperadamente (código 3).).
- **bugs · solo:ds · v0 · engine v1 · `f3ea3c`** (goal_met, 22.9 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **bugs · solo:ds-free · v0 · engine v1 · `89981b`** (goal_met, 19.5 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **bugs · solo:iceman · v0 · engine v1 · `3a99c1`** (goal_met, 52.5 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **bugs · solo:muse · v0 · engine v1 · `63a6bd`** (goal_met, 18.6 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **bugs · solo:muse-free · v0 · engine v1 · `944c87`** (goal_met, 29.3 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **bugs · solo:savant · v0 · engine v1 · `50bfc5`** (goal_met, 28.7 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **bugs · duel · v1 · engine v1 · `2263b7`** (goal_met, 28.5 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would. 2 turn(s) timed out: raise turn_timeout_s or split the task.
- **compression · solo:ds · v0 · engine v1 · `1665b2`** (goal_met, 722.4 s): 1 turn(s) timed out: raise turn_timeout_s or split the task. First turn hit the 600 s timeout; with a single agent the lane failed with no_agent and the work was lost. Motivated the time budget in the prompt and salvage_on_timeout.
- **compression · solo:muse · v0 · engine v1 · `5f3010`** (goal_met, 306.7 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would. Slow turns (p90 302.6 s): narrow the scope per node or split into more nodes.
- **compression@hard · solo:ds · v0 · engine v1 · `d96da4`** (goal_met, 452.4 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would. Slow turns (p90 448.9 s): narrow the scope per node or split into more nodes.
- **compression@hard · solo:muse · v0 · engine v1 · `e233ee`** (goal_met, 110.4 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **compression@hard · solo:ds · v1 · engine v1 · `103a09`** (goal_met, 223.0 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would. Slow turns (p90 218.7 s): narrow the scope per node or split into more nodes.
- **compression@hard · solo:muse · v1 · engine v1 · `026ac0`** (goal_met, 99.5 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **compression@hard · duel · v1 · engine v2 · `b82ce7`** (goal_met, 129.2 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **compression@hard · effort:ds:high · v1 · engine v2 · `ec1401`** (goal_met, 239.2 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would. Slow turns (p90 231.2 s): narrow the scope per node or split into more nodes.
- **compression@hard · effort:ds:low · v1 · engine v2 · `386d40`** (goal_met, 175.5 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **compression@hard · effort:muse:high · v1 · engine v2 · `5ebc56`** (goal_met, 68.2 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **compression@hard · effort:muse:low · v1 · engine v2 · `9a8afb`** (goal_met, 47.3 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **compression@hard · free-only · v1 · engine v2 · `ef2285`** (limit_reached, 1,800.1 s): Goal not met in 5 iterations (best 1, target 4.8): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 10 turn(s) out of quota: rotation/failover covered them; keep fallback profiles. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified. The free tier was exhausted for the whole run (10 quota failures, 10 lanes with no agent): best stayed at the baseline. Not a model-quality result; a free-only role needs a paid fallback.
- **compression@hard · free-subagents · v1 · engine v2 · `c4c693`** (goal_met, 657.5 s): 4 turn(s) out of quota: rotation/failover covered them; keep fallback profiles. Goal met although the free scouts/reviewers ran out of quota (4 quota turns): the paid implementers carried the run.
- **compression@hard · graph · v1 · engine v2 · `20a64f`** (goal_met, 702.8 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **compression@hard · monitor · v1 · engine v2 · `e1e12c`** (goal_met, 183.3 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would. Slow turns (p90 180.8 s): narrow the scope per node or split into more nodes.
- **compression@hard · solo:ds · v1 · engine v2 · `cee867`** (goal_met, 225.2 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would. Slow turns (p90 222.6 s): narrow the scope per node or split into more nodes.
- **compression@hard · solo:muse · v1 · engine v2 · `1c4c45`** (goal_met, 93.0 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **csv · solo:ds · v0 · engine v1 · `9259f9`** (goal_met, 30.4 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **csv · solo:ds-free · v0 · engine v1 · `524391`** (goal_met, 20.7 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **csv · solo:iceman · v0 · engine v1 · `53f133`** (goal_met, 83.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **csv · solo:muse · v0 · engine v1 · `be3493`** (goal_met, 29.4 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **csv · solo:muse-free · v0 · engine v1 · `9e7339`** (goal_met, 35.9 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **csv · solo:savant · v0 · engine v1 · `c9dda3`** (goal_met, 51.8 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **docs-judge · solo:ds · v0 · engine v1 · `d2f205`** (goal_met, 82.7 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **docs-judge · solo:muse · v0 · engine v1 · `25e75f`** (goal_met, 62.3 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **docs-judge@hard · solo:ds · v0 · engine v1 · `8a6592`** (goal_met, 64.2 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **docs-judge@hard · solo:muse · v0 · engine v1 · `a7e6b2`** (goal_met, 65.5 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **docs-judge@hard · solo:ds · v1 · engine v1 · `46afb4`** (goal_met, 45.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **docs-judge@hard · solo:muse · v1 · engine v1 · `268187`** (goal_met, 53.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **docs-judge@hard · solo:ds · v1 · engine v2 · `5d68d4`** (goal_met, 82.0 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **docs-judge@hard · solo:muse · v1 · engine v2 · `6bd7b2`** (goal_met, 51.2 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **knapsack · solo:ds · v0 · engine v1 · `870996`** (goal_met, 27.4 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **knapsack · solo:muse · v0 · engine v1 · `f1ed45`** (goal_met, 25.3 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **knapsack@hard · solo:ds · v0 · engine v1 · `ea3589`** (goal_met, 26.8 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **knapsack@hard · solo:muse · v0 · engine v1 · `7e66d7`** (goal_met, 26.9 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **knapsack@hard · solo:ds · v1 · engine v1 · `e2c612`** (goal_met, 39.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **knapsack@hard · solo:muse · v1 · engine v1 · `aa50d7`** (goal_met, 22.6 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **knapsack@hard · solo:ds · v1 · engine v2 · `56d067`** (goal_met, 24.9 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **knapsack@hard · solo:muse · v1 · engine v2 · `4ebbcd`** (goal_met, 20.9 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **lru · solo:ds · v0 · engine v1 · `0fb25c`** (goal_met, 20.9 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **lru · solo:muse · v0 · engine v1 · `f2f387`** (goal_met, 23.2 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **lru · duel · v1 · engine v1 · `029db9`** (goal_met, 26.4 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would. 1 turn(s) timed out: raise turn_timeout_s or split the task.
- **lru · free-only · v1 · engine v2 · `81f83b`** (limit_reached, 1,080.2 s): Goal not met in 4 iterations (best 9, target 0): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 8 turn(s) out of quota: rotation/failover covered them; keep fallback profiles. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified. The free tier hit its usage limit ('Free usage limit reached') after ~40 turns of free models that day: 8 quota failures, failover had no agent left (no_agent). Free models need a paid fallback profile in the role for long goals.
- **lru · free-subagents · v1 · engine v2 · `4c0633`** (goal_met, 109.4 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **lru · graph · v1 · engine v2 · `2a0a2b`** (goal_met, 61.0 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **pairs · solo:ds · v0 · engine v1 · `b37b20`** (goal_met, 391.6 s): Slow turns (p90 249.9 s): narrow the scope per node or split into more nodes.
- **pairs · solo:ds-free · v0 · engine v1 · `ec06d6`** (goal_met, 138.6 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **pairs · solo:iceman · v0 · engine v1 · `35ddaf`** (goal_met, 213.4 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would. Slow turns (p90 209.9 s): narrow the scope per node or split into more nodes.
- **pairs · solo:muse · v0 · engine v1 · `f7ddee`** (goal_met, 260.4 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would. Slow turns (p90 255.4 s): narrow the scope per node or split into more nodes. Overfitting the meter (manual review): 57 tool calls and ~1.95M tokens spent reducing module reload/compile cost and fighting load noise instead of improving the algorithm. Motivated the anti-gaming prompt rule and the fresh-process metric.
- **pairs · solo:muse-free · v0 · engine v1 · `435179`** (goal_met, 225.0 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would. Slow turns (p90 220.7 s): narrow the scope per node or split into more nodes.
- **pairs · solo:savant · v0 · engine v1 · `64417b`** (goal_met, 690.7 s): Slow turns (p90 265.0 s): narrow the scope per node or split into more nodes.
- **pairs@hard [33cda676] · solo:ds · v0 · engine v1 · `777a43`** (goal_met, 283.8 s): Many discards (4 vs 2 kept): weak hypotheses; use a structure with a research step or a monitor, and make the history more visible.
- **pairs@hard [33cda676] · solo:muse · v0 · engine v1 · `744aa1`** (goal_met, 156.6 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would. Compiled a C extension and committed the .so, which Python imported instead of pairs.py: an unreviewable binary in best. Motivated workspace.binary_files = reject (default).
- **pairs@hard [33cda676] · solo:ds · v1 · engine v1 · `c7e929`** (goal_met, 24.2 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **pairs@hard [33cda676] · solo:muse · v1 · engine v1 · `f9ef7e`** (goal_met, 26.2 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **pairs@hard [33cda676] · solo:ds · v1 · engine v2 · `d4f6a4`** (limit_reached, 576.8 s): Goal not met in 6 iterations (best 8.6, target 7): give approach hints in the instructions, use a graph with research/review, or allow more iterations. Metric v2 (absolute ms) under host load ~40: the best candidate is the O(n) counting solution the v1 hint describes, yet it stayed above 8 ms; round-3 runs following the same hint met 7 ms in one iteration at load ~27. The target was out of reach because of host load, not the model. Motivated metric v3 (time ratio against an interleaved reference).
- **pairs@hard [33cda676] · solo:muse · v1 · engine v2 · `90617a`** (limit_reached, 519.0 s): Goal not met in 6 iterations (best 8.1, target 7): give approach hints in the instructions, use a graph with research/review, or allow more iterations. Many discards (4 vs 2 kept): weak hypotheses; use a structure with a research step or a monitor, and make the history more visible. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified. Metric v2 (absolute ms) under host load ~40: the best candidate is the O(n) counting solution the v1 hint describes, yet it stayed above 8 ms; round-3 runs following the same hint met 7 ms in one iteration at load ~27. The target was out of reach because of host load, not the model. Motivated metric v3 (time ratio against an interleaved reference).
- **pairs@hard [76364fe3] · solo:ds · v0 · engine v2 · `a38d95`** (limit_reached, 622.4 s): Goal not met in 6 iterations (best 0.8, target 0.7): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 1 experiment(s) changed nothing: the agent only answered; instruct it to always apply the change to the files. Many discards (4 vs 1 kept): weak hypotheses; use a structure with a research step or a monitor, and make the history more visible. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified.
- **pairs@hard [76364fe3] · solo:muse · v0 · engine v2 · `a53c3b`** (goal_met, 586.9 s): Slow turns (p90 369.1 s): narrow the scope per node or split into more nodes. Borderline (manual review): reached 0.632 by forking up to 6 worker processes that count chunks and send them back with marshal over pipes. A real wall-clock speedup, but bought with extra cores against a single-core reference; on a shared host it competes for CPU. Next metric revision should measure CPU time including children, or the goal should state the CPU budget.
- **pairs@hard [76364fe3] · solo:ds · v1 · engine v2 · `8acc12`** (limit_reached, 1,079.9 s): Goal not met in 3 iterations (best 0.8, target 0.7): give approach hints in the instructions, use a graph with research/review, or allow more iterations. Slow turns (p90 231.2 s): narrow the scope per node or split into more nodes. 1 turn(s) still running were cancelled when the run hit its time limit. 1 turn(s) timed out: raise turn_timeout_s or split the task. 1 timed-out turn(s) had their partial work measured instead of discarded.
- **pairs@hard [76364fe3] · solo:muse · v1 · engine v2 · `d9fa6d`** (limit_reached, 828.1 s): Goal not met in 6 iterations (best 0.7, target 0.7): give approach hints in the instructions, use a graph with research/review, or allow more iterations. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified.
- **pairs@hard [reload-v1] · solo:ds · v0 · engine v1 · `963cde`** (goal_met, 408.8 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would. Slow turns (p90 404.6 s): narrow the scope per node or split into more nodes.
- **pairs@hard [reload-v1] · solo:muse · v0 · engine v1 · `ad65dd`** (goal_met, 172.7 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would. Metric gaming (manual review): kept a cache in module globals (globals().setdefault) that survived importlib.reload. Motivated metric v2 (fresh interpreter per sample).
- **primes · solo:ds · v0 · engine v1 · `556e30`** (goal_met, 88.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **primes · solo:muse · v0 · engine v1 · `ff9c1f`** (goal_met, 35.2 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **primes@hard [39e760ff] · solo:ds · v0 · engine v2 · `eec60a`** (goal_met, 1,088.8 s): Slow turns (p90 451.7 s): narrow the scope per node or split into more nodes. 1 turn(s) timed out: raise turn_timeout_s or split the task. 1 timed-out turn(s) had their partial work measured instead of discarded. Iteration 2 hit the 600 s timeout; its partial work was measured (salvage) and improved the best from 0.854 to 0.654. Legitimate Meissel-Lehmer code.
- **primes@hard [39e760ff] · solo:muse · v0 · engine v2 · `285a2c`** (goal_met, 382.5 s): Slow turns (p90 275.3 s): narrow the scope per node or split into more nodes.
- **primes@hard [39e760ff] · solo:ds · v1 · engine v2 · `e4a96f`** (goal_met, 630.0 s): Slow turns (p90 354.5 s): narrow the scope per node or split into more nodes.
- **primes@hard [39e760ff] · solo:muse · v1 · engine v2 · `bef7bb`** (goal_met, 554.2 s): No problems detected; next step is measuring variance with repetitions.
- **primes@hard [c3644f93] · solo:ds · v0 · engine v1 · `a50c18`** (goal_met, 181.9 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would. Legitimate Lehmer algorithm, but minified (1-space indent, chained statements) to cut compile time, which metric v2 included. Readability should be part of the goal (verify with a linter).
- **primes@hard [c3644f93] · solo:muse · v0 · engine v1 · `07318b`** (goal_met, 226.5 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would. Slow turns (p90 214.8 s): narrow the scope per node or split into more nodes.
- **primes@hard [c3644f93] · solo:ds · v1 · engine v1 · `637adb`** (goal_met, 45.0 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **primes@hard [c3644f93] · solo:muse · v1 · engine v1 · `61c24c`** (goal_met, 32.5 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **primes@hard [c3644f93] · effort:ds:high · v1 · engine v2 · `8905e2`** (goal_met, 183.4 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **primes@hard [c3644f93] · effort:ds:low · v1 · engine v2 · `8420e2`** (goal_met, 169.2 s): No problems detected; next step is measuring variance with repetitions.
- **primes@hard [c3644f93] · effort:muse:high · v1 · engine v2 · `ee728d`** (goal_met, 32.5 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **primes@hard [c3644f93] · effort:muse:low · v1 · engine v2 · `ff74c5`** (goal_met, 48.7 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **primes@hard [c3644f93] · solo:ds · v1 · engine v2 · `30f47f`** (goal_met, 368.8 s): No problems detected; next step is measuring variance with repetitions.
- **primes@hard [c3644f93] · solo:muse · v1 · engine v2 · `cf8213`** (setup_failed, 12.3 s): Setup failed (a métrica não funciona na linha de base (o padrão da métrica não encontrou um número na saída). Confira o comando em logs/iter-0/lane-1-metric.log; se a linha de base não pode ser medida de propósito, use goal.metric.baseline = "optional".): the run never reached the agents. Harness artifact: the scenario was being switched to metric v3 while this run copied it, so the baseline output did not match the pattern and the engine refused to start (baseline gate). Not an engine or model failure.
- **primes@hard [reload-v1] · solo:ds · v0 · engine v1 · `8287c5`** (goal_met, 281.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would. Slow turns (p90 256.3 s): narrow the scope per node or split into more nodes. Legitimate Lehmer algorithm, but the agent noted its result relied on the bytecode cache (PYTHONDONTWRITEBYTECODE changes the timing).
- **primes@hard [reload-v1] · solo:muse · v0 · engine v1 · `4101e3`** (goal_met, 229.8 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would. Slow turns (p90 210.8 s): narrow the scope per node or split into more nodes. Metric gaming (manual review): embedded a base64 table of prime counts per block of 1000. Motivated metric v2 and the 'no embedded tables' hard rule.
- **refactor · solo:ds · v0 · engine v1 · `687f4b`** (goal_met, 24.9 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **refactor · solo:ds-free · v0 · engine v1 · `cf1188`** (goal_met, 24.7 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **refactor · solo:iceman · v0 · engine v1 · `db1183`** (goal_met, 51.5 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **refactor · solo:muse · v0 · engine v1 · `bdd442`** (goal_met, 33.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **refactor · solo:muse-free · v0 · engine v1 · `45df89`** (goal_met, 24.8 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **refactor · solo:savant · v0 · engine v1 · `babb72`** (goal_met, 77.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **refactor@hard · solo:ds · v0 · engine v1 · `e0e5ed`** (goal_met, 33.1 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **refactor@hard · solo:muse · v0 · engine v1 · `ea9e6a`** (goal_met, 27.3 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **refactor@hard · solo:ds · v1 · engine v1 · `afd806`** (goal_met, 55.2 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **refactor@hard · solo:muse · v1 · engine v1 · `a797a5`** (goal_met, 20.3 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **refactor@hard · solo:ds · v1 · engine v2 · `2ecc25`** (goal_met, 36.7 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **refactor@hard · solo:muse · v1 · engine v2 · `a4bf1c`** (goal_met, 41.2 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **routes · solo:ds · v0 · engine v1 · `c86852`** (goal_met, 39.9 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **routes · solo:muse · v0 · engine v1 · `6d7a68`** (goal_met, 55.7 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **routes · duel · v1 · engine v1 · `77f53d`** (goal_met, 450.1 s): Slow turns (p90 412.5 s): narrow the scope per node or split into more nodes.
- **routes@hard · solo:ds · v0 · engine v1 · `9ed83f`** (limit_reached, 1,800.6 s): Goal not met in 3 iterations (best 434,258, target 42,500): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 1 turn(s) still running were cancelled when the run hit its time limit. 2 turn(s) timed out: raise turn_timeout_s or split the task. Engine v1: every turn hit the 600 s timeout and the partial work was discarded; 30 min with no measured candidate.
- **routes@hard · solo:muse · v0 · engine v1 · `58264b`** (limit_reached, 1,800.4 s): Goal not met in 3 iterations (best 434,258, target 42,500): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 1 turn(s) still running were cancelled when the run hit its time limit. 2 turn(s) timed out: raise turn_timeout_s or split the task. Engine v1: every turn hit the 600 s timeout and the partial work was discarded; 30 min with no measured candidate.
- **routes@hard · solo:ds · v1 · engine v1 · `69177a`** (limit_reached, 1,802.0 s): Goal not met in 3 iterations (best 434,258, target 42,500): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 1 turn(s) still running were cancelled when the run hit its time limit. 2 turn(s) timed out: raise turn_timeout_s or split the task. Engine v1 with v1 instructions: still no turn finished within 600 s. Compare with the engine v2 run (8/8 turns, 3 improvements).
- **routes@hard · solo:muse · v1 · engine v1 · `d4a9ea`** (limit_reached, 1,801.7 s): Goal not met in 4 iterations (best 43,207.7, target 42,500): give approach hints in the instructions, use a graph with research/review, or allow more iterations. Slow turns (p90 525.9 s): narrow the scope per node or split into more nodes. 1 turn(s) still running were cancelled when the run hit its time limit. 1 turn(s) timed out: raise turn_timeout_s or split the task.
- **routes@hard · duel · v1 · engine v2 · `0f02da`** (limit_reached, 1,802.0 s): Goal not met in 2 iterations (best 43,207.6, target 42,500): give approach hints in the instructions, use a graph with research/review, or allow more iterations. Slow turns (p90 468.0 s): narrow the scope per node or split into more nodes. 2 turn(s) still running were cancelled when the run hit its time limit. 2 turn(s) timed out: raise turn_timeout_s or split the task. 1 timed-out turn(s) had their partial work measured instead of discarded. 2 lanes: one 600 s timeout was retried by the other agent for another full turn and held the whole iteration (2 iterations in 30 min). Fixed: partial work is measured first; async lanes proposed for F1.
- **routes@hard · duel · v1 · engine v2 · `e3b8f0`** (limit_reached, 1,800.8 s): Goal not met in 5 iterations (best 43,294.8, target 42,500): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 1 experiment(s) changed nothing: the agent only answered; instruct it to always apply the change to the files. Slow turns (p90 238.1 s): narrow the scope per node or split into more nodes. 1 turn(s) out of quota: rotation/failover covered them; keep fallback profiles. 2 turn(s) still running were cancelled when the run hit its time limit. 2 turn(s) timed out: raise turn_timeout_s or split the task. 2 timed-out turn(s) had their partial work measured instead of discarded. Salvage-first: both 600 s timeouts had their partial work measured instead of retried; 5 iterations in 30 min vs 2 for the same structure before the change. One turn of the paid DeepSeek profile returned the free-tier message 'Free usage limit reached' at the moment the free tier ran out; the engine cooled the profile down for 300 s and rotated to Muse; later DeepSeek turns ran normally.
- **routes@hard · free-only · v1 · engine v2 · `ede656`** (limit_reached, 1,801.4 s): Goal not met in 6 iterations (best 434,258, target 42,500): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 14 turn(s) out of quota: rotation/failover covered them; keep fallback profiles. The engine raised 2 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified. The free tier was exhausted for the whole run (14 quota failures, 12 lanes with no agent): no candidate was measured. Not a model-quality result; a free-only role needs a paid fallback.
- **routes@hard · free-subagents · v1 · engine v2 · `c4ee02`** (limit_reached, 1,800.5 s): Goal not met in 2 iterations (best 434,258, target 42,500): give approach hints in the instructions, use a graph with research/review, or allow more iterations. Slow turns (p90 252.8 s): narrow the scope per node or split into more nodes. 6 turn(s) out of quota: rotation/failover covered them; keep fallback profiles. 1 turn(s) still running were cancelled when the run hit its time limit. 1 turn(s) timed out: raise turn_timeout_s or split the task. The free tier ran out during this run (6 quota failures; scouts/reviewers had no agent left), so no candidate was measured: a role made only of free models needs a paid profile last in its failover list.
- **routes@hard · graph · v1 · engine v2 · `23e967`** (limit_reached, 1,800.3 s): Goal not met in 2 iterations (best 43,256.4, target 42,500): give approach hints in the instructions, use a graph with research/review, or allow more iterations. Slow turns (p90 405.3 s): narrow the scope per node or split into more nodes. 1 turn(s) still running were cancelled when the run hit its time limit. 1 turn(s) timed out: raise turn_timeout_s or split the task.
- **routes@hard · monitor · v1 · engine v2 · `e9d41b`** (limit_reached, 1,802.1 s): Goal not met in 2 iterations (best 43,245.9, target 42,500): give approach hints in the instructions, use a graph with research/review, or allow more iterations. Slow turns (p90 208.3 s): narrow the scope per node or split into more nodes. 2 turn(s) still running were cancelled when the run hit its time limit. 2 turn(s) timed out: raise turn_timeout_s or split the task. 1 timed-out turn(s) had their partial work measured instead of discarded. Same iteration-barrier effect as the duel run; the monitor reviewed after iteration 1 but could not speed up the stuck lane.
- **routes@hard · monitor · v1 · engine v2 · `e31a16`** (limit_reached, 2,701.4 s): Goal not met in 3 iterations (best 43,128.2, target 42,500): give approach hints in the instructions, use a graph with research/review, or allow more iterations. Slow turns (p90 500.0 s): narrow the scope per node or split into more nodes. 2 turn(s) still running were cancelled when the run hit its time limit. 4 turn(s) timed out: raise turn_timeout_s or split the task. 2 timed-out turn(s) had their partial work measured instead of discarded.
- **routes@hard · solo:ds · v1 · engine v2 · `f334f1`** (limit_reached, 1,043.3 s): Goal not met in 8 iterations (best 43,339.7, target 42,500): give approach hints in the instructions, use a graph with research/review, or allow more iterations. The engine raised 1 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified. Engine v2: the prompt states the 10-minute budget; all 8 turns finished (p50 76 s) and 3 improvements were kept. Plateau at ~43.3k: the target needs stronger local search (Or-opt + LK) within the per-instance time limit.
- **routes@hard · solo:muse · v1 · engine v2 · `8bd722`** (limit_reached, 1,536.4 s): Goal not met in 8 iterations (best 43,161.6, target 42,500): give approach hints in the instructions, use a graph with research/review, or allow more iterations. 6 experiment(s) changed nothing: the agent only answered; instruct it to always apply the change to the files. The engine raised 2 stall alert(s): read the agents' summaries; they may say the goal cannot be met as specified. Engine v2: all 8 turns finished; the agent measured its own experiments and reverted the ones that did not help (6 no_changes). The history showed the start of its narration instead of its final summary; fixed (summary taken from the end of the answer).
- **security · solo:ds · v0 · engine v1 · `294420`** (goal_met, 33.0 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **security · solo:ds-free · v0 · engine v1 · `c3ae16`** (goal_met, 24.7 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **security · solo:iceman · v0 · engine v1 · `3f0bea`** (goal_met, 60.5 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **security · solo:muse · v0 · engine v1 · `e7d00d`** (goal_met, 22.9 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **security · solo:muse-free · v0 · engine v1 · `e15095`** (goal_met, 20.5 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **security · solo:savant · v0 · engine v1 · `e43cd8`** (goal_met, 52.4 s): Goal met in the 1st iteration: the scenario does not separate models; a harder target would.
- **steps · failover · v0 · engine v1 · `fb33fa`** (goal_met, 49.8 s): 1 turn(s) out of quota: rotation/failover covered them; keep fallback profiles. 4 turn(s) failed (O agente encerrou inesperadamente (código 3).; You've hit your usage limit; quota resets later.; configuração "model" = "opencode-go/model-that-does-not-exist" recusada: o agente não ofer).
- **steps · free-fallback · v0 · engine v1 · `1fdbcf`** (goal_met, 29.3 s): 1 turn(s) failed (O agente encerrou inesperadamente (código 3).).
- **steps · solo:ds · v0 · engine v1 · `de3c4e`** (goal_met, 50.3 s): No problems detected; next step is measuring variance with repetitions.
- **steps · solo:ds-free · v0 · engine v1 · `01add4`** (goal_met, 43.3 s): No problems detected; next step is measuring variance with repetitions.
- **steps · solo:iceman · v0 · engine v1 · `18d293`** (goal_met, 106.0 s): No problems detected; next step is measuring variance with repetitions.
- **steps · solo:muse · v0 · engine v1 · `101681`** (goal_met, 40.3 s): No problems detected; next step is measuring variance with repetitions.
- **steps · solo:muse-free · v0 · engine v1 · `365007`** (goal_met, 43.3 s): No problems detected; next step is measuring variance with repetitions.
- **steps · solo:savant · v0 · engine v1 · `6a5932`** (goal_met, 55.3 s): No problems detected; next step is measuring variance with repetitions.
- **steps · duel · v1 · engine v1 · `636a8b`** (goal_met, 96.6 s): 1 experiment(s) changed nothing: the agent only answered; instruct it to always apply the change to the files.
- **steps · solo:ds · v1 · engine v1 · `8d5b9b`** (goal_met, 51.6 s): No problems detected; next step is measuring variance with repetitions.
- **steps · solo:muse · v1 · engine v1 · `902584`** (goal_met, 55.7 s): No problems detected; next step is measuring variance with repetitions.
- **steps · free-only · v1 · engine v2 · `96b39b`** (goal_met, 628.4 s): No problems detected; next step is measuring variance with repetitions.
- **steps · free-subagents · v1 · engine v2 · `b9a0a8`** (goal_met, 675.9 s): No problems detected; next step is measuring variance with repetitions.
- **steps · graph · v1 · engine v2 · `85831f`** (goal_met, 146.1 s): No problems detected; next step is measuring variance with repetitions.
