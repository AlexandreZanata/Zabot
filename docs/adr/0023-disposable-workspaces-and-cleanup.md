---
id: ADR-0023
title: Disposable workspaces, no local branches, and automatic cleanup after a verified delivery
status: accepted
date: 2026-12-22
related: [ADR-0003, ADR-0007, ADR-0008, ADR-0024, ADR-0025, INV-06, INV-07]
supersedes: null
---

# ADR-0023 — Disposable workspaces and automatic cleanup

## Context
- The owner's goal: stop having many programming agents spread over the computer, each leaving gigabytes behind. After the
  work is on GitHub and the memory is recorded, the leftovers must be deleted automatically.
- Measured on 2026-12-22 on the owner's development machine (home and one development disk, limited depth):

  | Finding | Value |
  |---|---|
  | Worktrees registered / still on disk | 340 / 244 |
  | Size of those on disk | 84.1 GB |
  | Clean, with the commit on a remote branch | 165 (64.6 GB) |
  | Clean, commit on no known remote branch | 21 (4.1 GB) |
  | With uncommitted changes | 58 (15.5 GB) |
  | Of the 165, with ignored files that are not known build output | 83 |
  | Go build cache alone | 19.7 GB |

  "On a remote branch" was read from local remote-tracking refs, without contacting the servers.
- So the size comes from files that are already safe elsewhere, but half of the "safe" folders hold something that git does
  not mention. Deleting by age or by `git status` alone would lose data.
- `OrchestratorEngine` creates a branch and a worktree per task (`src/core/orchestrator/OrchestratorEngine.cpp:739`) and
  nothing removes them at the end of the run: `removeWorktree` has no caller in the engine. The cleanup that exists is a
  manual `zabotctl` command that calls `git worktree remove --force` and deletes the folders without checking whether the
  work was committed or sent (`src/tools/zabotctl/main.cpp:885`).
- INV-07 and ADR-0008 require a worktree for every task.

## Decision
1. **Isolation only when two writers would collide.** A session uses one of these modes:

   | Mode | When | Disk |
   |---|---|---|
   | `project` | Default: one writer at a time, in the project folder, under a write lease | None |
   | `readonly` | Review, questions, analysis | None |
   | `temporary` | A second writer at the same time, or when the owner asks | One reusable slot |

   Adding a project asks for the policy rule that lets Zabot edit that folder. Without it, only `readonly` and `temporary`
   are available. In `project` mode a checkpoint is taken before the first edit and after each turn.
2. **Temporary slots, not worktrees per task:** at most 2 per project by default, created with `git worktree add --detach`
   and reused by the next task.
3. **No local branches.** Work lives in a detached commit and in `refs/zabot/*`, which `git branch` does not list. The
   branch is born on GitHub, by pushing the commit straight to `refs/heads/zabot/<slug>` of the remote.
4. **Small clones:** a project cloned by Zabot uses `--filter=blob:none`. An existing folder is used as it is.
5. **Delivery receipt.** A workspace is deleted only when all of these are true, checked in this order:
   1. no process uses the folder and the lease is closed;
   2. nothing is uncommitted, and every ignored file is in the list of rebuildable output (`node_modules`, `target`,
      `build`…). Any other ignored file is moved to a holding area for 7 days;
   3. the remote, asked at that moment, has a branch that contains the commit;
   4. the task's memory page was written and read back (ADR-0024);
   5. the receipt (repository, commit, branch, PR, memory page, size) is committed to the event log.

   If any check fails, nothing is deleted: the workspace is `held`, with the reason on screen.
6. **What is deleted:** the slot's contents, `refs/zabot/*` of the task after 7 days, the task's private temporary folder and
   its build output. `git worktree remove` is called without `--force`, and the existing `zabotctl` cleanup follows the same
   receipt.
7. **What is never deleted automatically:** the project folder, anything Zabot did not create, stashes, and branches that
   the owner made.
8. **Budget:** shared build caches live in one place, with a total limit (15 GB by default). Over the limit, caches go first,
   oldest first. Below 5 GB free on the disk, Zabot refuses new clones and slots and says why.
9. **Leftovers of other tools:** `zabotctl disk scan` only reports. `zabotctl disk clean` deletes the items the owner
   confirmed, repeating every check right before each one.
10. **Undo:** the receipt has a "Reabrir" action that recreates the workspace from the commit on GitHub.

## Consequences
- **Benefits:** a finished task leaves zero folders and zero local branches; disk use has a ceiling; every deletion can be
  explained and undone.
- **Costs:** writers in the same project wait for the lease or use a slot; cleanup needs the network; a memory failure delays
  the deletion.
- **Affected invariants:** **INV-07** changes to "every task runs in the workspace that its mode allows, inside
  `zabot-sandbox`, as a principal with a scoped token. Two writers never share a folder. The user's checkout is written only
  under an explicit policy rule". **ADR-0008** item 1 is amended (slots and detached commits instead of one branch and
  worktree per task); its checkpoints and CAS merge stay.

## Alternatives considered
| Alternative | Why not |
|---|---|
| Keep one worktree per task and prune by age | Age says nothing about whether the work was sent; it is how the 58 folders with changes would be lost |
| Delete right after the push command succeeds | Does not prove that the remote kept the commit, and ignores files outside git |
| Shallow clones (`--depth=1`) | Break history, blame and merges; a blobless clone keeps them |
| Commit only through the GitHub API, without a folder | Tests and builds need files on disk; still useful later for one-file edits |

## Verification
- Step DM-1 in [`docs/plan/dev-mode.md`](../plan/dev-mode.md): each check of the receipt has a test that breaks only that
  check and expects the folder to stay.
- After 20 tasks with the fake agent, no `zabot/*` local branch exists and at most 2 slots remain.
- `kill -9` between any two steps never deletes a workspace without a receipt.

## Implementation notes (2026-12-22)
- Code: `src/core/workspace/{Slots,Cleanup,FolderSync}` and `src/core/dev/{Delivery,DevSession}`.
- **Owner's changes stay apart.** The delivery contains what changed since the snapshot taken before the session. When the work
  touches lines that the owner had changed and not committed, the delivery stops and asks.
- The commit is built on the tip that the project folder had, without moving the owner's branch, index or files. With the
  option "Limpar a pasta do projeto depois de entregar" (off), the delivered changes also leave the folder.
- `Reabrir` (item 10) fetches the commit from the branch on GitHub when git no longer has it, or by its name when the branch
  was deleted after the merge. `sessions/reopen` and `zabotctl session reopen <receipt>` do the same.
- `zabotctl run clean` and `goal clean` moved to the same rules: what no commit or ref has goes to `refs/zabot/rescue/*`,
  unknown ignored files go to the holding area, and nothing is forced.
- Stopping at any moment (found by killing Zabot hundreds of times during a delivery): the commit is written in
  `refs/zabot/dev/<session>/sent/<commit>/{files,base}` before the push. When GitHub has a commit of the session that was not
  noted down, the next delivery goes on from it instead of sending another one that GitHub would refuse. A removal that was
  interrupted, or that ended without being noted down, is finished on the next start; whatever is left of the folder goes to
  the holding area.
