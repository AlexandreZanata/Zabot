---
id: ADR-0014
title: A candidate that improves the metric but fails verification gets a repair turn before it is discarded (opt-in)
status: accepted
date: 2026-12-19
related: [ADR-0010, ADR-0012, ADR-0013, ADR-0004, arch-continuous-goals, benchmarks-2026-12-19-round-5, benchmarks-2026-12-19-round-6, INV-01, INV-08]
supersedes: null
---

# ADR-0014 — Repair turn for a candidate that fails only verification

> Amends ADR-0010, item 3 (the `goal.verify` gate). The rest of ADR-0010, ADR-0012 and ADR-0013 stands.

## Context
- **The verify gate discards the whole attempt.** `goal.verify` runs after the metric, and only for a candidate that
  improves. If it fails on a candidate built on the current best, the attempt ends as `verify_failed`
  (`GoalEngine::verifyLane`, `src/core/goals/GoalEngine.cpp`).
- **That throws away work that a small fix would save.** In round 5
  ([report](../benchmarks/2026-12-19-round-5/REPORT.md)), a Muse candidate measured +7.68 over the baseline on 9 of 9
  fresh seeds. It failed `compression-random`'s readability gate on one line's indentation. The run started over
  from the baseline and needed 4 kept iterations to get back to that compressor.
- **The agent never learns why.** All it gets is a `failed` row in the next prompt's history. That row carries one
  line of reason, not the verification's output.
- **What is safe to show the agent.** The verification runs in the lane's worktree, on files the agent can read, and
  its environment holds no secrets (`commandEnv`). The agent could run the command itself. The metric's seed never
  reaches it: the seed goes to the metric command's standard input, not to the verification (ADR-0013).

## Decision
1. **Option.** `goal.verify.repair_turns` (integer 0–3, default **0**, meaning off): the number of repair turns one
   attempt may use.
2. **When a repair runs.** It runs only when all of these hold:
   - the candidate improves (on its own seeds against its base, with `paired`);
   - `goal.verify` fails on the candidate's own tree, built on the current best;
   - the attempt has repair turns left.

   A candidate built on an older best still goes to the combination of ADR-0012. A combination that fails
   verification is still discarded.
3. **Who repairs, and with what.**
   - **The agent.** The repair goes to the agent of the last writing agent node in the graph, in its own session.
     It does so even while that agent cools down from the node's own timeout, when the node ended by salvaging its
     partial work: that agent is slow, not broken, and round 5's lost candidate was exactly such a salvage, in a run
     with one agent per role. If the agent is cooling down for any other reason, another agent of the same role takes
     the repair, in a fresh session.
   - **The workspace.** The lane is first reset to exactly the candidate's commit, so files left by the
     verification never count as the repair's changes.
   - **The prompt.** It carries the metric against its reference, the verification command and the last 4,000
     characters of its output. It asks for the smallest change that makes the verification pass while keeping the
     idea that improved the metric. The other rules of an agent node stay the same: protected paths, no commits,
     the turn's time budget.
4. **Measured again from scratch.** After the repair turn:
   - the repair and the candidate become a single commit on the attempt's base, by soft reset and the usual commit
     with protected paths restored;
   - that commit is measured again on fresh seeds (paired with the base when `paired`) and verified again.

   The repaired candidate is kept only if it still improves and passes. A repair whose tree equals the failed
   candidate's tree ends the attempt as `verify_failed` without being measured again.
5. **A failed repair ends the attempt as before**, as `verify_failed` with the original reason. That covers a repair
   turn that fails, a cancelled one, and the budget running out. A repair turn that times out with changes is
   measured, as a salvaged node is (`resilience.salvage_on_timeout`).
6. **Events.**
   - `goals.repair_requested` is emitted for every repair turn: iteration, lane, the failed commit, node, profile,
     attempt and reason.
   - The turn itself is a `goals.turn_finished` with `repair`.
   - `goals.candidate_kept` carries `repairs` when the kept candidate was repaired.
   - The repair agent is credited in `agents`.

## Consequences
- **Benefits:**
  - A good idea with a small defect is no longer lost to the verify gate.
  - The agent sees why its candidate failed, instead of one line in the next iteration's history.
  - Nothing is kept without being measured and verified again.
- **Costs and what is lost:**
  - Up to `repair_turns` more agent turns per attempt, each followed by a full measurement.
  - An attempt with a repair takes longer, and with asynchronous lanes the best may move meanwhile; the repaired
    candidate then goes through ADR-0012's combination like any other.
  - The default stays off, so existing specs and benchmark matrices behave as before.
- **Affected invariants:**
  - **INV-01:** unchanged. The repair is a native agent's turn through ACP.
  - **INV-08:** unchanged. Protected paths are restored before the commit, and the repaired tree passes the same
    sandboxed metric and verification.
  - **INV-09:** unchanged. The verification output goes only to the agent's prompt, never to events, and the agent
    could read it anyway.

## Alternatives considered
| Alternative | Why not |
|---|---|
| Put the verification output in the next attempt's history | The next attempt starts from the best, not from the failed candidate: the agent must rebuild the idea before fixing it |
| Keep the candidate and let the next attempt fix it | A candidate that fails verification is never kept: the gate is what makes `best` trustworthy |
| Repair without measuring again | The fix can change the metric; only a fresh measurement keeps the comparison honest |
| On by default | Changes the cost and the outcome of every existing spec and benchmark matrix; turn it on per spec and measure its effect first |

## Verification
- `tests/goals/test_goal_loop.py`, with the fake ACP agent:
  - a candidate that breaks verification is repaired from the verification's output, measured again and kept;
  - the budget is honoured;
  - a repair that changes nothing is not measured again;
  - a repair that gives up the improvement is not kept;
  - a repair that rewrites a protected verification script is undone and changes nothing;
  - the author of a salvaged candidate repairs it while cooling down from its timeout;
  - with `repair_turns` 0 the gate behaves as before.
- `goal-spec.schema.json` and `GoalSpec` accept 0–3 and refuse the option without a writing agent node.
