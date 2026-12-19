# Program
Simplify report.py without changing its output.

## Hints
- Compute each student's average once; map the average to a status with a small helper.
- Group names by status in a dict and render the three summary lines in a loop (", ".join, "none" when empty).
- Format averages with f"{round(x, 1):.1f}" only if it matches the original output: note that the original
  uses round(x, 1) and appends ".0" when needed, so round(3.25, 1) == 3.2 must stay.
- Keep it readable: no semicolons, no lines over 120 characters. Run the tests before finishing.

## How to work
1. Read the history table first. Do not repeat an idea that was already discarded; build on the last kept one.
2. Make one focused change toward the goal. Prefer the change with the biggest expected gain.
3. Before finishing, run the verification and the metric command once each and check the result yourself.
4. If the metric already meets the target, stop: do not keep polishing.
5. Improve the task's own code. Do not tune for the measurement harness or the machine (caches between calls,
   precomputed answers, detecting the benchmark, shrinking the file to speed up reloads): such gains are not real.
6. Keep the change small and readable; finish within a few minutes.
