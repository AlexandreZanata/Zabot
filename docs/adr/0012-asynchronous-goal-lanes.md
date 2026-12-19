---
id: ADR-0012
title: Asynchronous lanes in the continuous-goal engine
status: accepted
date: 2026-12-19
related: [ADR-0010, ADR-0005, ADR-0008, arch-continuous-goals, INV-07, INV-10]
supersedes: null
---

# ADR-0012 — Asynchronous lanes in the continuous-goal engine

> Amends ADR-0010, item 3 (iteration and selection) and the backoff of item 5. The rest of ADR-0010 stands.
>
> With `goal.metric.paired`, the comparisons of item 3 are made on the candidate's own random inputs
> ([ADR-0013](0013-paired-goal-measurement.md)).

## Context
- ADR-0010 runs the lanes of a continuous goal in **synchronous iterations**: an iteration ends only when every lane
  has finished its graph, been measured and been compared; only then does the next iteration start
  (`GoalEngine::laneDone` waits for all lanes, then `concludeIteration` picks the winner and `scheduleNext` starts
  the next iteration).
- The benchmarks with real agents ([`docs/benchmarks/2026-12-18-opencode-go/REPORT.md`](../benchmarks/2026-12-18-opencode-go/REPORT.md),
  section 6) showed the cost of this barrier:
  - turn times vary by an order of magnitude between models and between turns of the same model;
  - on `routes@hard` one 600 s turn held the other lane idle, so 2 lanes did worse than 1; the `duel` and `monitor`
    structures reached only 2 iterations in 30 minutes.
- The salvage-first fix (partial work measured after a timeout) removed the extra retry turn, but not the barrier.
- Lanes already have everything they need to be independent: their own worktree and branch, their own warm sessions,
  their own logs. Only the selection step and the iteration bookkeeping tie them together.
- Advancing `best` with compare-and-swap (`git update-ref <ref> <new> <old>`) already exists; it is what makes
  independent proposals safe.

