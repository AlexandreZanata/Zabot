#include "Migrator.h"

#include "../i18n/Translator.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>

#include <sqlite3.h>

namespace zabot::store {

namespace {

struct Migration {
    const char *module;
    int version;
    const char *sql;
};

constexpr Migration kMigrations[] = {
    { "events", 1,
      "CREATE TABLE IF NOT EXISTS ev_events ("
      "  seq INTEGER PRIMARY KEY AUTOINCREMENT,"
      "  event_id TEXT NOT NULL UNIQUE,"
      "  type TEXT NOT NULL,"
      "  version INTEGER NOT NULL DEFAULT 1,"
      "  stream_id TEXT NOT NULL,"
      "  stream_version INTEGER NOT NULL DEFAULT 1,"
      "  correlation_id TEXT,"
      "  causation_id TEXT,"
      "  payload_json TEXT NOT NULL CHECK(length(payload_json) <= 65536),"
      "  recorded_at_ms INTEGER NOT NULL,"
      "  prev_hash TEXT,"
      "  hash TEXT"
      ");"
      "CREATE INDEX IF NOT EXISTS idx_ev_stream ON ev_events(stream_id, seq);"
      "CREATE INDEX IF NOT EXISTS idx_ev_time ON ev_events(recorded_at_ms);"
      "CREATE TABLE IF NOT EXISTS ev_outbox ("
      "  seq INTEGER PRIMARY KEY,"
      "  stream_id TEXT NOT NULL,"
      "  type TEXT NOT NULL,"
      "  recorded_at_ms INTEGER NOT NULL"
      ");"
      "CREATE TABLE IF NOT EXISTS ev_blobs ("
      "  sha256 TEXT PRIMARY KEY,"
      "  size_bytes INTEGER NOT NULL,"
      "  encoding TEXT NOT NULL DEFAULT 'raw',"
      "  created_at_ms INTEGER NOT NULL"
      ");"
      "CREATE TABLE IF NOT EXISTS ev_blob_refs ("
      "  sha256 TEXT NOT NULL,"
      "  owner_kind TEXT NOT NULL,"
      "  owner_id TEXT NOT NULL,"
      "  PRIMARY KEY (sha256, owner_kind, owner_id)"
      ");"
      "CREATE TABLE IF NOT EXISTS ev_audit_anchors ("
      "  anchor_id INTEGER PRIMARY KEY AUTOINCREMENT,"
      "  up_to_seq INTEGER NOT NULL,"
      "  anchor_hash TEXT NOT NULL,"
      "  reason TEXT NOT NULL,"
      "  created_at_ms INTEGER NOT NULL"
      ");" },

    { "projects", 1,
      "CREATE TABLE IF NOT EXISTS pj_projects ("
      "  project_id TEXT PRIMARY KEY,"
      "  root_path TEXT NOT NULL UNIQUE,"
      "  remote_url TEXT NOT NULL DEFAULT '',"
      "  default_branch TEXT NOT NULL DEFAULT 'main',"
      "  settings_json TEXT NOT NULL DEFAULT '{}',"
      "  created_at_ms INTEGER NOT NULL,"
      "  updated_at_ms INTEGER NOT NULL"
      ");" },

    { "orchestration", 1,
      "CREATE TABLE IF NOT EXISTS or_runs ("
      "  run_id TEXT PRIMARY KEY,"
      "  project_id TEXT,"
      "  title TEXT NOT NULL,"
      "  origin TEXT NOT NULL,"
      "  root_task_id TEXT,"
      "  room_id TEXT,"
      "  state TEXT NOT NULL,"
      "  budget_json TEXT NOT NULL DEFAULT '{}',"
      "  created_at_ms INTEGER NOT NULL,"
      "  finished_at_ms INTEGER"
      ");"
      "CREATE TABLE IF NOT EXISTS or_run_board ("
      "  task_id TEXT PRIMARY KEY,"
      "  run_id TEXT NOT NULL,"
      "  status TEXT NOT NULL,"
      "  substatus TEXT NOT NULL DEFAULT 'queued',"
      "  summary TEXT NOT NULL DEFAULT '',"
      "  updated_at_ms INTEGER NOT NULL"
      ");"
      "CREATE TABLE IF NOT EXISTS or_task_specs ("
      "  task_id TEXT PRIMARY KEY,"
      "  title TEXT NOT NULL,"
      "  prompt TEXT NOT NULL,"
      "  role TEXT NOT NULL DEFAULT 'implement',"
      "  bot_id TEXT,"
      "  agent_id TEXT,"
      "  account_id TEXT,"
      "  model TEXT,"
      "  effort TEXT,"
      "  mode TEXT,"
      "  workspace_mode TEXT NOT NULL DEFAULT 'new',"
      "  priority INTEGER NOT NULL DEFAULT 0,"
      "  max_retries INTEGER NOT NULL DEFAULT 2,"
      "  attempts INTEGER NOT NULL DEFAULT 0,"
      "  budget_json TEXT NOT NULL DEFAULT '{}',"
      "  verify_json TEXT NOT NULL DEFAULT '{}',"
      "  auto_resume INTEGER NOT NULL DEFAULT 1,"
      "  acp_session_id TEXT,"
      "  boot_epoch TEXT,"
      "  created_at_ms INTEGER NOT NULL"
      ");"
      "CREATE TABLE IF NOT EXISTS or_task_deps ("
      "  task_id TEXT NOT NULL,"
      "  depends_on TEXT NOT NULL,"
      "  PRIMARY KEY (task_id, depends_on)"
      ");"
      "CREATE TABLE IF NOT EXISTS or_idempotency ("
      "  principal TEXT NOT NULL,"
      "  idempotency_key TEXT NOT NULL,"
      "  target_id TEXT NOT NULL,"
      "  created_at_ms INTEGER NOT NULL,"
      "  PRIMARY KEY (principal, idempotency_key)"
      ");" },

    { "identity", 1,
      "CREATE TABLE IF NOT EXISTS id_principals ("
      "  principal_id TEXT PRIMARY KEY,"
      "  task_id TEXT,"
      "  agent_id TEXT,"
      "  depth INTEGER NOT NULL DEFAULT 0,"
      "  scopes_json TEXT NOT NULL DEFAULT '[]',"
      "  revoked_at_ms INTEGER,"
      "  created_at_ms INTEGER NOT NULL"
      ");" },

    { "execution", 1,
      "CREATE TABLE IF NOT EXISTS ex_transcript ("
      "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
      "  session_id TEXT NOT NULL,"
      "  role TEXT NOT NULL,"
      "  text TEXT NOT NULL,"
      "  recorded_at_ms INTEGER NOT NULL"
      ");"
      "CREATE TABLE IF NOT EXISTS ex_snapshots ("
      "  snapshot_id INTEGER PRIMARY KEY AUTOINCREMENT,"
      "  session_id TEXT NOT NULL,"
      "  partial_text TEXT NOT NULL,"
      "  recorded_at_ms INTEGER NOT NULL"
      ");"
      "CREATE TABLE IF NOT EXISTS ex_effects ("
      "  effect_id TEXT PRIMARY KEY,"
      "  session_id TEXT NOT NULL,"
      "  kind TEXT NOT NULL,"
      "  target TEXT NOT NULL,"
      "  status TEXT NOT NULL,"
      "  recorded_at_ms INTEGER NOT NULL"
      ");" },

    { "memory", 1,
      "CREATE TABLE IF NOT EXISTS me_board ("
      "  run_id TEXT NOT NULL,"
      "  key TEXT NOT NULL,"
      "  text TEXT NOT NULL,"
      "  version INTEGER NOT NULL DEFAULT 1,"
      "  author TEXT NOT NULL,"
      "  updated_at_ms INTEGER NOT NULL,"
      "  PRIMARY KEY (run_id, key)"
      ");"
      "CREATE TABLE IF NOT EXISTS me_artifacts ("
      "  artifact_id TEXT PRIMARY KEY,"
      "  run_id TEXT NOT NULL,"
      "  sha256 TEXT NOT NULL,"
      "  description TEXT NOT NULL,"
      "  author TEXT NOT NULL,"
      "  size_bytes INTEGER NOT NULL,"
      "  created_at_ms INTEGER NOT NULL"
      ");"
      "CREATE TABLE IF NOT EXISTS me_results ("
      "  task_id TEXT PRIMARY KEY,"
      "  run_id TEXT NOT NULL,"
      "  status TEXT NOT NULL,"
      "  summary TEXT NOT NULL,"
      "  recorded_at_ms INTEGER NOT NULL"
      ");"
      "CREATE VIRTUAL TABLE IF NOT EXISTS me_fts USING fts5(kind, scope_id, title, body);" },

    { "policy", 1,
      "CREATE TABLE IF NOT EXISTS po_rules ("
      "  rule_id TEXT PRIMARY KEY,"
      "  layer TEXT NOT NULL CHECK(layer IN ('managed','project','agent','session')),"
      "  effect TEXT NOT NULL CHECK(effect IN ('allow','deny','ask')),"
      "  action TEXT NOT NULL,"
      "  target TEXT NOT NULL,"
      "  scope TEXT NOT NULL DEFAULT '',"
      "  created_at_ms INTEGER NOT NULL"
      ");"
      "CREATE TABLE IF NOT EXISTS po_approvals ("
      "  approval_id TEXT PRIMARY KEY,"
      "  task_id TEXT,"
      "  action TEXT NOT NULL,"
      "  target TEXT NOT NULL,"
      "  status TEXT NOT NULL,"
      "  decided_by_rule_id TEXT,"
      "  decided_by TEXT,"
      "  decided_at_ms INTEGER NOT NULL"
      ");"
      "CREATE TABLE IF NOT EXISTS po_tool_definitions ("
      "  server_name TEXT NOT NULL,"
      "  tool_name TEXT NOT NULL,"
      "  approved_sha256 TEXT NOT NULL,"
      "  approved_at_ms INTEGER NOT NULL,"
      "  PRIMARY KEY (server_name, tool_name)"
      ");" },

    { "telemetry", 1,
      "CREATE TABLE IF NOT EXISTS te_turn_metrics ("
      "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
      "  session_id TEXT NOT NULL,"
      "  agent_id TEXT NOT NULL,"
      "  model TEXT NOT NULL DEFAULT '',"
      "  ttft_ms INTEGER,"
      "  duration_ms INTEGER NOT NULL,"
      "  input_tokens INTEGER NOT NULL DEFAULT 0,"
      "  output_tokens INTEGER NOT NULL DEFAULT 0,"
      "  recorded_at_ms INTEGER NOT NULL"
      ");"
      "CREATE TABLE IF NOT EXISTS te_task_usage ("
      "  task_id TEXT PRIMARY KEY,"
      "  input_tokens INTEGER NOT NULL DEFAULT 0,"
      "  output_tokens INTEGER NOT NULL DEFAULT 0,"
      "  cost_micros INTEGER NOT NULL DEFAULT 0,"
      "  updated_at_ms INTEGER NOT NULL"
      ");"
      "CREATE TABLE IF NOT EXISTS te_handoffs ("
      "  handoff_id TEXT PRIMARY KEY,"
      "  run_id TEXT NOT NULL,"
      "  from_principal TEXT NOT NULL,"
      "  to_principal TEXT NOT NULL,"
      "  kind TEXT NOT NULL,"
      "  warm INTEGER NOT NULL CHECK(warm IN (0,1)),"
      "  requested_at_us INTEGER NOT NULL,"
      "  delivered_at_us INTEGER"
      ");" },

    { "telemetry", 2,
      "CREATE TABLE IF NOT EXISTS te_model_outcomes ("
      "  profile_id TEXT NOT NULL,"
      "  agent_id TEXT NOT NULL DEFAULT '',"
      "  model TEXT NOT NULL DEFAULT '',"
      "  role TEXT NOT NULL,"
      "  successes INTEGER NOT NULL DEFAULT 0,"
      "  failures INTEGER NOT NULL DEFAULT 0,"
      "  verify_pass INTEGER NOT NULL DEFAULT 0,"
      "  verify_fail INTEGER NOT NULL DEFAULT 0,"
      "  repair_turns INTEGER NOT NULL DEFAULT 0,"
      "  total_duration_ms INTEGER NOT NULL DEFAULT 0,"
      "  total_cost_micros INTEGER NOT NULL DEFAULT 0,"
      "  updated_at_ms INTEGER NOT NULL,"
      "  PRIMARY KEY (profile_id, role)"
      ");" },

    { "telemetry", 3,
      "ALTER TABLE te_model_outcomes ADD COLUMN last_effort TEXT NOT NULL DEFAULT '';" },

    { "telemetry", 4,
      "CREATE TABLE IF NOT EXISTS te_model_effort_outcomes ("
      "  profile_id TEXT NOT NULL,"
      "  role TEXT NOT NULL,"
      "  effort TEXT NOT NULL,"
      "  agent_id TEXT NOT NULL DEFAULT '',"
      "  model TEXT NOT NULL DEFAULT '',"
      "  successes INTEGER NOT NULL DEFAULT 0,"
      "  failures INTEGER NOT NULL DEFAULT 0,"
      "  verify_pass INTEGER NOT NULL DEFAULT 0,"
      "  verify_fail INTEGER NOT NULL DEFAULT 0,"
      "  repair_turns INTEGER NOT NULL DEFAULT 0,"
      "  total_duration_ms INTEGER NOT NULL DEFAULT 0,"
      "  total_cost_micros INTEGER NOT NULL DEFAULT 0,"
      "  updated_at_ms INTEGER NOT NULL,"
      "  PRIMARY KEY (profile_id, role, effort)"
      ");" },

    { "workspaces", 1,
      "CREATE TABLE IF NOT EXISTS ws_workspaces ("
      "  workspace_id TEXT PRIMARY KEY,"
      "  task_id TEXT,"
      "  root_path TEXT NOT NULL,"
      "  base_ref TEXT NOT NULL,"
      "  branch_name TEXT NOT NULL,"
      "  state TEXT NOT NULL DEFAULT 'active',"
      "  created_at_ms INTEGER NOT NULL,"
      "  pruned_at_ms INTEGER"
      ");"
      "CREATE TABLE IF NOT EXISTS ws_checkpoints ("
      "  checkpoint_id TEXT PRIMARY KEY,"
      "  workspace_id TEXT NOT NULL,"
      "  revision TEXT NOT NULL,"
      "  turn_number INTEGER NOT NULL,"
      "  created_at_ms INTEGER NOT NULL"
      ");"
      "CREATE TABLE IF NOT EXISTS ws_merge_ops ("
      "  operation_id TEXT PRIMARY KEY,"
      "  task_id TEXT NOT NULL,"
      "  target_ref TEXT NOT NULL,"
      "  expected_target_rev TEXT NOT NULL,"
      "  new_rev TEXT NOT NULL,"
      "  status TEXT NOT NULL,"
      "  recorded_at_ms INTEGER NOT NULL"
      ");" },

    { "bots", 1,
      "CREATE TABLE IF NOT EXISTS bt_topics ("
      "  topic_id TEXT PRIMARY KEY,"
      "  bot_id TEXT NOT NULL,"
      "  title TEXT NOT NULL,"
      "  updated_at_ms INTEGER NOT NULL"
      ");"
      "CREATE TABLE IF NOT EXISTS bt_chat ("
      "  message_id TEXT PRIMARY KEY,"
      "  topic_id TEXT NOT NULL,"
      "  role TEXT NOT NULL,"
      "  text TEXT NOT NULL,"
      "  created_at_ms INTEGER NOT NULL"
      ");"
      "CREATE TABLE IF NOT EXISTS bt_runs ("
      "  bot_run_id TEXT PRIMARY KEY,"
      "  bot_id TEXT NOT NULL,"
      "  routine_id TEXT,"
      "  outcome TEXT NOT NULL,"
      "  recorded_at_ms INTEGER NOT NULL"
      ");" },

    { "rooms", 1,
      "CREATE TABLE IF NOT EXISTS rm_rooms ("
      "  room_id TEXT PRIMARY KEY,"
      "  title TEXT NOT NULL,"
      "  state TEXT NOT NULL DEFAULT 'active',"
      "  turn_holder TEXT,"
      "  handoffs INTEGER NOT NULL DEFAULT 0,"
      "  updated_at_ms INTEGER NOT NULL"
      ");"
      "CREATE TABLE IF NOT EXISTS rm_members ("
      "  room_id TEXT NOT NULL,"
      "  bot_id TEXT NOT NULL,"
      "  read_seq INTEGER NOT NULL DEFAULT 0,"
      "  PRIMARY KEY (room_id, bot_id)"
      ");"
      "CREATE TABLE IF NOT EXISTS rm_entries ("
      "  room_id TEXT NOT NULL,"
      "  seq INTEGER NOT NULL,"
      "  kind TEXT NOT NULL,"
      "  author TEXT NOT NULL,"
      "  text TEXT NOT NULL,"
      "  recorded_at_ms INTEGER NOT NULL,"
      "  PRIMARY KEY (room_id, seq)"
      ");" },

    // Dev mode (ADR-0022 to ADR-0026). A project that exists only on GitHub has the placeholder root_path
    // "github:<owner>/<repo>" until it is cloned.
    { "projects", 2,
      "ALTER TABLE pj_projects ADD COLUMN name TEXT NOT NULL DEFAULT '';"
      "ALTER TABLE pj_projects ADD COLUMN github_repo TEXT NOT NULL DEFAULT '';"
      "ALTER TABLE pj_projects ADD COLUMN github_account TEXT NOT NULL DEFAULT '';"
      "ALTER TABLE pj_projects ADD COLUMN state TEXT NOT NULL DEFAULT 'local';" },

    { "workspaces", 2,
      "ALTER TABLE ws_workspaces ADD COLUMN project_id TEXT NOT NULL DEFAULT '';"
      "ALTER TABLE ws_workspaces ADD COLUMN mode TEXT NOT NULL DEFAULT 'temporary';"
      "ALTER TABLE ws_workspaces ADD COLUMN lease_holder TEXT NOT NULL DEFAULT '';"
      "ALTER TABLE ws_workspaces ADD COLUMN size_bytes INTEGER NOT NULL DEFAULT 0;"
      "ALTER TABLE ws_workspaces ADD COLUMN held_reason TEXT NOT NULL DEFAULT '';"
      "CREATE TABLE IF NOT EXISTS ws_receipts ("
      "  receipt_id TEXT PRIMARY KEY,"
      "  session_id TEXT NOT NULL,"
      "  project_id TEXT NOT NULL,"
      "  repository TEXT NOT NULL,"
      "  repo_root TEXT NOT NULL,"
      "  root_path TEXT NOT NULL,"
      "  mode TEXT NOT NULL,"
      "  commit_sha TEXT NOT NULL,"
      "  remote_branch TEXT NOT NULL,"
      "  pr_url TEXT NOT NULL DEFAULT '',"
      "  memory_page TEXT NOT NULL DEFAULT '',"
      "  holding_path TEXT NOT NULL DEFAULT '',"
      "  freed_bytes INTEGER NOT NULL DEFAULT 0,"
      "  ref_prefix TEXT NOT NULL DEFAULT '',"
      "  created_at_ms INTEGER NOT NULL,"
      "  cleaned_at_ms INTEGER,"
      "  refs_removed_at_ms INTEGER"
      ");"
      "CREATE INDEX IF NOT EXISTS idx_ws_receipts_session ON ws_receipts(session_id, created_at_ms);" },

    { "memory", 2,
      "CREATE TABLE IF NOT EXISTS me_outbox ("
      "  entry_id INTEGER PRIMARY KEY AUTOINCREMENT,"
      "  project_id TEXT NOT NULL,"
      "  session_id TEXT NOT NULL DEFAULT '',"
      "  path TEXT NOT NULL,"
      "  body TEXT NOT NULL,"
      "  attributes_json TEXT NOT NULL DEFAULT '{}',"
      "  attempts INTEGER NOT NULL DEFAULT 0,"
      "  last_error TEXT NOT NULL DEFAULT '',"
      "  created_at_ms INTEGER NOT NULL"
      ");" },

    { "spaces", 1,
      "CREATE TABLE IF NOT EXISTS sp_spaces ("
      "  space_id TEXT PRIMARY KEY,"
      "  name TEXT NOT NULL UNIQUE,"
      "  color TEXT NOT NULL DEFAULT '',"
      "  github_account TEXT NOT NULL DEFAULT '',"
      "  created_at_ms INTEGER NOT NULL"
      ");"
      "CREATE TABLE IF NOT EXISTS sp_accounts ("
      "  account_id TEXT PRIMARY KEY,"
      "  space_id TEXT NOT NULL,"
      "  agent TEXT NOT NULL,"
      "  separation TEXT NOT NULL,"
      "  dir TEXT NOT NULL,"
      "  created_at_ms INTEGER NOT NULL,"
      "  UNIQUE (space_id, agent)"
      ");" },

    { "dev", 1,
      "CREATE TABLE IF NOT EXISTS dv_sessions ("
      "  session_id TEXT PRIMARY KEY,"
      "  project_id TEXT NOT NULL,"
      "  title TEXT NOT NULL,"
      "  mode TEXT NOT NULL DEFAULT 'project',"
      "  state TEXT NOT NULL DEFAULT 'idle',"
      "  state_reason TEXT NOT NULL DEFAULT '',"
      "  folder TEXT NOT NULL DEFAULT '',"
      "  folder_kind TEXT NOT NULL DEFAULT '',"
      "  base_snapshot TEXT NOT NULL DEFAULT '',"
      "  base_head TEXT NOT NULL DEFAULT '',"
      "  changed INTEGER NOT NULL DEFAULT 0,"
      "  branch TEXT NOT NULL DEFAULT '',"
      "  delivered_commit TEXT NOT NULL DEFAULT '',"
      "  pr_url TEXT NOT NULL DEFAULT '',"
      "  turns INTEGER NOT NULL DEFAULT 0,"
      "  created_at_ms INTEGER NOT NULL,"
      "  updated_at_ms INTEGER NOT NULL"
      ");"
      "CREATE INDEX IF NOT EXISTS idx_dv_sessions_project ON dv_sessions(project_id, updated_at_ms);"
      "CREATE TABLE IF NOT EXISTS dv_messages ("
      "  session_id TEXT NOT NULL,"
      "  seq INTEGER NOT NULL,"
      "  role TEXT NOT NULL,"
      "  text TEXT NOT NULL,"
      "  details_json TEXT NOT NULL DEFAULT '{}',"
      "  created_at_ms INTEGER NOT NULL,"
      "  PRIMARY KEY (session_id, seq)"
      ");"
      "CREATE TABLE IF NOT EXISTS dv_teams ("
      "  scope TEXT NOT NULL,"
      "  scope_id TEXT NOT NULL DEFAULT '',"
      "  role TEXT NOT NULL,"
      "  position INTEGER NOT NULL,"
      "  agent TEXT NOT NULL,"
      "  space_id TEXT NOT NULL DEFAULT '',"
      "  model TEXT NOT NULL DEFAULT '',"
      "  effort TEXT NOT NULL DEFAULT '',"
      "  failover INTEGER NOT NULL DEFAULT 0 CHECK (failover IN (0,1)),"
      "  PRIMARY KEY (scope, scope_id, role, position)"
      ");"
      "CREATE TABLE IF NOT EXISTS dv_approvals ("
      "  approval_id TEXT PRIMARY KEY,"
      "  session_id TEXT NOT NULL,"
      "  kind TEXT NOT NULL,"
      "  title TEXT NOT NULL,"
      "  detail TEXT NOT NULL,"
      "  request_json TEXT NOT NULL,"
      "  status TEXT NOT NULL DEFAULT 'pending',"
      "  created_at_ms INTEGER NOT NULL,"
      "  decided_at_ms INTEGER"
      ");"
      "CREATE INDEX IF NOT EXISTS idx_dv_approvals_pending ON dv_approvals(status, session_id);"
      "CREATE TABLE IF NOT EXISTS dv_settings ("
      "  key TEXT PRIMARY KEY,"
      "  value_json TEXT NOT NULL"
      ");" },
    // Ultracode is a switch apart from the effort: it goes with any of them.
    { "dev", 2,
      "ALTER TABLE dv_teams ADD COLUMN ultracode INTEGER NOT NULL DEFAULT 0 CHECK (ultracode IN (0,1));" },
};

} // namespace

int Migrator::moduleVersion(const Database &db, const QString &module)
{
    Statement st(db, "SELECT COALESCE(MAX(version), 0) FROM ev_migrations WHERE module = ?1;");
    if (!st.valid())
        return 0;
    st.bindText(1, module);
    if (st.step() == SQLITE_ROW)
        return int(st.colInt64(0));
    return 0;
}

bool Migrator::migrate(Database &db, const QString &backupDir, int *appliedCount, QString *error)
{
    if (!db.exec(QStringLiteral(
                "CREATE TABLE IF NOT EXISTS ev_migrations ("
                "  module TEXT NOT NULL,"
                "  version INTEGER NOT NULL,"
                "  applied_at_ms INTEGER NOT NULL,"
                "  PRIMARY KEY (module, version)"
                ");"), error)) {
        return false;
    }

    int pending = 0;
    for (const Migration &m : kMigrations) {
        if (moduleVersion(db, QString::fromLatin1(m.module)) < m.version)
            ++pending;
    }
    if (pending == 0) {
        if (appliedCount) *appliedCount = 0;
        return true;
    }

    // Online pre-migration backup on existing database files (INV-11).
    if (!backupDir.isEmpty() && db.path() != QLatin1String(":memory:") && QFileInfo::exists(db.path())
        && QFileInfo(db.path()).size() > 0) {
        const QString stamp = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd-HHmmss"));
        const QString dest = backupDir + QStringLiteral("/pre-migration-%1.db").arg(stamp);
        if (!db.backupTo(dest, error))
            return false;
    }

    int applied = 0;
    for (const Migration &m : kMigrations) {
        const QString mod = QString::fromLatin1(m.module);
        if (moduleVersion(db, mod) >= m.version)
            continue;
        if (!db.beginImmediate(error))
            return false;
        QString sqlErr;
        if (!db.exec(QString::fromUtf8(m.sql), &sqlErr)) {
            db.rollback();
            if (error)
                *error = i18n::tr("store.migrate_fail", { mod, QString::number(m.version), sqlErr });
            return false;
        }
        Statement ins(db, "INSERT INTO ev_migrations(module, version, applied_at_ms) VALUES(?1, ?2, ?3);", &sqlErr);
        if (!ins.valid()) {
            db.rollback();
            if (error) *error = sqlErr;
            return false;
        }
        ins.bindText(1, mod);
        ins.bindInt64(2, m.version);
        ins.bindInt64(3, QDateTime::currentMSecsSinceEpoch());
        if (ins.step() != SQLITE_DONE || !db.commit(error)) {
            db.rollback();
            return false;
        }
        ++applied;
    }
    if (appliedCount) *appliedCount = applied;
    return true;
}

} // namespace zabot::store
