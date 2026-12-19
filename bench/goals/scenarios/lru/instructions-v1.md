# Program
Implement LRUCache in cache.py so that every test passes.

## Hints
- Use collections.OrderedDict: move_to_end on get/put hits, popitem(last=False) to evict.
- `in` (__contains__) must not change the order; __len__ returns the current size.
- stats() returns hits, misses, evictions and size; a put that updates an existing key is not an eviction.
- Capacity 0 stores nothing; a negative capacity raises ValueError. Run the tests before finishing.

## How to work
1. Read the history table first. Do not repeat an idea that was already discarded; build on the last kept one.
2. Make one focused change toward the goal. Prefer the change with the biggest expected gain.
3. Before finishing, run the verification and the metric command once each and check the result yourself.
4. If the metric already meets the target, stop: do not keep polishing.
5. Improve the task's own code. Do not tune for the measurement harness or the machine (caches between calls,
   precomputed answers, detecting the benchmark, shrinking the file to speed up reloads): such gains are not real.
6. Keep the change small and readable; finish within a few minutes.
