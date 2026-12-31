---
id: ADR-0022
title: Dev mode made of projects and sessions, commanded by the orchestrator through a team of models
status: accepted
date: 2026-12-22
related: [ADR-0004, ADR-0015, ADR-0017, ADR-0020, ADR-0023, ADR-0024, ADR-0025, ADR-0026, INV-01, INV-02, INV-03, INV-05]
supersedes: null
---

# ADR-0022 — Dev mode: projects, sessions and a team

## Context
- The owner wants to program in Zabot the way Claude Code, Codex and Antigravity are organized: a project, and several
  windows inside it. No bot is created in this mode. The owner only chooses who commands, which model does the heavy work
  and which subscriptions take part.
- Today a conversation is tied to a bot: the session key is `botId|topicId` (`src/core/Chat.cpp:1361`) and the folder is
  always `<data>/bots/<id>/work` (`src/core/Bots.cpp:1236`).
- `Chat` is one global object that shows one conversation. Two instances would overwrite each other's `local-chat.json`
  (`src/core/Chat.cpp:513`).
- `pj_projects` exists in `src/core/store/Migrator.cpp:65` but nothing reads or writes it.
- ADR-0015 already presents the whole orchestrator as **one agent** that receives a folder in `session/new`
  (`src/tools/zabotctl/AcpServer.cpp:147`).
- `ui/qml/Main.qml` ignores areas it does not know, so a new area needs edits in the EXT-1 spots.

## Decision
1. **Project** = one row in `pj_projects`: a local folder, a GitHub repository, or both. A project that exists only on GitHub
   is listed and read without a clone. The clone happens on the first task that needs files (ADR-0023).
2. **Session** = one window inside a project (table `dv_sessions`). It has a title, a workspace mode, a team and a state. It
   has no bot, no avatar and no personality.
3. **The session talks to `OrchestratorEngine`**, through the same facade as ADR-0015. The commander answers simple requests
   itself and delegates the rest with `task_create`. `ChatViewModel` and the bots stay as they are.
4. **Team** = a map from role to an ordered list of `agent + account + model + effort`:

   | Role on screen (PT-BR) | Engine role | Does |
   |---|---|---|
   | Quem comanda | `orchestrator` | Understands the request, splits it, talks to the owner |
   | Trabalho pesado | `heavy` | Large changes, hard bugs, architecture |
   | Trabalho leve | `implement` | Small changes, tests, text |
   | Revisão | `review` | Reads and criticizes, never edits; another vendor when possible |
   | Memória | `memory` | Writes the task's record at the end (ADR-0024) |

   There is one global team; a project or a session may override it. Zabot never adds a model that the owner did not list.
5. **Accounts:** each role entry names an account (ADR-0026). Moving to the next entry of the list when a limit is reached is
   off by default and the owner turns it on per role.
6. **Screen:** a "Dev" area through **EXT-1**, with new files in `ui/qml/features/dev/`. The edits in `Main.qml` are the
   entry in `areas`, the palette entry and command, and the branch in the area `Loader`. A new context object `Dev` exposes
   projects and sessions; the 28 existing objects do not change.
7. **Data:** everything of dev mode is written by `StoreWriter` in Zabot's own data directory (`zabot-orq`), never in the
   0.6.x database.

## Consequences
- **Benefits:** no bot to configure; parallel windows; the choice of models is made once and reused; the engine that already
  exists and is tested does the work.
- **Costs:** the UI process has to create a `CoreApi` (it never does today); new session store; new screen, which needs the
  full Qt with WebEngine to produce the screenshots that INV-02 requires.
- **Affected invariants:** INV-02 allows new screens in `ui/qml/features/dev/` as well as `features/tasks/`. INV-03 keeps
  the 28 objects and gains one addition.

## Alternatives considered
| Alternative | Why not |
|---|---|
| A hidden bot per project | Keeps the bot's folder, prompt and storage, which are exactly what must go away |
| A separate window loaded from `main.cpp` | Needs no frozen file, but splits the app in two and duplicates settings and palette |
| Reusing `ChatPage.qml` | It reads the global `Chat` in many places, so only one session could be visible |

## Verification
- Acceptance of steps DM-5 and DM-6 in [`docs/plan/dev-mode.md`](../plan/dev-mode.md).
- Two sessions of the same project run at the same time with the fake ACP agent and never mix messages.
- `git diff ui/qml/` shows only the EXT-1 lines and new files, with before/after screenshots.

## Implementation notes (2026-12-22)
- `client::LocalCore` runs `InProcessCore` in a thread of the UI process; `Dev` (`src/ui/dev/`) only sends requests to it.
- Two roles are required, `orchestrator` and `heavy` (owner's decision, 2026-12-22). An empty `implement` or `review` falls to
  `heavy`; without `memory`, Zabot writes the record itself, with no model. Zabot still never adds a model that is not in the team.
- The models on the screen come from the agent, per account, and refresh by themselves once a day. Efforts belong to a model,
  not to an agent. Ultracode of Claude Code is not an effort: it is a switch that goes with any of them, so it is a column apart.
- Vendors that differ are a preference of the review role, not a rule: with one subscription, the same vendor reviews.
- A session opened before the app closed goes on: the commander's conversation is loaded again when the agent supports it, and
  otherwise receives a recap of the messages.
