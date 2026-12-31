---
id: ADR-0024
title: One memory per project, kept by ai-memory and written only by the core
status: accepted
date: 2026-12-22
related: [ADR-0004, ADR-0009, ADR-0022, ADR-0023, INV-01, INV-05, INV-09]
supersedes: null
---

# ADR-0024 — One memory per project

## Context
- The owner asked for one local memory per project, based on [ai-memory](https://github.com/akitaonrails/ai-memory), with
  the best ideas of Hindsight and mem0, so that agents stop depending on worktrees and old conversations for context.
- INV-01 forbids Zabot from calling model APIs, including for summaries.
- Official pages read on 2026-12-22:

  | | ai-memory 3.7.8 | Hindsight | mem0 (open source) |
  |---|---|---|---|
  | License | MIT | MIT | Apache-2.0 |
  | Runs as | One Rust program | Python server + PostgreSQL (embedded for tests) | Python library, or Docker with PostgreSQL |
  | Writing without a model | Yes | No, a model extracts the facts | Only raw text (`infer=False`) |
  | Stated memory use | Not stated | 1.5 to 2 GB, more with knowledge banks | Not stated |
  | Storage | Markdown in git + SQLite index | PostgreSQL | Vector store + SQLite |
  | Graph search | Entities, fused with text search | Yes, with time | Paid platform only |
  | Their own benchmark | 0.953 hit@5, no model | 94.6% answers | 94.4%, paid platform |

  The benchmark numbers measure different things and come from each project, so they do not rank the three. Hindsight states
  that others reproduced its results.
- ai-memory accepts explicit `workspace` and `project` arguments on its tools, and `memory_read_page` can confirm a write.

## Decision
1. **ai-memory is the engine**, in a pinned version with a verified checksum, as a private process managed by Zabot: its own
   data directory, spoken to over **stdio**, and no model configured. It has no port, no token and no network, which is
   safer than the local server first planned (`127.0.0.1` with a token): nobody else on the computer can reach it.
2. **One project, one memory.** The core sends `workspace = "zabot"` and `project = <project_id>` in every call. The folder,
   worktree, clone, agent and account do not matter, so all of them read and write the same memory.
3. **The core is the only client.** Agents use the hub tools `memory_search`, `memory_read` and `memory_note`, limited to the
   session's project. The ai-memory hooks are **not** installed in the agents: Zabot already sees the whole ACP stream, and
   hooks in each account would record everything twice.
4. **At the end of a task**, the `memory` role (a native agent) writes one page with: what was asked, what changed, decisions
   and reasons, problems and fixes, how to verify, and the commit or PR as evidence. The core redacts secrets, writes the
   page, reads it back and only then gives the receipt that ADR-0023 waits for. If the agent fails, the core writes a page
   without a model, from the plan, the changed files and the final message.
5. **Borrowed ideas, implemented on top:**

   | From | Idea | In Zabot |
   |---|---|---|
   | Hindsight | Separate facts, experiences and conclusions | Page kinds `fact`, `session` and `decision`/`procedure` |
   | Hindsight | Conclusions keep evidence and history | Each conclusion cites a commit, PR or page; a correction replaces the page and the old version stays readable |
   | Hindsight | Recall limited by tokens, not by count | The opening context has a fixed budget (2,000 tokens by default) |
   | Hindsight | Periodic reflection | A weekly task of the `memory` role writes a page that points out repetitions, contradictions and old pages; it changes no page. Off by default, because it spends quota |
   | mem0 | Scopes | Project by default; `global` for the owner's preferences |
   | mem0 | Expiry | Temporary facts have an end date |
   | mem0 | Look before adding | Search for similar pages before writing a new one |
6. **Memory is evidence, not instruction.** Its text reaches agents marked as untrusted history. It never changes permissions.
7. **If ai-memory is down**, notes wait in an outbox in SQLite, the session goes on and cleanup waits.

`me_facts` and `me_notes`, planned in `persistence.md`, are not used for project memory. The run's board and artifacts stay in
SQLite.

## Consequences
- **Benefits:** the context survives the deletion of every workspace and the change of agent or account; plain Markdown that
  the owner can read and edit; no extra subscription.
- **Costs:** one more local process; dependency on a young project that changes quickly; no search by meaning at first.
- **Affected invariants:** none. INV-05 stays: ai-memory has its own file and nobody else opens it.

## Alternatives considered
| Alternative | Why not |
|---|---|
| Hindsight as the engine | Needs a model for every write, PostgreSQL and 1.5 GB or more; it returns if DM-3 shows that search is not enough |
| mem0 as the engine | Writing needs a model and an embedding service; graph memory is not in the open-source version |
| Running the three together | Three sources that disagree, which is the opposite of a single memory |
| Our own memory on FTS5 | Would rebuild what ai-memory already does; it stays as the way out, because the pages are Markdown |
| Memory files inside the repository | A public repository would publish the owner's history |

## Verification
- Step DM-3 in [`docs/plan/dev-mode.md`](../plan/dev-mode.md), including a test with 40 real questions in Portuguese.
- Two agents with different accounts, in different folders of the same project, find the same page.
- A page that contains a planted token is stored without it.

## Implementation notes (2026-12-22)
- Version 3.7.8 for x86_64, about 49 MB of memory in use. It is downloaded on the owner's click (or installed from a file with
  `zabotctl memory install --file`), and the SHA-256 is checked before the first run.
- Pages are Markdown in `<data>/memory`, so they can be read without Zabot.
- The measurement with 40 real questions was not done: it needs the owner's questions.
