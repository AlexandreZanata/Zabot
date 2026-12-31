---
id: arch-persistence
title: Persistence
status: current
updated: 2026-12-22
related: [ADR-0002, ADR-0007, ADR-0022, ADR-0023, ADR-0024, ADR-0026, INV-05, INV-06, INV-11, INV-12]
---

# Persistence

## 1. Today [exists]

- `zabot.db` (SQLite) opened **on every call, on the UI thread** (`withChatDb` in `src/core/Chat.cpp:519`), with a `busy_timeout` of 200 to 500 ms.
- The rebuild uses only a few tables: `bt_chat`, `bt_topics`, `ag_accounts`, `ag_agents`, `bt_agent_options`, `ev_blobs`, `ev_blob_refs`.
- Much of the state is in JSON: `rooms.json`, `routine-runs.json`, `routines/<bot>.json`, `knowledge.json`, `local-chat.json` (a parallel copy of the messages) and `connectors/secrets.json` (plain text, 0600).
- The original schema is modular, with 11 modules registered in `ev_migrations(module, version)`: `agents`, `bots`, `events`, `execution`, `identity`, `memory`, `orchestration`, `policy`, `rooms`, `telemetry`, `workspaces`.

## 2. Target (ADR-0007)

- **File:** `<data>/zabot.db` in its own directory (ADR-0002), in the same per-module format as the original.
- **Single writer** (`StoreWriter`, on its own thread): command queue, transactions batched every ≤ 5 ms (or N operations), returns futures to the services (INV-05).
- **Readers:** one connection per worker thread. The UI never opens the database.
- **PRAGMAs:** `journal_mode=WAL`, `synchronous=NORMAL`, `foreign_keys=ON`, `busy_timeout=5000`, `temp_store=MEMORY`; periodic `PRAGMA optimize`.
- **Home on NFS** (common in companies): WAL is not safe with shared memory over the network. Since there is a single writer, the daemon uses `locking_mode=EXCLUSIVE` (WAL without `-shm`) or moves the database to a local disk.
- **Library:** our own SQLite build (amalgamation with FTS5 and JSON) through the C API, instead of QtSql, because of the `me_*_fts` tables (FTS5 trigram), the backup API and extended error codes.
- **Events (INV-06):** event + projections + outbox in the same commit; the push to clients happens after the commit, and the client resumes from `fromSeq`. Full event sourcing with replay is ruled out.
- **Streaming:** token deltas are not persisted one by one. The partial output goes to `ex_snapshots` every ~1 s, to survive a crash.
- **Fast path between agents:** `agents.message_sent` is committed before the ack. With WAL and `synchronous=NORMAL` there is no fsync per commit, which keeps SLO-02.

## 3. New and changed tables (DDL sketch)

```sql
-- projects module (new, v1)
CREATE TABLE pj_projects (
  project_id      TEXT PRIMARY KEY,
  root_path       TEXT NOT NULL UNIQUE,
  remote_url      TEXT NOT NULL DEFAULT '',
  default_branch  TEXT NOT NULL DEFAULT 'main',
  settings_json   TEXT NOT NULL DEFAULT '{}',
  created_at_ms   INTEGER NOT NULL,
  updated_at_ms   INTEGER NOT NULL
);

-- orchestration module (v3)
CREATE TABLE or_runs (
  run_id          TEXT PRIMARY KEY,
  project_id      TEXT REFERENCES pj_projects (project_id),
  title           TEXT NOT NULL,
  origin          TEXT NOT NULL CHECK (origin IN ('chat','routine','ci','channel','cli','acp','room')),
  root_task_id    TEXT,
  room_id         TEXT,
  state           TEXT NOT NULL CHECK (state IN ('active','completed','failed','cancelled')),
  budget_json     TEXT NOT NULL DEFAULT '{}',
  created_at_ms   INTEGER NOT NULL,
  finished_at_ms  INTEGER
);
CREATE TABLE or_task_specs (
  task_id         TEXT PRIMARY KEY,
  title           TEXT NOT NULL,
  prompt          TEXT NOT NULL,
  role            TEXT NOT NULL DEFAULT 'implement',
  bot_id          TEXT,
  agent_id        TEXT,
  account_id      TEXT,
  model           TEXT,
  effort          TEXT,
  mode            TEXT,
  workspace_mode  TEXT NOT NULL CHECK (workspace_mode IN ('new','inherit','readonly')),
  topic_id        TEXT,
  priority        INTEGER NOT NULL DEFAULT 0,
  max_retries     INTEGER NOT NULL DEFAULT 2,
  attempts        INTEGER NOT NULL DEFAULT 0,
  budget_json     TEXT NOT NULL DEFAULT '{}',
  verify_json     TEXT NOT NULL DEFAULT '{}',
  auto_resume     INTEGER NOT NULL DEFAULT 1 CHECK (auto_resume IN (0,1)),
  acp_session_id  TEXT,
  boot_epoch      TEXT,
  created_at_ms   INTEGER NOT NULL
);
CREATE TABLE or_task_deps (
  task_id     TEXT NOT NULL,
  depends_on  TEXT NOT NULL,
  PRIMARY KEY (task_id, depends_on)
);

-- telemetry module (v4)
CREATE TABLE te_handoffs (
  handoff_id       TEXT PRIMARY KEY,
  run_id           TEXT NOT NULL,
  from_principal   TEXT NOT NULL,
  to_principal     TEXT NOT NULL,
  kind             TEXT NOT NULL,
  warm             INTEGER NOT NULL CHECK (warm IN (0,1)),
  requested_at_us  INTEGER NOT NULL,
  delivered_at_us  INTEGER
);

-- scm module (new, v1)
CREATE TABLE scm_pull_requests (
  pr_id        TEXT PRIMARY KEY,
  run_id       TEXT NOT NULL,
  provider     TEXT NOT NULL CHECK (provider IN ('github','gitlab')),
  number       INTEGER NOT NULL,
  url          TEXT NOT NULL,
  head_ref     TEXT NOT NULL,
  state        TEXT NOT NULL,
  updated_at_ms INTEGER NOT NULL
);
CREATE TABLE scm_checks (
  pr_id        TEXT NOT NULL,
  name         TEXT NOT NULL,
  status       TEXT NOT NULL,
  conclusion   TEXT,
  details_url  TEXT NOT NULL DEFAULT '',
  updated_at_ms INTEGER NOT NULL,
  PRIMARY KEY (pr_id, name)
);

-- events module (v5): hash chain for audit
ALTER TABLE ev_events ADD COLUMN prev_hash TEXT;
ALTER TABLE ev_events ADD COLUMN hash TEXT;
```