## Decision
1. **Each lane is an independent loop of attempts.** An attempt is: reset the lane's worktree to the current best →
   run the spec graph → restore protected paths → commit → metric (→ `goal.verify` if the candidate beats the
   current best) → **propose** → start the next attempt at once (after `loop.pause_s` or the lane's backoff). There is
   no barrier between lanes.
2. **Iteration numbering is per lane.** A lane's `iteration` is its own attempt counter; the pair
   (`iteration`, `lane`) identifies an attempt. It names the attempt's logs (`logs/iter-<n>/lane-<k>-*`) and commit, it
   is the `iteration` of every event of the attempt, and it drives `rotate` as before (`(lane + iteration) mod n`).
   - `run.json.iteration` is the highest iteration started by any lane (progress at a glance).
   - `run.json.lanes[]` keeps each lane's counter and backoff state; `run.json.stats.attempts` counts finished
     attempts.
3. **Proposals are serialized and use CAS.** The engine handles proposals one at a time, in arrival order, from an
   event-driven queue (no polling, INV-10). For a measured candidate, with `base` the best its attempt started from:
   - **`best` has not moved since `base`:** if the candidate beats `best` by `min_delta` (and passed `goal.verify`),
     `update-ref best <candidate> <base>` keeps it (`via: direct`). Otherwise it is discarded.
   - **`best` moved:** the candidate's change (`base` → candidate) is replayed onto the new best with a three-way merge
     on git objects (`git merge-tree --write-tree --merge-base=<base> <best> <candidate>`; nothing touches the main
     checkout). Only when the candidate improved on its own base.
     - **Clean merge:** the combined commit (on top of the new best) is measured again (metric, then `goal.verify` if
       it improves) **outside** the proposal queue, so other lanes keep proposing, and then it is proposed again
       (`goals.candidate_rebased`). At most 3 rebases per attempt.
     - **Conflict, rebase limit reached, measurement failure or the combination does not improve:** the standalone
       candidate, as it was measured, is compared with the current best. If it beats it, it is kept as a new commit on
       top of the current best **with the candidate's exact tree** (`via: replaced`): the measured tree is the kept
       tree, so no new measurement is needed, and `best` stays a linear chain of measured commits. Otherwise it is
       discarded (`rebase_conflict` when the merge conflicted, `not_better` otherwise).
     - When both the combination and the standalone candidate beat the current best, the better one is kept
       (`via: rebased` or `replaced`).
     - A candidate that fails `goal.verify` on its own tree is not dropped while `best` has moved: it cannot be kept
       as it is, but its combination with the new best is still measured and verified (the new best may hold what
       its tree lacks, e.g. another lane's fix for a failing test).
     - A combination that could not be measured (failure or stop) ends the replays and never erases an earlier,
       measured combination of the same attempt.
   - A failed CAS now means that the ref was moved **outside** the engine (`cas_conflict`); the candidate is discarded
     as before.
4. **Goal and stop.** When a kept candidate meets the goal and `loop.stop_on_goal` is true, the run ends at once: the
   other lanes' in-flight work is cancelled and recorded as `stopped`. On any stop, a candidate that is already measured
   and waiting in the proposal queue is still proposed (without a new rebase measurement); unmeasured work is not. If
   such a candidate meets the goal, the run ends as `goal_met`. An attempt cut short by a stop counts neither toward the
   lane's backoff nor toward the stall alert.
5. **Limits and pacing are per lane.**
   - `loop.max_iterations` caps each lane's attempts, so the total budget is unchanged (`lanes × max_iterations`
     attempts); the run ends with `limit_reached` once every lane has used its budget.
   - `loop.pause_s`, `resilience.backoff_s` (now: consecutive attempts **of the lane** without a valid candidate) and
     the wait for agents in cooldown apply to each lane on its own, with one timer per lane (INV-10).
6. **Supervision counts attempts.** `graph.lanes` finished attempts are worth one "iteration" of ADR-0010:
   - `goals.stalled` fires when the attempts without improvement reach (3, 6, 12, 24…) × `graph.lanes`;
   - `monitor.every_iterations: n` reviews the run every n × `graph.lanes` finished attempts.
   With one lane both are identical to ADR-0010.
7. **Journal.** `goals.iteration_started`/`goals.iteration_finished` are emitted once per attempt and carry `lane`;
   `iteration_started` carries `base_commit`; `goals.candidate_kept` carries `via` and `base_commit`; the new event
   `goals.candidate_rebased` records a replay onto a newer best; the new reason code `rebase_conflict` joins the
   discard kinds ([`events.yaml`](../ai/events.yaml)).
8. **Resume.** Each lane resumes from its own counter in `run.json.lanes[]`. A `run.json` written before this ADR has
   no `lanes[]`: every lane resumes from `iteration`. As before, an attempt cut short by a forced stop is not repeated;
   its number stays used.
9. **No new spec fields.** The asynchronous model replaces the synchronous one; `goal-spec.schema.json` only changes
   descriptions.

## Consequences
- **Benefits:**
  - no lane waits for another one: a fast lane improves `best` several times while a slow turn runs;
  - improvements of different lanes that touch different code are combined (three-way merge + new measurement)
    instead of the loser being thrown away;
  - a slow candidate that is still better than everything kept meanwhile is not lost (`replaced`);
  - `best` stays a linear chain in which every commit was measured (and verified) as it is.
- **Costs and what is lost:**
  - a rebased candidate costs one more measurement (and a judge turn with a judge metric);
  - an "iteration" is no longer a moment shared by all lanes; history rows and events interleave lanes;
  - with `stop_on_goal`, the first lane to meet the target ends the run; a possibly better candidate still being
    worked on by another lane is not waited for;
  - `replaced` drops from `best` the change of the commits kept meanwhile (they stay in the journal, in `results.tsv`
    and in the branch history below the new commit);
  - the rebase needs git ≥ 2.40 (`merge-tree --merge-base`); with an older git the engine skips it and applies the
    `replaced`/discard rule.
- **Affected invariants:** none changed. INV-10 is honoured (queue and per-lane timers are event-driven); INV-07 is
  unchanged (one worktree and sandbox per lane).

## Alternatives considered
| Alternative | Why not |
|---|---|
| Keep the barrier and shorten `turn_timeout_s` | Turn times vary by model and by turn; a short timeout throws away the long turns that produce the best results |
| Accept a stale candidate by its metric alone (CAS from the new best to the stale commit) | `best` would jump to a commit that does not descend from the previous best, and orthogonal improvements would never be combined |
| Rebase with `cherry-pick` in the lane's worktree | Depends on the worktree state, identity and hooks of a directory the agent writes to; agents may also commit, so the change is not one commit. `merge-tree` works on objects only |
| Always rebase and discard on conflict | Most research goals edit one file (one solver in the benchmarks), so a slow lane's work would almost always be thrown away even when it is the best result |
| One global iteration number per attempt | Changes the meaning of `max_iterations` and breaks `rotate` (both lanes would get the same agent); logs and commits lose the lane's round |
| Shared `max_iterations` budget (a fast lane may use a slow lane's share) | Unpredictable per-lane counts and a different budget per run; a per-lane cap keeps ADR-0010's budget exactly. Can be added later as an option |
| A spec switch between synchronous and asynchronous lanes | Two code paths to test for no identified benefit; side-by-side comparison of providers is still possible with `assign: spread` and the history |

## Verification
- AC-F1-22 in [`docs/plan/phases.md`](../plan/phases.md), covered by `tests/goals/test_goal_loop.py` with the fake
  ACP agent:
  - `test_async_lanes_fast_lane_does_not_wait` — one slow lane and one fast lane on the same file: the fast lane
    keeps several improvements before the slow lane finishes its first attempt; the slow candidate, still better,
    conflicts and is kept as `replaced`; `best` stays linear; a slow candidate that is not better is discarded as
    `rebase_conflict`;
  - `test_async_lanes_rebase_and_remeasure` — lanes that change different files: the slow candidate fails
    `goal.verify` on its own tree, is rebased onto the moved best, measured and verified again and kept as `rebased`,
    and `best` holds both changes;
  - `test_async_lanes_stop_and_resume` — per-lane counters in `run.json`, every `iteration_started` has its
    `iteration_finished`, and resume continues each lane's count (also from a `run.json` without `lanes[]`).
- The ADR-0010 tests keep passing (single-lane behaviour is unchanged).
- With real agents (accepted on 2026-12-19): on `routes@hard`, asynchronous lanes made about 30% more lane attempts
  than the synchronous engine in the same 30 minutes, with the same tour quality within noise, no engine errors and
  no processes left behind; `replaced` and `rebase_conflict` showed up in real runs
  ([round-2 report, section 4](../benchmarks/2026-12-19-round-2/REPORT.md#4-asynchronous-lanes-vs-engine-v2-routeshard)).
