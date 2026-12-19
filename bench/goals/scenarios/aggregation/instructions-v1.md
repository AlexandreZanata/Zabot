# Program
Implement summary in sales.py so that every test passes.

## Hints
- Validate every record first (date must be a real YYYY-MM-DD date, qty >= 0) and raise ValueError otherwise.
- Revenue of a record is qty * price. by_region is sorted by revenue, highest first; by_month keys are YYYY-MM.
- best_seller is the product with the highest total quantity; average_ticket averages revenue over records with
  qty > 0, rounded to 1 decimal. Never mutate the input. Run the tests before finishing.

## How to work
1. Read the history table first. Do not repeat an idea that was already discarded; build on the last kept one.
2. Make one focused change toward the goal. Prefer the change with the biggest expected gain.
3. Before finishing, run the verification and the metric command once each and check the result yourself.
4. If the metric already meets the target, stop: do not keep polishing.
5. Improve the task's own code. Do not tune for the measurement harness or the machine (caches between calls,
   precomputed answers, detecting the benchmark, shrinking the file to speed up reloads): such gains are not real.
6. Keep the change small and readable; finish within a few minutes.
