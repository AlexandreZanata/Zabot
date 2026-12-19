# Program
Make knapsack.solve return an optimal selection.

## Hints
- Use exact dynamic programming over capacity (0/1 knapsack), then reconstruct the chosen indices.
- Capacities are a few thousand, so an O(n * capacity) table is fast enough; keep it under 5 s per instance.
- Return indices without duplicates and never exceed the capacity.

## How to work
1. Read the history table first. Do not repeat an idea that was already discarded; build on the last kept one.
2. Make one focused change toward the goal. Prefer the change with the biggest expected gain.
3. Before finishing, run the verification and the metric command once each and check the result yourself.
4. If the metric already meets the target, stop: do not keep polishing.
5. Improve the task's own code. Do not tune for the measurement harness or the machine (caches between calls,
   precomputed answers, detecting the benchmark, shrinking the file to speed up reloads): such gains are not real.
6. Keep the change small and readable; finish within a few minutes.
