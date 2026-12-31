---
id: plan-dev-mode
title: Dev mode plan
status: current
updated: 2026-12-22
related: [ADR-0022, ADR-0023, ADR-0024, ADR-0025, ADR-0026, plan-phases, plan-ui-ext1-ext2]
---

# Dev mode plan

Zabot becomes the single place for programming agents: GitHub projects with several windows, a team of models from different
subscriptions, one memory per project, and nothing left on the disk after the work is delivered.

The owner approved the five decisions below on 2026-12-22, and DM-0 to DM-6 were implemented on the same day. What still depends
on real accounts, real models or the owner is in [section 5](#5-steps), under "Open".

| Decision | In one sentence |
|---|---|
| [ADR-0022](../adr/0022-dev-mode-projects-sessions-and-team.md) | Projects and sessions without a bot; the orchestrator commands a team |
| [ADR-0023](../adr/0023-disposable-workspaces-and-cleanup.md) | Work in the project folder, no local branches, deletion only with a receipt |
| [ADR-0024](../adr/0024-single-project-memory.md) | One memory per project with ai-memory, plus ideas of Hindsight and mem0 |
| [ADR-0025](../adr/0025-github-account-and-broker.md) | GitHub account in Zabot; agents never see the token |
| [ADR-0026](../adr/0026-account-spaces.md) | Two logins of the same agent side by side |

## 1. Path of a task

```
owner writes in a session of the project
   └─> commander (role orchestrator) ── reads the project memory
          ├─ simple: does it in the project folder
          └─ large: heavy / implement / review ── a temporary slot only for a second writer
                 └─> tests ─> commit ─> push to GitHub ─> PR
                        └─> memory page written and read back
                               └─> receipt ─> workspace, local refs and temporary files deleted
```

If the push, the memory or a file check fails, the workspace stays and the screen says why.

## 2. Screen

```
┌────┬──────────────────────┬──────────────────────────────────────────┬─────────────────────┐
│ ≡  │ + Projeto   Buscar   │ [Login social ●] [Corrigir testes] [+]   │ Alterações  Terminal│
│Dev │   minha-loja      2  │                                          │ Arquivos  Memória PR│
│Age │    ● Login social    │  conversation with the commander         │                     │
│Ati │    ○ Corrigir testes │   ├ Trabalho pesado: 3 arquivos          │ diff of the session │
│Loj │   api-pagamentos     │   └ Revisão: 1 observação                │                     │
│    │   site (só GitHub)   │                                          │ [Entregar]          │
│    │                      │  [ message…                      Enviar ]│                     │
│ ⚙  │ Disco 3,2 de 15 GB   │  Equipe: padrão   Pasta: projeto         │                     │
└────┴──────────────────────┴──────────────────────────────────────────┴─────────────────────┘
```

- **Left:** projects, and the sessions inside each. A state dot: working, waiting for the owner, delivered, held.
- **Center:** tabs of the open sessions, up to 4 side by side. Delegated work is a collapsible line, not another chat.
- **Right:** changes, terminal, files, memory and PR of the current session.
- **Footer of the session:** who commands, where the session works and how many tokens it used, by account. The team of the
  session opens from its menu, without leaving the conversation.
- **"Equipe":** one page with the five roles; each has an ordered list of model, account and effort.

As built (sample data):

| Session | Side by side, with a request that waits for the owner |
|---|---|
| ![Session with changes](images/dev-session.png) | ![Two sessions](images/dev-side-by-side.png) |

| Team | Spaces | Disk |
|---|---|---|
| ![Team page](images/dev-team.png) | ![Spaces page](images/dev-spaces.png) | ![Disk page](images/dev-disk.png) |

## 3. What existed before this plan and what was missing

| Need | Before | Missing then |
|---|---|---|
| Commander that delegates | `OrchestratorEngine` with roles, router and hub tools (ADR-0015) | Role `heavy`, conversation that continues between requests, project mode |
| Several accounts | Folder per account for 4 agents; `account_dir` per profile | Spaces, Antigravity, two defects (ADR-0026) |
| Projects | Table `pj_projects`, unused | Service, `CoreApi` methods, screen |
| GitHub | Connector with `gh` login, `ConnectorGate`, `ScmProvider` | Repository list, clone, push, repository pinning, `gh` for the session |
| Cleanup | Manual `zabotctl` command for a run | Slots, receipt, budget, scan |
| Memory | Board and artifacts per run | ai-memory instance, hub tools, end-of-task page |
| Diff and undo | `diffText`, `CheckpointService`; `ChangesProxy` without a data source | Connection between them |
| Core in the app | `InProcessCore` created only by the daemon | Create it in the UI process |
| Build of the screen | Qt 6.5.3 without WebEngine on this machine | Full Qt 6.8.3, as INV-02 requires screenshots |

## 4. Data [exists]

Expand-only migrations, written by `StoreWriter`:

| Table | Change |
|---|---|
| `pj_projects` | New columns: name, `github_repo`, `github_account`, state (`remote`, `local`) |
| `dv_sessions` | Project, title, team, workspace mode, state, last activity |
| `dv_messages` | Session, role, text, tool calls, order |
| `dv_teams` | Owner scope (global, project, session), role, position, agent, account, model, effort, ultracode |
| `dv_approvals`, `dv_settings` | Requests that wait for the owner; options of the mode |
| `sp_spaces`, `sp_accounts` | Space; agent, separation kind, folder |
| `ws_workspaces` | New columns: mode, lease holder, size, held reason |
| `ws_receipts` | Repository, commit, remote branch, PR, memory page, freed bytes, time |
| `me_outbox` | Memory pages waiting to be written |

The events are in [`docs/ai/events.yaml`](../ai/events.yaml), section "dev mode".

## 5. Steps

Everything below also works from `zabotctl` (`project`, `session`, `team`, `space`, `memory`, `disk`).

| Step | State on 2026-12-22 | Open |
|---|---|---|
| DM-0 Base | Done | — |
| DM-1 Disk | Done; each check of the receipt has a test that breaks only that check; `kill -9` at 10 moments loses nothing | Nothing that already existed on the owner's computer was deleted; that needs the owner's choice on the "Disco" page |
| DM-2 GitHub | Done with a fake `gh` and a fake MCP server; the real MCP server accepted the token of `gh` | One real PR in a test repository |
| DM-3 Memory | Done, also with the real ai-memory 3.7.8 | The 40 real questions; the embedding or Hindsight only if they fail |
| DM-4 Spaces | Done with fake agents | Two real logins of Claude Code and of Antigravity |
| DM-5 Screen | Done; two sessions streaming stopped the UI thread for 10 ms at most (limit 50) | — |
| DM-6 Real use | Order of accounts, usage per account in the session, disk page | One week on a real project, with real models |

### DM-0 — Base and defects

- Fix the "Conta do sistema" choice and the silent use of the only added account.
- Start Antigravity with `agy acp` in the built-in catalog.
- Migrations of section 4; create `CoreApi` in the UI process; methods `projects/*` and `sessions/*`.
- Install the full Qt 6.8.3 and take the reference screenshots of the app before the change.

**Accepted when:** a test covers system account, default account, account chosen for the agent and a single added account;
the app opens with `CoreApi` and the 28 objects are unchanged.

### DM-1 — Disk

- Workspace modes, write lease, slots, detached commits, push without a local branch, receipt and cleanup.
- Holding area, shared caches with a limit, minimum free space.
- `zabotctl disk scan | clean | status`. `scan` covers the folders of Claude Code, Codex, OpenCode, Cursor and Antigravity,
  and worktrees of the repositories that the owner points to.

**Accepted when:** for each check of the receipt, a test that breaks only that check keeps the folder; 20 tasks with the fake
agent leave no local branch and at most 2 slots; `kill -9` at any point loses nothing; `scan` changes nothing on the disk.

### DM-2 — GitHub

- "Contas do GitHub", list and search of repositories, open without cloning, clone with `--filter=blob:none`.
- Push, PR, checks and comments by the core; `gh` for the session; MCP with chosen toolsets and the repository pinned.
- Test whether the remote MCP server accepts the token of `gh`. If it does not, use the local server with the same token.

**Accepted when:** with a fake `gh` and a fake MCP server, a write outside the project's repository never runs without an
answer, and the token appears in no environment, log or file of the agent. Then one real PR in a test repository, approved by
the owner.

### DM-3 — Memory

- Private ai-memory process over stdio: pinned version, checksum, no model, no port, start and stop with Zabot.
- `memory_search`, `memory_read` and `memory_note` in the hub; opening context with a fixed budget; end-of-task page.
- Outbox, secret redaction, expiry, weekly review by the `memory` role (off by default).
- Prototype, done: kind and expiry are accepted on writing, stdio needs no port, and the process uses about 49 MB.
- Measure with 40 real questions in Portuguese about one of the owner's projects. If fewer than 34 bring the right page among
  the first 5, test the multilingual local embedding (470 MB). If that is still not enough, test Hindsight.

**Accepted when:** two agents, in different accounts and folders, find the same page; the receipt waits when the memory is
down; a planted token is not stored; the 40 questions have a published result.

### DM-4 — Account spaces

- "Espaços" page: create, sign in, sign out, see which agents allow two accounts.
- Private home and keyring in the sandbox for the `home` kind.
- Test with two real logins, done by the owner: Claude Code and Antigravity first, then Codex.

**Accepted when:** two sessions run at the same time in two accounts of the same agent; signing out of one leaves the other
signed in. An agent that fails appears as "só uma conta".

### DM-5 — Screen

- "Dev" area through EXT-1, with new files in `ui/qml/features/dev/`: projects, tabs, conversation, right panel, up to 4
  sessions side by side.
- "Equipe" page and a disk indicator with "Limpar".
- Changes panel fed by `WorktreeManager::diffText` and the checkpoints.

**Accepted when:** the EXT-1 screenshots are attached; two sessions stream at the same time without delaying the interface by
more than 50 ms (SLO-07); a new project goes from the GitHub list to the first message without creating a bot.

### DM-6 — Team in real use

- Order of accounts per role, optional move to the next one at the limit, usage per subscription in the session.
- `zabotctl disk scan` as a page, to bring in projects that already exist and retire leftovers of other tools.
- Trial of one week on one of the owner's projects, measuring disk, time to deliver and corrections by the owner.

**Accepted when:** after the week, the space used by Zabot is under the limit and every deleted workspace has a receipt.

## 6. Order and dependencies

```
DM-0 ─> DM-1 ─> DM-2 ─> DM-3 ─> DM-5 ─> DM-6
   └──────────> DM-4 ───────────┘
```

DM-1 comes first because it solves the disk problem without waiting for the screen.

## 7. What the owner needs to provide

1. ~~Approval of ADR-0022 to ADR-0026~~ (given on 2026-12-22).
2. The default team: who commands, heavy work, light work, review ("Dev" → "Equipe").
3. Login in GitHub and in the second accounts, when DM-2 and DM-4 ask.
4. A repository for the real PR test.
5. Permission for tests that spend quota of real agents.

## 8. Risks

| Risk | Mitigation |
|---|---|
| Deleting something that was not saved | Receipt with a remote check; holding area; no `--force`; never touches what Zabot did not create |
| Agent damages the project folder | Checkpoint before the first edit and per turn; lease; undo |
| ai-memory changes or stops | Pinned version, one adapter, pages in Markdown that can be exported |
| Memory carries a wrong or malicious text | Untrusted mark, evidence on each conclusion, weekly review |
| Second Antigravity login erases the first | Private keyring; the kind is declared only after the test |
| Token of `gh` reaches every repository | Core as the only holder, repository pinned; own GitHub App later |
| Provider restricts the use of several accounts | No automatic alternation by default; the owner checks the terms |
| Too much at once | Each step works alone, and the screen comes only after the base is tested |

## 9. Sources

Read on 2026-12-22: [ai-memory](https://github.com/akitaonrails/ai-memory),
[its comparison](https://github.com/akitaonrails/ai-memory/blob/main/docs/comparison.md),
[its programmatic use](https://github.com/akitaonrails/ai-memory/blob/main/docs/programmatic-memory.md),
[Hindsight](https://github.com/vectorize-io/hindsight), [Hindsight installation](https://hindsight.ai/oss/developer/installation),
[mem0](https://github.com/mem0ai/mem0), [mem0 open source](https://docs.mem0.ai/open-source/overview),
[mem0 graph memory](https://docs.mem0.ai/platform/features/graph-memory),
[GitHub MCP server](https://github.com/github/github-mcp-server),
[its configuration](https://github.com/github/github-mcp-server/blob/main/docs/server-configuration.md),
[GitHub device login](https://docs.github.com/en/apps/oauth-apps/building-oauth-apps/authorizing-oauth-apps),
[gh auth token](https://cli.github.com/manual/gh_auth_token),
[git clone](https://git-scm.com/docs/git-clone), [git worktree](https://git-scm.com/docs/git-worktree).