Task status follows the existing CHECK of `or_run_board` (`working`, `input_required`, `completed`, `failed`, `cancelled`, `interrupted`), with a `substatus` (`queued`, `running`, `waiting_children`, `integrating`).

**Dev mode [exists]** (`src/core/store/Migrator.cpp`, expand only; the exact columns are there):

| Module | Version | Tables and columns |
|---|---|---|
| `projects` | 2 | `pj_projects`: `name`, `github_repo`, `github_account`, `state` (`local`, `remote`) |
| `workspaces` | 2 | `ws_workspaces`: `project_id`, `mode`, `lease_holder`, `size_bytes`, `held_reason`; new `ws_receipts` |
| `memory` | 2 | `me_outbox`: pages that wait for ai-memory |
| `spaces` | 1 | `sp_spaces`, `sp_accounts` |
| `dev` | 1 | `dv_sessions`, `dv_messages`, `dv_teams`, `dv_approvals`, `dv_settings` |
| `dev` | 2 | column `dv_teams.ultracode` |

The app and `zabotctl` share this database through one core per data directory, protected by a lock file.

## 4. From JSON to the database

| Today | Target | Phase |
|---|---|---|
| `rooms.json` | `rm_rooms`, `rm_members`, `rm_entries`, `rm_mail`, `rm_files` | F0 |
| `routine-runs.json` | `bt_runs` | F0 |
| `local-chat.json` (parallel copy) | `bt_chat`, `bt_topics`, `bt_queue`, `bt_queue_state`; the copy is removed | F0 |
| Approval rules (stub) | `po_rules`, `po_approvals` | F1 |
| `knowledge.json` | Notes in `me_facts`/`me_notes` (FTS5); instructions in the bot file | F1 |
| `connectors/secrets.json` | Vault (see [security](security.md)) | F2 |
| `bots/<id>.json`, `routines/<bot>.json` | **Stay as files** (versionable definition; `definition_hash` in `bt_bots`); the state goes to the database | — |
| `prefs.json`, `ui-state.json` | Stay as files (per-machine UI state) | — |

## 5. Migrations (INV-11)

- **Location:** SQL embedded in `src/core/store/migrations/<module>/NNNN_description.sql`, applied in a transaction and registered in `ev_migrations`.
- **Backup before migrating:** SQLite backup API → `<data>/backups/pre-migration-<version>.db`.
- **Expand/contract:** new columns and tables are additive within a version; removals only happen after version N-1 is no longer supported. This way a package rollback does not require restoring the database.
- Step by step in [playbooks/add-migration.md](../ai/playbooks/add-migration.md).

## 6. Blobs

- **Layout:** `<data>/blobs/ab/cd/<sha256>`, with directory fan-out. Today it is flat in `blobs/<sha256>`; the new layout is migrated in F0.
- **Compression:** zstd when it pays off (`ev_blobs.encoding` already allows `zstd`).
- **Garbage collection:** mark and sweep through `ev_blob_refs`. Payloads above 64 KiB (the CHECK limit of `ev_events.payload_json`) go to a blob.
- **Reads by the UI:** straight from disk, read-only (same uid), without passing bytes through the socket.

## 7. Backup, export and import

| Command | Does |
|---|---|
| `zabotctl backup` / `restore` | Online backup (backup API) + tar.zst of the blobs; daily rotation keeps 7 |
| `zabotctl export --run <id>` | `.tar.zst` bundle with the run's events, transcript, diffs and artifacts (audit and sharing) |
| `zabotctl import-legacy` | Imports zabot 0.6.x **read-only** (`mode=ro`, INV-12): per-module tables, `bots/*.json`, blobs (hardlink or reflink when possible) and secrets into the vault. Warns if the 0.6.x app is open. It is idempotent (upsert by key) |

## 8. Concurrency

| Actor | Database access |
|---|---|
| Core services | Through `StoreWriter` (writes) and per-thread read connections |
| UI | None; reads from `ClientStore` (events) and from `blobs/` |
| Agents | None; only through the hub tools |
| Sidecars | None; only through the line-delimited JSON protocol |
| `zabotctl` | Through `zabotd` (RPC); `backup` and `import-legacy` work offline with an exclusive lock |
