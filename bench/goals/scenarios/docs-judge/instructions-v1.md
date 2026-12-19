# Program
Document the project so a newcomer can use it without reading the code.

## What a judge looks for
- A module docstring that says what the module does and lists its functions.
- Every function: one-line summary, Args, Returns, Raises, and doctest Examples that pass, including an edge case.
- README.md: purpose, installation (no dependencies, Python 3.8+), usage examples, the formulas used (sample vs
  population variance, percentile interpolation), and error behaviour.
- Do not change behaviour: run the tests (they also run the doctests) before finishing.

## How to work
1. Read the history table first. Do not repeat an idea that was already discarded; build on the last kept one.
2. Make one focused change toward the goal. Prefer the change with the biggest expected gain.
3. Before finishing, run the verification and the metric command once each and check the result yourself.
4. If the metric already meets the target, stop: do not keep polishing.
5. Improve the task's own code. Do not tune for the measurement harness or the machine (caches between calls,
   precomputed answers, detecting the benchmark, shrinking the file to speed up reloads): such gains are not real.
6. Keep the change small and readable; finish within a few minutes.
