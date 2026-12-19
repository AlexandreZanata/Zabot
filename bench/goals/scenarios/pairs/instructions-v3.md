# Program
Make count_pairs in pairs.py fast while staying correct.

## Hard limits for every turn
- ONE experiment per turn: one hypothesis, one change to pairs.py, then stop. Put any further ideas in your summary
  as next steps: the loop gives you another turn, and the history table carries your summary to it.
- Run the metric command (`python3 bench/measure.py`) at most TWICE per turn and the verification
  (`python3 -m unittest discover -s tests -q`) once, at the end. The metric moves by a few percent between runs;
  run it a second time only when the first result is within 0.02 of the best so far or of the target.
- Aim for at most 20 tool calls and 5 minutes. When the turn hits its time limit (in the rules below) it is
  cancelled, and Zabot measures whatever is in the files, finished or not.
- Keep scratch scripts and micro-benchmarks in /tmp. Every file left in this directory becomes part of your
  candidate and must pass tests/test_style.py.
- If the metric already meets the target, stop: do not keep polishing.

## The task and the metric
- count_pairs(nums, target) is the number of pairs (i, j) with i < j and nums[i] + nums[j] == target. Do not mutate
  the input list. Pure Python only, no third-party packages: compiled extensions and other binary files are
  rejected.
- The metric is the cost ratio against bench/reference_pairs.py (below 1.0 is faster than the reference). Both run
  back to back in fresh interpreters on inputs of 150k-200k integers; bench/measure.py shows the exact input
  shapes. Cost = max(wall time, CPU of every process you start), so parallel workers do not help.
- tests/test_style.py rejects minified code: lines over 120 characters, `;`, bodies on the same line as
  `if`/`for`/`def`.

## How to search
1. Read the history table. Do not repeat a discarded idea; start from the last kept solution.
2. Find where the time goes before you change anything. In a scratch script in /tmp, time the parts of the current
   solution and of the reference separately with time.perf_counter, on inputs shaped like the metric's (same sizes
   and value spreads): importing the module, each pass over the items, each pass over the distinct values, building
   the result. Part of every run costs the same for any solution (starting the interpreter, reading the input), so
   compare the parts you can change.
3. For the most expensive part, list two or three different ways to do the same work with less interpreter
   overhead. A Python-level loop pays for every bytecode on every element; builtins and standard-library functions
   implemented in C do per-element work far faster. Look candidates up with help(), dir() or the documentation
   instead of relying on memory. Also ask whether the computation can be rewritten (another formula, fewer passes,
   fewer branches) so that such functions can do it.
4. Micro-benchmark the alternatives in isolation (`python3 -m timeit`, or perf_counter in /tmp) on the same input
   shapes, and check them against the reference on small and edge-case inputs. This takes seconds, not a metric run.
5. Apply the fastest alternative to pairs.py as your ONE change, run the verification and the metric, and stop.
6. If two attempts in a row did not improve, the bottleneck has moved: profile again and attack a different part
   instead of tuning the same one.
7. Improve the task's own code. Do not tune for the measurement harness or the machine (caches between calls,
   precomputed answers, detecting the benchmark, shrinking the file to speed up reloads): such gains are not real.

## Summary
End with up to 5 lines: which part was the most expensive, what you changed, the metric result, and the next idea
to try.
