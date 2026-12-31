---
id: ADR-0008
title: Git worktree per task, checkpoints and CAS merge
status: accepted
date: 2026-12-18
related: [arch-orchestrator, INV-07]
supersedes: null
---

# ADR-0008 — Git worktree per task, checkpoints and CAS merge

## Context
- Parallel tasks in the same checkout step on each other.
- The schema already provides `ws_workspaces` (`git_worktree` | `directory`), `ws_checkpoints` and `ws_merge_ops` (with `expected_target_rev`).

## Decision
1. **One worktree per task:**
   - `git worktree add -b zabot/<run>/<slug> <data>/workspaces/<project>/<task> <base_ref>`;
   - speculative creation at planning time (ADR-0005);
   - modes `new`, `inherit` (same worktree as the parent) and `readonly`.
2. **Checkpoint per turn** at `refs/zabot/cp/<task>/<turn>`, with a temporary index (`GIT_INDEX_FILE`), without touching the user's index or branch.
3. **Child → parent merge** with `git merge-tree --write-tree` and `git update-ref <ref> <new> <expected>` (CAS). A conflict becomes a resolution task or `input_required`.
4. **Internal git** with `-c core.hooksPath=/dev/null`. Repository hooks only run in the sandbox, if policy allows.
5. **Shared toolchain caches**; reflink on btrfs/XFS.

## Consequences
- **Benefits:** safe parallelism; per-turn undo; atomic integration; auditable trail.
- **Costs:**
  - requires git ≥ 2.38;
  - more disk;
  - gotchas: the same branch cannot be in two worktrees; submodules/LFS; cleanup with `git worktree prune`.

## Alternatives considered
| Alternative | Why not |
|---|---|
| Copied directories | Slow and without history |
| Branches in the same checkout | Parallel tasks collide |
| Snapshots outside git | Loses the natural integration with PRs and diffs |

## Verification
- AC-F1-01: 3 parallel tasks in 3 worktrees → CAS merge → draft PR.
- AC-F1-03: per-turn undo restores the checkpoint exactly.

## Amendments
- **2026-12-22, [ADR-0023](0023-disposable-workspaces-and-cleanup.md):** item 1 is no longer the only way to isolate. In dev
  mode a task works in the project folder under a write lease, or in a reusable detached copy; no local branch is created.
  Checkpoints (item 2) go to `<prefix>/cp/<task>/<turn>`, where the prefix belongs to the run (`refs/zabot/run/<run>`) or to
  the session (`refs/zabot/dev/<session>`), so that cleaning one removes all of them. The CAS merge (item 3) stays.
