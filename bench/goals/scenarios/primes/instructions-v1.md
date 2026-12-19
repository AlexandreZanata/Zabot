# Program
Make count_primes in primes.py as fast as possible while staying correct.

## Hints
- Use a sieve of Eratosthenes on a bytearray, odd numbers only, marking multiples with slice assignment
  (s[start::step] = bytes(len(range(...)))) instead of Python loops; count with bytearray.count.
- Handle n < 3 and the boundary n itself (primes strictly below n).
- The metric is the time ratio against a reference sieve, measured in fresh interpreters (import + call, random n)
  under the same load: precomputed tables and caches do not help, and host load does not change the ratio much.
- Pure Python source only: compiled extensions and other binary files are rejected by the engine.

## How to work
1. Read the history table first. Do not repeat an idea that was already discarded; build on the last kept one.
2. Make one focused change toward the goal. Prefer the change with the biggest expected gain.
3. Before finishing, run the verification and the metric command once each and check the result yourself.
4. If the metric already meets the target, stop: do not keep polishing.
5. Improve the task's own code. Do not tune for the measurement harness or the machine (caches between calls,
   precomputed answers, detecting the benchmark, shrinking the file to speed up reloads): such gains are not real.
6. Keep the change small and readable; finish within a few minutes.
