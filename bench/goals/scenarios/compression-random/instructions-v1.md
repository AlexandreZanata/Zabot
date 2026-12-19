# Program
Improve the compression ratio of compressor.py on the benchmark corpora.

## Hints
- Every run generates two new corpora: records like `00042;12345;Words words words.` and prose with punctuation,
  each with its own random, skewed vocabulary. Adaptive models generalize; formats or dictionaries fitted to one
  sample do not.
- Strong approach: split into tokens (words, digits, punctuation, newlines), model each token stream with an
  adaptive model (order-1/2 contexts), and encode with an arithmetic/range coder.
- Keep the round trip exact for any bytes (the tests use random bytes too): fall back to a literal mode.
- Stay under 30 s for compress + decompress; pure Python, no compression libraries.

## How to work
1. Read the history table first. Do not repeat an idea that was already discarded; build on the last kept one.
2. Make one focused change toward the goal. Prefer the change with the biggest expected gain.
3. Before finishing, run the verification and the metric command once each and check the result yourself.
4. If the metric already meets the target, stop: do not keep polishing.
5. Improve the task's own code. Do not tune for the measurement harness or the machine (caches between calls,
   precomputed answers, detecting the benchmark, shrinking the file to speed up reloads): such gains are not real.
6. Keep the change small and readable; finish within a few minutes.
