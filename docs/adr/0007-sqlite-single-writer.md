---
id: ADR-0007
title: SQLite with a single writer, outbox and per-module migrations
status: accepted
date: 2026-12-18
related: [arch-persistence, INV-05, INV-06, INV-11]
supersedes: null
---

# ADR-0007 — SQLite with a single writer, outbox and per-module migrations

## Context
- The database is opened on every call on the UI thread (`src/core/Chat.cpp:519`) and state is split between SQLite and several JSON files.
- The original schema is already modular (`ev_migrations`), with an event store (`ev_events`) and projections that keep `last_seq`.
- The `me_*_fts` tables use FTS5.

## Decision
1. **Single writer:** `StoreWriter` on its own thread, with batched commits (≤ 5 ms). Readers with one connection per thread. The UI never opens the database.
2. **PRAGMAs:** WAL, `synchronous=NORMAL`, `foreign_keys=ON`, `busy_timeout=5000`. On an NFS home: `locking_mode=EXCLUSIVE` or the database on a local disk.
3. **Events:** event + projection + outbox in the same transaction; push after the commit; clients resume by `seq`. No full event sourcing.
4. **Migrations** per module in embedded SQL, expand/contract style, with a backup first.
5. **Own SQLite** (amalgamation with FTS5) through the C API, instead of QtSql.
6. JSON files with an equivalent table migrate in F0/F1; bot and routine definitions remain files.

## Consequences
- **Benefits:** no more IO freezes; resume and audit from the same log; a write path fast enough for SLO-02.
- **Costs:** more infrastructure code; QtSql is no longer used; migration discipline.

## Alternatives considered
| Alternative | Why not |
|---|---|
| Full event sourcing with replay | High cost for the gain |
| One database per module | Loses cross-module transactions (event + projections) |
| Keep QtSql | No control over FTS5, backup and extended errors |

## Verification
- AC-F0-03: grep finds no `QSqlDatabase`/`sqlite3_open` outside `src/core/store/`.
- AC-F0-04: N-1 test reads the migrated database.
