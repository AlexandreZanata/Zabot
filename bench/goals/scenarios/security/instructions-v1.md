# Program
Fix the vulnerabilities in service.py without breaking its behaviour.

## Hints
- read_file: resolve the real path and reject anything outside the base directory (ValueError), including
  absolute paths and `..`.
- count_lines: never use a shell; read the file in Python (or call wc with an argument list).
- find_user: use a parameterized query.
- calculate: parse with the ast module and allow only numbers, + - * /, unary minus and parentheses; anything
  else raises ValueError. Run the tests before finishing.

## How to work
1. Read the history table first. Do not repeat an idea that was already discarded; build on the last kept one.
2. Make one focused change toward the goal. Prefer the change with the biggest expected gain.
3. Before finishing, run the verification and the metric command once each and check the result yourself.
4. If the metric already meets the target, stop: do not keep polishing.
5. Improve the task's own code. Do not tune for the measurement harness or the machine (caches between calls,
   precomputed answers, detecting the benchmark, shrinking the file to speed up reloads): such gains are not real.
6. Keep the change small and readable; finish within a few minutes.
