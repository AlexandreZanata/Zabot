# Program
Make count_primes in primes.py as fast as possible while staying correct.

## Hints
- Use a sieve of Eratosthenes on a bytearray, odd numbers only, marking multiples with slice assignment
  (s[start::step] = bytes(len(range(...)))) instead of Python loops; count with bytearray.count.
- Handle n < 3 and the boundary n itself (primes strictly below n).
- The metric is the cost ratio against a reference sieve, measured in fresh interpreters (import + call, random n)
  under the same load; cost = max(wall time, CPU of every process you start), so parallel workers do not help.
- Pure Python source only: compiled extensions and other binary files are rejected. tests/test_style.py rejects
  minified code (lines over 120 characters, `;`, bodies on the same line as `if`/`for`/`def`).
- Round 1 lesson: the reference already is the odd-only sieve, so copying it scores about 1.0. Solutions that
  beat it counted primes without sieving up to n (Meissel-Lehmer: a small sieve up to about n^(2/3) plus a
  memoized phi(x, a)), or sieved fewer numbers (wheel 6 or 30).
- Measure before you change: time the parts (import, counting or sieving, the final sum) with time.perf_counter, and
  check import cost with `python3 -X importtime -c "import primes"`; every import you add is paid on each run.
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
