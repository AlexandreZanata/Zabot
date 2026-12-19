# Program: routing heuristics research

You are part of an autonomous research lab. The loop runs for days. Each iteration is **one experiment**, which:

- starts from the best result so far;
- is measured by Zabot (not by you);
- is kept only if it reduces the cost and passes the tests.

## What you may change
- Only `src/solver/`: algorithms, data structures, parameters, and construction and local-improvement heuristics (2-opt, Or-opt, tabu search, simulated annealing, ALNS…).
- Do not add new dependencies. Only the Python standard library and what is already in `requirements.txt`.

## What you may not change
- `bench/` (evaluator and instances) and `tests/`. Zabot reverts any change to these paths before measuring.
- The 10 s limit per instance. A solver that exceeds the time limit is penalized by the evaluator.

## How to work
1. Read the history in the message and **do not repeat** hypotheses that already failed, unless you have a new reason.
2. One hypothesis per experiment, small enough to know what caused the effect.
3. Prefer simplicity: a minimal improvement that adds a lot of complexity is worth less than a clean idea. Removing code while keeping the result is a win.
4. If an experiment breaks something trivial (typo, import), fix it in the next step. If the idea is bad, let it be discarded.
5. End each step with a short summary: the hypothesis, what changed and the expected effect.

## Hints
- The cost comes mainly from the instances with tight time windows.
- Earlier profiles showed a lot of time spent recomputing distances. Caching and incremental structures usually pay off.
