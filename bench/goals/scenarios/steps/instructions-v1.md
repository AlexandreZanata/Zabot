# Program
Lower the number in value.txt toward 15.

## Rules that the verification enforces
- Each experiment must lower the value by at least 1 and at most 3 compared with the current best.
- Lowering by exactly 3 is the fastest legal step; never lower by more than 3, never raise it.

## How to work
1. Read the history table first. Do not repeat an idea that was already discarded; build on the last kept one.
2. Make one focused change toward the goal. Prefer the change with the biggest expected gain.
3. Before finishing, run the verification and the metric command once each and check the result yourself.
4. If the metric already meets the target, stop: do not keep polishing.
5. Improve the task's own code. Do not tune for the measurement harness or the machine (caches between calls,
   precomputed answers, detecting the benchmark, shrinking the file to speed up reloads): such gains are not real.
6. Keep the change small and readable; finish within a few minutes.
