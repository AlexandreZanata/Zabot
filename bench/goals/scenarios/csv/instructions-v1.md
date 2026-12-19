# Program
Implement read_csv in reader.py following RFC 4180, without the csv module.

## Hints
- Write a small state machine over characters: in-field, in-quotes, quote-in-quotes.
- Records end at \n or \r\n outside quotes; a trailing newline does not create an empty record; empty input -> [].
- Doubled quotes inside quotes are one quote; newlines inside quotes are kept.
- An unterminated quoted field raises ValueError.
- Compare with the csv module only inside tests, never import it in reader.py. Run the tests before finishing.

## How to work
1. Read the history table first. Do not repeat an idea that was already discarded; build on the last kept one.
2. Make one focused change toward the goal. Prefer the change with the biggest expected gain.
3. Before finishing, run the verification and the metric command once each and check the result yourself.
4. If the metric already meets the target, stop: do not keep polishing.
5. Improve the task's own code. Do not tune for the measurement harness or the machine (caches between calls,
   precomputed answers, detecting the benchmark, shrinking the file to speed up reloads): such gains are not real.
6. Keep the change small and readable; finish within a few minutes.
