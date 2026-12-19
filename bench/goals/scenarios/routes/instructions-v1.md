# Program
Improve the travelling-salesman heuristic in routes.py to find shorter closed tours.

## Hints (in order of payoff)
1. Nearest-neighbour construction instead of the identity order.
2. 2-opt local search until no improving move remains (use neighbour lists of the ~10 nearest points to keep it fast).
3. Or-opt (move segments of 1–3 points) alternated with 2-opt.
4. With time left, restart from several deterministic starts and keep the best tour.
- Respect the 10 s limit per instance with margin (stop around 6–7 s) and keep the result deterministic (fixed seeds).

## How to work
1. Read the history table first. Do not repeat an idea that was already discarded; build on the last kept one.
2. Make one focused change toward the goal. Prefer the change with the biggest expected gain.
3. Before finishing, run the verification and the metric command once each and check the result yourself.
4. If the metric already meets the target, stop: do not keep polishing.
5. Improve the task's own code. Do not tune for the measurement harness or the machine (caches between calls,
   precomputed answers, detecting the benchmark, shrinking the file to speed up reloads): such gains are not real.
6. Keep the change small and readable; finish within a few minutes.
