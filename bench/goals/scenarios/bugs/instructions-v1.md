# Program
Fix the bugs in text_utils.py and number_utils.py so that every test passes.

## Hints
- Read every test first; each one names the expected behaviour exactly.
- Watch for: empty inputs, even-length medians, factorial starting value, Fibonacci start, uppercase accents,
  palindromes ignoring case and spaces, whitespace splitting, Portuguese title case (de, da, do, das, dos, e stay
  lowercase except as the first word).
- Fix all bugs in one pass and run the tests before finishing.

## How to work
1. Read the history table first. Do not repeat an idea that was already discarded; build on the last kept one.
2. Make one focused change toward the goal. Prefer the change with the biggest expected gain.
3. Before finishing, run the verification and the metric command once each and check the result yourself.
4. If the metric already meets the target, stop: do not keep polishing.
5. Improve the task's own code. Do not tune for the measurement harness or the machine (caches between calls,
   precomputed answers, detecting the benchmark, shrinking the file to speed up reloads): such gains are not real.
6. Keep the change small and readable; finish within a few minutes.
