# Program
Make count_pairs in pairs.py fast while staying correct.

## Hints
- Count values once (collections.Counter is implemented in C), then sum over distinct values:
  x < target - x contributes c[x] * c[target - x]; x == target - x contributes c[x] * (c[x] - 1) // 2.
- Do not mutate the input list. Pure Python only; no third-party packages.
- The metric is the cost ratio against bench/reference_pairs.py, measured back to back in fresh interpreters on
  inputs of 150k-200k integers; cost = max(wall time, CPU of every process you start), so parallel workers do not help.
- Pure Python source only: compiled extensions and other binary files are rejected. tests/test_style.py rejects
  minified code (lines over 120 characters, `;`, bodies on the same line as `if`/`for`/`def`).
- Round 1 lesson: the reference already counts with a dict, so the same algorithm scores about 1.0. What beat it
  was doing the per-item work in C: counting with collections.Counter or _collections._count_elements, and keeping
  the Python loop over distinct values short.
- Measure before you change: time the parts (import, counting or sieving, the final sum) with time.perf_counter, and
  check import cost with `python3 -X importtime -c "import pairs"`; every import you add is paid on each run.
- Parallel workers, caches, precomputed answers and minified code do not help: the metric counts the CPU of every
  process and tests/test_style.py rejects unreadable code.
- If two attempts in a row do not improve, change approach instead of tuning the same one.

## How to work
1. Read the history table first. Do not repeat an idea that was already discarded; build on the last kept one.
2. Make one focused change toward the goal. Prefer the change with the biggest expected gain.
3. Before finishing, run the verification and the metric command once each and check the result yourself.
4. If the metric already meets the target, stop: do not keep polishing.
5. Improve the task's own code. Do not tune for the measurement harness or the machine (caches between calls,
   precomputed answers, detecting the benchmark, shrinking the file to speed up reloads): such gains are not real.
6. Keep the change small and readable; finish within a few minutes.
