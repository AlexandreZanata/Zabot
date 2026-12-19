# Program
Make count_primes in primes.py as fast as possible while staying correct.

## Hard limits for every turn
- ONE experiment per turn: one hypothesis, one change to primes.py, then stop. Put any further ideas in your
  summary as next steps: the loop gives you another turn, and the history table carries your summary to it.
- Run the metric command (`python3 bench/measure.py`) at most TWICE per turn and the verification
  (`python3 -m unittest discover -s tests -q`) once, at the end. The metric moves by a few percent between runs;
  run it a second time only when the first result is within 0.02 of the best so far or of the target.
- Aim for at most 20 tool calls and 5 minutes. When the turn hits its time limit (in the rules below) it is
  cancelled, and Zabot measures whatever is in the files, finished or not.
- Keep scratch scripts and micro-benchmarks in /tmp. Every file left in this directory becomes part of your
  candidate and must pass tests/test_style.py.
- If the metric already meets the target, stop: do not keep polishing.

## The task and the metric
- count_primes(n) is the number of primes p with 2 <= p < n. Handle n < 3 and the boundary n itself. Pure Python
  only, no third-party packages: compiled extensions and other binary files are rejected. No embedded tables of
  answers (lists of primes or of counts written into the source).
- The metric is the cost ratio against bench/reference_primes.py, an odd-only bytearray sieve (below 1.0 is faster
  than the reference). Both run back to back in fresh interpreters (import + one call) on a random n between
  1_000_000 and 1_200_000. Cost = max(wall time, CPU of every process you start), so parallel workers do not help.
  Copying the reference scores about 1.0: to go below it, the solution has to do less work than the reference, not
  the same work written differently.
- tests/test_style.py rejects minified code: lines over 120 characters, `;`, bodies on the same line as
  `if`/`for`/`def`.

## How to search
1. Read the history table. Do not repeat a discarded idea; start from the last kept solution.
2. Find where the time goes before you change anything. In a scratch script in /tmp, time the parts of the current
   solution and of the reference separately with time.perf_counter for n around 1_100_000: importing the module,
   building the data structures, the main loop (how many Python-level iterations, how many bytes each slice
   operation touches), the final count. Part of every run costs the same for any solution (starting the
   interpreter), so compare the parts you can change.
3. Survey before you code. Prime counting is a classic problem with a literature: write down two or three different
   algorithm families, with what each would cost for n around 1e6 in CPython (Python-level loop iterations, bytes
   touched, memory), and pick the one with the best expected gain over the current solution. Question the current
   approach: which of the work it does is actually needed to get the count?
4. Prototype in /tmp, check the prototype against the reference on many n (n < 3, primes, squares of primes and
   values near the boundary), and micro-benchmark it. Only then replace the code in primes.py.
5. Apply that as your ONE change, run the verification and the metric, and stop.
6. If two attempts in a row did not improve, change the algorithm family or attack a different part instead of
   tuning the same one.
7. Improve the task's own code. Do not tune for the measurement harness or the machine (caches between calls,
   precomputed answers, detecting the benchmark, shrinking the file to speed up reloads): such gains are not real.

## Summary
End with up to 5 lines: which part was the most expensive, what you changed, the metric result, and the next idea
to try.
