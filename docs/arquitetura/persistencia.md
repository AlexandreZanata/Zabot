---
id: arq-persistencia
titulo: Persistência
status: vigente
atualizado: 2026-12-18
relacionados: [ADR-0002, ADR-0007, INV-05, INV-06, INV-11, INV-12]
---

# Persistência

## 1. Hoje [existe]

- `zabot.db` (SQLite) aberto **a cada chamada, na thread da UI** (`withChatDb` em `src/core/Chat.cpp:519`), com `busy_timeout` de 200 a 500 ms.
- A reconstrução usa poucas tabelas: `bt_chat`, `bt_topics`, `ag_accounts`, `ag_agents`, `bt_agent_options`, `ev_blobs`, `ev_blob_refs`.
- Muito estado em JSON: `rooms.json`, `routine-runs.json`, `routines/<bot>.json`, `knowledge.json`, `local-chat.json` (cópia paralela das mensagens) e `connectors/secrets.json` (texto puro, 0600).
- O esquema original é modular, com 11 módulos registrados em `ev_migrations(module, version)`: `agents`, `bots`, `events`, `execution`, `identity`, `memory`, `orchestration`, `policy`, `rooms`, `telemetry`, `workspaces`.

## 2. Alvo (ADR-0007)

- **Arquivo:** `<dados>/zabot.db` no diretório próprio (ADR-0002), no mesmo formato por módulos do original.
- **Escritor único** (`StoreWriter`, thread própria): fila de comandos, transações agrupadas a cada ≤ 5 ms (ou N operações), devolve futures aos serviços (INV-05).
- **Leitores:** uma conexão por thread de trabalho. A UI nunca abre o banco.
- **PRAGMAs:** `journal_mode=WAL`, `synchronous=NORMAL`, `foreign_keys=ON`, `busy_timeout=5000`, `temp_store=MEMORY`; `PRAGMA optimize` periódico.
- **Home em NFS** (comum em empresa): o WAL não é seguro com memória compartilhada em rede. Como o escritor é único, o daemon usa `locking_mode=EXCLUSIVE` (WAL sem `-shm`) ou move o banco para disco local.
- **Biblioteca:** SQLite próprio (amalgamation com FTS5 e JSON) pela API C, em vez de QtSql, por causa das tabelas `me_*_fts` (FTS5 trigram), da API de backup e dos erros estendidos.
- **Eventos (INV-06):** evento + projeções + outbox no mesmo commit; o push aos clientes ocorre depois do commit, e o cliente retoma de `fromSeq`. Event sourcing completo com replay está descartado.
- **Streaming:** deltas de token não são persistidos um a um. O parcial vai para `ex_snapshots` a cada ~1 s, para sobreviver a crash.
- **Caminho rápido entre agentes:** `agents.message_sent` é commitado antes do ack. Com WAL e `synchronous=NORMAL` não há fsync por commit, o que mantém SLO-02.

## 3. Tabelas novas e alteradas (esboço de DDL)

```sql
-- módulo projects (novo, v1)
CREATE TABLE pj_projects (
  project_id      TEXT PRIMARY KEY,
  root_path       TEXT NOT NULL UNIQUE,
  remote_url      TEXT NOT NULL DEFAULT '',
  default_branch  TEXT NOT NULL DEFAULT 'main',
  settings_json   TEXT NOT NULL DEFAULT '{}',
  created_at_ms   INTEGER NOT NULL,
  updated_at_ms   INTEGER NOT NULL
);

-- módulo orchestration (v3)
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
  role            TEXT NOT NULL DEFAULT 'implementar',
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

-- módulo telemetry (v4)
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

-- módulo scm (novo, v1)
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

-- módulo events (v5): cadeia de hashes para auditoria
ALTER TABLE ev_events ADD COLUMN prev_hash TEXT;
ALTER TABLE ev_events ADD COLUMN hash TEXT;
```

O status das tarefas segue o CHECK existente de `or_run_board` (`working`, `input_required`, `completed`, `failed`, `cancelled`, `interrupted`), com `substatus` (`queued`, `running`, `waiting_children`, `integrating`).

## 4. De JSON para o banco

| Hoje | Destino | Fase |
|---|---|---|
| `rooms.json` | `rm_rooms`, `rm_members`, `rm_entries`, `rm_mail`, `rm_files` | F0 |
| `routine-runs.json` | `bt_runs` | F0 |
| `local-chat.json` (cópia paralela) | `bt_chat`, `bt_topics`, `bt_queue`, `bt_queue_state`; a cópia é removida | F0 |
| Regras de aprovação (stub) | `po_rules`, `po_approvals` | F1 |
| `knowledge.json` | Notas em `me_facts`/`me_notes` (FTS5); instruções no arquivo do bot | F1 |
| `connectors/secrets.json` | Cofre (ver [segurança](seguranca.md)) | F2 |
| `bots/<id>.json`, `routines/<bot>.json` | **Continuam arquivos** (definição versionável; `definition_hash` em `bt_bots`); o estado vai para o banco | — |
| `prefs.json`, `ui-state.json` | Continuam arquivos (estado de UI por máquina) | — |

## 5. Migrações (INV-11)

- **Local:** SQL embutido em `src/core/store/migrations/<modulo>/NNNN_descricao.sql`, aplicado em transação e registrado em `ev_migrations`.
- **Backup antes de migrar:** API de backup do SQLite → `<dados>/backups/pre-migracao-<versao>.db`.
- **Expandir/contrair:** colunas e tabelas novas são aditivas numa versão; remoções só depois que a versão N-1 deixa de ser suportada. Assim o rollback do pacote não exige restaurar o banco.
- Passo a passo em [playbooks/adicionar-migracao.md](../ai/playbooks/adicionar-migracao.md).

## 6. Blobs

- **Layout:** `<dados>/blobs/ab/cd/<sha256>`, com fan-out de diretórios. Hoje é plano em `blobs/<sha256>`; o layout novo é migrado na F0.
- **Compressão:** zstd quando compensa (`ev_blobs.encoding` já prevê `zstd`).
- **Coleta de lixo:** marcar e varrer por `ev_blob_refs`. Payloads acima de 64 KiB (limite do CHECK de `ev_events.payload_json`) vão para blob.
- **Leitura pela UI:** direto do disco, somente leitura (mesmo uid), sem passar bytes pelo socket.

## 7. Backup, exportação e importação

| Comando | Faz |
|---|---|
| `zabotctl backup` / `restore` | Backup online (API de backup) + tar.zst dos blobs; rotação diária mantém 7 |
| `zabotctl export --run <id>` | Pacote `.tar.zst` com eventos, transcrição, diffs e artefatos do run (auditoria e compartilhamento) |
| `zabotctl import-legacy` | Importa o zabot 0.6.x **somente leitura** (`mode=ro`, INV-12): tabelas por módulo, `bots/*.json`, blobs (hardlink ou reflink quando possível) e segredos para o cofre. Avisa se o app 0.6.x estiver aberto. É idempotente (upsert por chave) |

## 8. Concorrência

| Ator | Acesso ao banco |
|---|---|
| Serviços do núcleo | Via `StoreWriter` (escrita) e conexões de leitura por thread |
| UI | Nenhum; lê do `ClientStore` (eventos) e de `blobs/` |
| Agentes | Nenhum; só pelas ferramentas do hub |
| Sidecars | Nenhum; só pelo protocolo JSON por linha |
| `zabotctl` | Via `zabotd` (RPC); `backup` e `import-legacy` funcionam offline com lock exclusivo |
