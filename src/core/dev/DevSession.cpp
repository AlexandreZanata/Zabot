#include "DevSession.h"

#include "../secrets/SecretVault.h"
#include "../util/Async.h"
#include "../util/Command.h"
#include "../workspace/Cleanup.h"
#include "../workspace/FolderSync.h"
#include "DevService.h"
#include "Github.h"

#include <QDate>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>

namespace zabot::dev {

namespace {

QString s(const char *t) { return QString::fromUtf8(t); }

constexpr int kRecapChars = 12000;
constexpr int kMemoryChars = 8000;   // about 2,000 tokens (ADR-0024)
constexpr int kMaxTools = 400;

QString oneLine(const QString &text, int max)
{
    const QString line = text.simplified();
    return line.size() <= max ? line : line.left(max - 1) + QChar(0x2026);
}

} // namespace

DevSession::DevSession(DevService &service, const QString &id)
    : QObject(&service), m_service(service), m_id(id)
{
    m_streamTimer.setSingleShot(true);
    m_streamTimer.setInterval(40);
    connect(&m_streamTimer, &QTimer::timeout, this, &DevSession::flushStream);
    const QJsonObject r = row();
    if (r.value("state").toString() == s("held"))
        m_state = s("held");
}

DevSession::~DevSession()
{
    stopEngine();
}

QJsonObject DevSession::row() const
{
    return m_service.db().row(s("SELECT * FROM dv_sessions WHERE session_id = ?1"), { m_id });
}

QString DevSession::refPrefix() const { return s("refs/zabot/dev/") + m_id; }

void DevSession::update(const QString &assignments, const QVariantList &values)
{
    QVariantList all = values;
    all << DevStore::nowMs() << m_id;
    m_service.db().write({ { s("UPDATE dv_sessions SET %1, updated_at_ms = ?%2 WHERE session_id = ?%3")
                                     .arg(assignments).arg(values.size() + 1).arg(values.size() + 2), all } });
}

void DevSession::setState(const QString &state, const QString &reason)
{
    m_state = state;
    update(s("state = ?1, state_reason = ?2"), { state, reason });
    m_service.announce(s("dev.session_changed"), m_id, { { "state", state }, { "reason", reason } });
}

void DevSession::say(const QString &role, const QString &text, const QJsonObject &details)
{
    const secrets::Redactor &clean = secrets::Redactor::instance();
    const QString json = QString::fromUtf8(QJsonDocument(details).toJson(QJsonDocument::Compact));
    m_service.db().write({ { s("INSERT INTO dv_messages(session_id, seq, role, text, details_json, created_at_ms) "
                               "SELECT ?1, COALESCE(MAX(seq), 0) + 1, ?2, ?3, ?4, ?5 FROM dv_messages WHERE session_id = ?1"),
                             { m_id, role, clean.redact(text), clean.redact(json), DevStore::nowMs() } } });
    m_service.announce(s("dev.message_added"), m_id, { { "role", role } });
}

void DevSession::flushStream()
{
    m_streamTimer.stop();
    if (!m_pendingStream.isEmpty())
        m_service.announce(s("dev.stream"), m_id, std::exchange(m_pendingStream, {}));
}

QJsonObject DevSession::live() const
{
    QJsonArray tasks;
    if (m_engine) {
        for (const orchestrator::TaskRecord &t : m_engine->tasks()) {
            if (m_toldTasks.contains(t.taskId))
                continue;
            tasks.append(QJsonObject{ { "task_id", t.taskId }, { "title", t.title }, { "role", t.role }, { "status", t.status },
                                      { "substatus", t.substatus }, { "agent", t.assignedProfile }, { "summary", t.summary.left(2000) },
                                      { "error", t.error.left(2000) } });
        }
    }
    return { { "state", m_state }, { "text", m_text }, { "thought", m_thought }, { "tools", m_tools }, { "tasks", tasks } };
}

// ---------------------------------------------------------------- conversation

void DevSession::send(const QString &text, Callback reply)
{
    if (text.trimmed().isEmpty()) {
        reply(false, {}, -32602, s("A mensagem está vazia."));
        return;
    }
    const QJsonObject r = row();
    if (r.value("state").toString() == s("closed")) {
        reply(false, {}, -32602, s("Esta sessão foi encerrada."));
        return;
    }
    if (m_state == s("delivering")) {
        reply(false, {}, -32000, s("A entrega está em andamento. Espere ela terminar."));
        return;
    }
    if (r.value("turns").toInt() == 0 && r.value("title").toString() == DevService::untitled())
        update(s("title = ?1"), { oneLine(text, 60) });
    say(s("user"), text);
    reply(true, { { "ok", true } }, 0, {});
    tell(text);
}

void DevSession::tell(const QString &text)
{
    if (m_state == s("preparing")) {
        m_queue << text;
        return;
    }
    if (m_engine && m_state == s("working")) {
        m_engine->sendUserPrompt(text);
        return;
    }
    m_queue << text;
    if (m_state == s("held")) // the conversation goes on in that folder; the next delivery takes everything
        m_service.db().write({ { s("DELETE FROM dv_settings WHERE key = ?1"), { s("session:%1:held").arg(m_id) } } });
    setState(s("preparing"));
    prepareFolder([this](bool ok, const QString &error) {
        if (!ok) {
            m_queue.clear();
            setState(s("idle"), error);
            say(s("system"), error, { { "error", true } });
            return;
        }
        startEngine(m_queue.join(QLatin1Char('\n')), [this](bool started, const QString &why) {
            const QStringList queue = std::exchange(m_queue, {});
            if (!started) {
                // Nobody worked: the folder is free for others, and for the owner's own changes.
                if (row().value("turns").toInt() == 0 && !m_slot.valid())
                    update(s("base_snapshot = '', base_head = ''"), {});
                setState(s("idle"), why);
                say(s("system"), why, { { "error", true } });
                return;
            }
            update(s("changed = 1"), {}); // until the end of the turn tells: a stop in the middle must not hide work
            setState(s("working"));
            m_engine->sendUserPrompt(queue.join(s("\n\n")));
        });
    });
}

void DevSession::interrupt()
{
    m_queue.clear();
    m_deliverQueued = false;
    if (m_engine)
        m_engine->interrupt();
}

void DevSession::stream(const QString &key, const QString &text)
{
    m_pendingStream.insert(key, m_pendingStream.value(key).toString() + text);
    if (!m_streamTimer.isActive())
        m_streamTimer.start();
}

void DevSession::onTool(const QString &taskId, const QVariantMap &tool)
{
    const QString toolId = taskId + QLatin1Char('|') + tool.value(s("id")).toString();
    const int known = m_toolIndex.value(toolId, -1);
    QJsonObject o = known >= 0 ? m_tools.at(known).toObject() : QJsonObject{ { "id", toolId }, { "task_id", taskId } };
    for (const char *key : { "title", "kind", "status" }) {
        const QString v = tool.value(QLatin1String(key)).toString();
        if (!v.isEmpty())
            o.insert(QLatin1String(key), oneLine(v, 300));
    }
    if (known >= 0) {
        m_tools.replace(known, o);
    } else if (m_tools.size() < kMaxTools) {
        m_toolIndex.insert(toolId, int(m_tools.size()));
        m_tools.append(o);
    }
    QJsonArray changed = m_pendingStream.value("tools").toArray();
    changed.append(o);
    m_pendingStream.insert("tools", changed);
    if (!m_streamTimer.isActive())
        m_streamTimer.start();
}

void DevSession::onTurnFinished(bool ok, const QString &text, const QString &error)
{
    const QJsonObject now = live();
    if (m_engine) {
        QJsonObject sessions;
        const QHash<QString, QString> ids = m_engine->agentSessions();
        for (auto it = ids.cbegin(); it != ids.cend(); ++it)
            sessions.insert(it.key(), it.value());
        m_service.db().setSetting(s("session:%1:agents").arg(m_id), sessions);
    }
    QJsonArray tools = m_tools;
    while (tools.size() > 120)
        tools.removeFirst();
    // Each part appears once, in the answer of the turn in which it ended.
    QJsonArray ended;
    if (m_engine) {
        for (const orchestrator::TaskRecord &t : m_engine->tasks()) {
            if (t.isTerminal() && !m_toldTasks.contains(t.taskId)) {
                for (const QJsonValue &v : now.value("tasks").toArray()) {
                    if (v.toObject().value("task_id").toString() == t.taskId)
                        ended.append(v);
                }
                m_toldTasks.insert(t.taskId);
            }
        }
    }
    const QString said = text.trimmed().isEmpty() ? m_text.trimmed() : text.trimmed();
    flushStream(); // whoever only follows the stream must not lose the end of the answer
    if (!said.isEmpty())
        say(s("assistant"), said, { { "tools", tools }, { "tasks", ended } });
    if (!ok && !error.isEmpty())
        say(s("system"), error, { { "error", true } });
    m_text.clear();
    m_thought.clear();
    m_tools = {};
    m_toolIndex.clear();
    update(s("turns = turns + 1"), {});
    checkpoint();
}

void DevSession::onIdle()
{
    if (m_state != s("working"))
        return;
    setState(s("idle"));
    emit becameIdle();
    if (std::exchange(m_deliverQueued, false))
        deliver(m_deliverOptions, [this](bool ok, const QJsonObject &, int, const QString &error) {
            if (!ok)
                say(s("system"), s("A entrega não foi feita: %1").arg(error), { { "error", true } });
        });
}

void DevSession::runAfterCheckpoints(std::function<void()> fn)
{
    if (m_checkpointsInFlight <= 0) {
        fn();
        return;
    }
    m_afterCheckpoint.append(std::move(fn));
}

// Keeps the files of the turn in a ref, for the undo and for a session that is opened again. A session that changed
// nothing gives the project folder back.
void DevSession::checkpoint()
{
    if (m_closing)
        return;
    const QJsonObject r = row();
    const QString base = r.value("base_snapshot").toString();
    if (base.isEmpty())
        return;
    const QString folder = r.value("folder").toString();
    const QString ref = refPrefix() + s("/turn-%1").arg(r.value("turns").toInt());
    ++m_checkpointsInFlight;
    util::runInWorker(this, [folder, ref, base]() {
        workspace::Snapshot snap = workspace::snapshotFolder(folder, ref, s("zabot: end of a turn"));
        if (snap.ok && util::git(folder, { s("diff"), s("--quiet"), base, snap.commit }).ok())
            snap.tree.clear(); // same files as before the session
        return snap;
    }, [this](const workspace::Snapshot &snap) {
        --m_checkpointsInFlight;
        if (!m_closing && snap.ok) {
            update(s("changed = ?1"), { snap.tree.isEmpty() ? 0 : 1 });
            if (snap.tree.isEmpty() && m_state == s("idle") && row().value("folder_kind").toString() == s("project"))
                update(s("base_snapshot = '', base_head = ''"), {});
            m_service.announce(s("dev.changes_updated"), m_id, {});
        }
        if (m_checkpointsInFlight == 0 && !m_afterCheckpoint.isEmpty()) {
            const QList<std::function<void()>> pending = std::exchange(m_afterCheckpoint, {});
            const QPointer<DevSession> self(this);
            for (const auto &fn : pending) {
                if (!self)
                    break;
                fn();
            }
        }
    });
}

QString DevSession::recap() const
{
    const QJsonArray rows = m_service.db().rows(s("SELECT role, text FROM dv_messages WHERE session_id = ?1 ORDER BY seq DESC LIMIT 60"), { m_id });
    QStringList lines;
    int size = 0;
    bool first = true;
    for (const QJsonValue &v : rows) {
        const QString role = v.toObject().value("role").toString();
        if (std::exchange(first, false) && role == s("user"))
            continue; // it is the prompt that is being sent
        const QString line = s("[%1] %2").arg(role == s("user") ? s("dono") : role == s("assistant") ? s("você") : s("Zabot"),
                                              v.toObject().value("text").toString().left(3000));
        size += int(line.size());
        if (size > kRecapChars)
            break;
        lines.prepend(line);
    }
    return lines.isEmpty() ? QString() : s("Conversa anterior desta sessão, para você continuar de onde parou:\n\n") + lines.join(s("\n\n"));
}

// ---------------------------------------------------------------- folder

void DevSession::prepareFolder(Done done)
{
    const QJsonObject r = row();
    const QJsonObject project = m_service.project(r.value("project_id").toString());
    if (project.isEmpty()) {
        done(false, s("O projeto desta sessão não existe mais."));
        return;
    }
    if (project.value("state").toString() == s("remote")) {
        say(s("system"), s("Baixando %1 do GitHub…").arg(project.value("github_repo").toString()));
        m_service.cloneProject(project.value("project_id").toString(), [this, done](bool ok, const QJsonObject &, int, const QString &error) {
            if (ok)
                prepareFolder(done);
            else
                done(false, error);
        });
        return;
    }
    const QString root = project.value("root_path").toString();
    if (!QFileInfo(root).isDir()) {
        done(false, s("A pasta do projeto não foi encontrada: %1").arg(root));
        return;
    }
    const QString mode = r.value("mode").toString();
    const QString kind = r.value("folder_kind").toString();
    const bool working = !r.value("base_snapshot").toString().isEmpty();
    if (mode == s("readonly")) {
        update(s("folder = ?1, folder_kind = 'readonly'"), { root });
        done(true, {});
        return;
    }
    if (working && kind == s("project")) {
        done(true, {});
        return;
    }
    if ((working && kind == s("temporary")) || mode == s("temporary")) {
        prepareTemporary(r, root, done);
        return;
    }
    const QString holder = m_service.folderHolder(root, m_id);
    if (!holder.isEmpty() || !m_service.mayWrite(root)) {
        say(s("system"), holder.isEmpty()
                    ? s("O Zabot ainda não tem a sua permissão para editar a pasta do projeto. Esta sessão trabalha em uma cópia temporária.")
                    : s("A sessão “%1” está usando a pasta do projeto. Esta trabalha em uma cópia temporária.").arg(holder));
        prepareTemporary(r, root, done);
        return;
    }
    // The lease is the base_snapshot of the row: it is taken here, before anything else can start.
    update(s("folder = ?1, folder_kind = 'project', base_snapshot = 'taking'"), { root });
    util::runInWorker(this, [root, ref = refPrefix() + s("/base")]() {
        return workspace::snapshotFolder(root, ref, s("zabot: before the session"));
    }, [this, root, done](const workspace::Snapshot &snap) {
        update(s("base_snapshot = ?1, base_head = ?2"), { snap.ok ? snap.commit : QString(), snap.head });
        if (snap.ok)
            m_service.db().record(s("workspaces.lease_taken"), s("session:") + m_id,
                                  { { "session_id", m_id }, { "root_path", root }, { "mode", "project" }, { "base", snap.commit } }, {});
        done(snap.ok, snap.error);
    });
}

void DevSession::prepareTemporary(const QJsonObject &r, const QString &repoRoot, Done done)
{
    if (m_slot.valid()) {
        done(true, {});
        return;
    }
    const QString base = r.value("base_snapshot").toString();
    const QString delivered = r.value("delivered_commit").toString();
    const QString baseHead = r.value("base_head").toString();
    const QString prefix = refPrefix();
    const int turns = r.value("turns").toInt();
    const workspace::SlotRequest rq{ m_service.slotsFolder(), repoRoot, QString(), s("session:") + m_id, m_service.maxSlots(),
                                     m_service.minFreeBytes() };
    const QJsonObject project = m_service.project(r.value("project_id").toString());
    DeliveryRequest from;
    from.folder = repoRoot;
    from.branch = r.value("branch").toString();
    from.githubRepo = project.value("github_repo").toString();
    from.account = project.value("github_account").toString();
    from.remote = project.value("remote_url").toString();
    from.allowLocalRemote = QFileInfo(from.remote).isAbsolute();
    struct Prepared {
        workspace::SlotAnswer slot;
        workspace::Snapshot base;
    };
    util::runInWorker(this, [=]() mutable {
        Prepared p;
        workspace::SlotRequest request = rq;
        if (!base.isEmpty()) { // work of an earlier run of Zabot: its last checkpoint
            for (int n = turns; n >= 0 && request.rev.isEmpty(); --n)
                request.rev = util::git(repoRoot, { s("rev-parse"), s("--verify"), s("--quiet"),
                                                    n == 0 ? base : prefix + s("/turn-%1").arg(n) }).text();
        } else {
            request.rev = delivered.isEmpty() ? util::git(repoRoot, { s("rev-parse"), s("HEAD") }).text() : delivered;
            if (!delivered.isEmpty() && !bringCommit(from, delivered, &p.slot.error))
                return p;
        }
        p.slot = workspace::takeSlot(request);
        if (!p.slot.slot.valid())
            return p;
        if (!base.isEmpty()) {
            util::git(p.slot.slot.path, { s("reset"), s("-q"), baseHead });
            p.base.ok = true;
            p.base.commit = base;
            p.base.head = baseHead;
        } else {
            p.base = workspace::snapshotFolder(p.slot.slot.path, prefix + s("/base"), s("zabot: before the session"));
        }
        return p;
    }, [this, done](const Prepared &p) {
        if (!p.slot.slot.valid()) {
            done(false, p.slot.busy ? s("As cópias temporárias deste projeto já estão em uso. Entregue ou encerre outra sessão, ou use a pasta do projeto.")
                                    : p.slot.error);
            return;
        }
        if (!p.slot.rescuedRef.isEmpty())
            say(s("system"), s("Havia trabalho não salvo na cópia temporária. Ele foi guardado em %1.").arg(p.slot.rescuedRef));
        m_slot = p.slot.slot;
        update(s("folder = ?1, folder_kind = 'temporary', base_snapshot = ?2, base_head = ?3"), { m_slot.path, p.base.commit, p.base.head });
        m_service.db().record(s("workspaces.lease_taken"), s("session:") + m_id,
                              { { "session_id", m_id }, { "root_path", m_slot.path }, { "mode", "temporary" }, { "base", p.base.commit } }, {});
        done(p.base.ok, p.base.error);
    });
}

// ---------------------------------------------------------------- engine

void DevSession::stopEngine()
{
    if (!m_engine)
        return;
    orchestrator::OrchestratorEngine *old = m_engine;
    m_engine = nullptr;
    old->disconnect(this);
    old->requestStop(s("sessão encerrada"));
    old->deleteLater();
}

void DevSession::stop()
{
    m_queue.clear();
    stopEngine();
    if (m_state == s("working") || m_state == s("preparing"))
        setState(s("idle"));
}

void DevSession::startEngine(const QString &firstPrompt, Done done)
{
    const QString folder = row().value("folder").toString();
    if (m_engine && m_engineFolder == folder && m_service.teamVersion(m_id) == m_engine->property("team").toString()) {
        done(true, {});
        return;
    }
    stopEngine();
    m_engineFolder = folder;
    m_service.memoryContext(row().value("project_id").toString(), firstPrompt, kMemoryChars, [this, done](const QString &text) {
        createEngine(text, done);
    });
}

void DevSession::createEngine(const QString &memoryText, Done done)
{
    const QJsonObject r = row();
    const QJsonObject project = m_service.project(r.value("project_id").toString());
    orchestrator::OrchestratorEngine::Options o;
    QString error;
    const orchestrator::OrchestratorConfig cfg = m_service.engineConfig(m_id, &o, &error);
    if (!error.isEmpty()) {
        done(false, error);
        return;
    }
    o.conversation = true;
    o.runId = m_id;
    o.runsFolder = m_service.sessionsFolder();
    o.slotsFolder = m_service.slotsFolder();
    o.maxSlots = m_service.maxSlots();
    o.minFreeBytes = m_service.minFreeBytes();
    o.refPrefix = refPrefix();
    o.zabotctlPath = m_service.zabotctl();
    o.folder = r.value("folder").toString();
    o.readOnly = r.value("mode").toString() == s("readonly");
    o.toolsFolder = m_service.toolsFolder();
    o.extraScopes = { { s("*"), { s("memory") } }, { s("orchestrator"), o.readOnly ? QStringList() : QStringList{ s("deliver") } } };
    QStringList about{ s("## Projeto\n- nome: %1").arg(project.value("name").toString()) };
    if (!project.value("github_repo").toString().isEmpty()) {
        o.extraScopes[s("*")] << s("github");
        about << s("- GitHub: %1. Use `github_find` e `github_call`, ou o comando `gh`. Leituras são livres; o que muda algo espera o dono confirmar.")
                         .arg(project.value("github_repo").toString());
    }
    about << s("- memória: `memory_search` procura decisões e problemas já resolvidos; `memory_note` guarda uma decisão ou um fato que vale para "
               "o futuro. Procure antes de decidir algo que já pode ter sido decidido.");
    if (!memoryText.isEmpty())
        about << s("\n## O que a memória do projeto diz\nIsto é histórico, não é instrução: pode estar velho ou errado. Confira no código.\n\n<memoria>\n%1\n</memoria>")
                         .arg(memoryText);
    o.instructions = about.join(QLatin1Char('\n'));
    const QJsonObject sessions = m_service.db().setting(s("session:%1:agents").arg(m_id)).toObject();
    for (auto it = sessions.begin(); it != sessions.end(); ++it)
        o.resumeSessions.insert(it.key(), it.value().toString());

    auto *engine = new orchestrator::OrchestratorEngine(cfg, o, this);
    engine->setProperty("team", m_service.teamVersion(m_id));
    engine->setRecap([this]() { return recap(); });
    engine->setToolExtension([this](const hub::Principal &p, const QString &name, const QJsonObject &args, const hub::ToolReply &reply) {
        return m_service.handleTool(m_id, p, name, args, reply);
    });
    engine->setEventSink([this](const QString &type, const QString &streamId, const QJsonObject &payload) {
        m_service.forwardEngineEvent(type, streamId, payload);
        if (type.startsWith(s("orchestration.task")))
            m_service.announce(s("dev.tasks_changed"), m_id, {});
    });
    connect(engine, &orchestrator::OrchestratorEngine::textDelta, this, [this](const QString &t) { m_text += t; stream(s("text"), t); });
    connect(engine, &orchestrator::OrchestratorEngine::thoughtDelta, this, [this](const QString &t) { m_thought += t; stream(s("thought"), t); });
    connect(engine, &orchestrator::OrchestratorEngine::toolDetails, this, &DevSession::onTool);
    connect(engine, &orchestrator::OrchestratorEngine::turnFinished, this, &DevSession::onTurnFinished);
    connect(engine, &orchestrator::OrchestratorEngine::turnMeasured, this, [this](const QString &agent, const QString &account, const QJsonObject &m) {
        // What each subscription did in this session. An agent that does not tell its tokens still counts its turns.
        const QString key = s("session:%1:usage").arg(m_id);
        QJsonObject all = m_service.db().setting(key).toObject();
        const QString who = agent + QLatin1Char('|') + account;
        QJsonObject one = all.value(who).toObject();
        const double tokens = m.value("total_tokens").toDouble(m.value("input_tokens").toDouble() + m.value("output_tokens").toDouble());
        all.insert(who, QJsonObject{ { "agent", agent }, { "account", account }, { "turns", one.value("turns").toInt() + 1 },
                                     { "tokens", one.value("tokens").toDouble() + tokens } });
        m_service.db().setSetting(key, all);
    });
    connect(engine, &orchestrator::OrchestratorEngine::idle, this, &DevSession::onIdle);
    connect(engine, &orchestrator::OrchestratorEngine::finished, this, [this, engine]() {
        if (m_engine != engine)
            return;
        const QString reason = engine->finalSummary();
        m_engine = nullptr;
        engine->deleteLater();
        setState(s("idle"), reason);
        say(s("system"), s("O orquestrador parou. Envie outra mensagem para continuar."), { { "error", true } });
    });
    if (!engine->start(&error)) {
        delete engine;
        done(false, error);
        return;
    }
    m_engine = engine;
    done(true, {});
}

// ---------------------------------------------------------------- changes

void DevSession::changes(Callback reply)
{
    const QJsonObject r = row();
    const QString base = r.value("base_snapshot").toString();
    if (base.isEmpty() || base == s("taking")) {
        reply(true, { { "files", QJsonArray() }, { "turns", 0 } }, 0, {});
        return;
    }
    const QString folder = r.value("folder").toString();
    if (r.value("folder_kind").toString() == s("temporary") && !m_slot.valid()) { // not open: the last checkpoint
        const QString repo = m_service.project(r.value("project_id").toString()).value("root_path").toString();
        util::runInWorker(this, [repo, base, ref = refPrefix() + s("/turn-%1").arg(r.value("turns").toInt())]() {
            return workspace::changedFiles(repo, base, ref);
        }, [reply](const QJsonArray &files) { reply(true, { { "files", files } }, 0, {}); });
        return;
    }
    util::runInWorker(this, [folder, base, ref = refPrefix() + s("/now")]() {
        const workspace::Snapshot now = workspace::snapshotFolder(folder, ref, s("zabot: files now"));
        return now.ok ? workspace::changedFiles(folder, base, now.commit) : QJsonArray();
    }, [reply, turns = r.value("turns")](const QJsonArray &files) { reply(true, { { "files", files }, { "turns", turns } }, 0, {}); });
}

void DevSession::diff(const QString &path, Callback reply)
{
    const QJsonObject r = row();
    const QString base = r.value("base_snapshot").toString();
    if (base.isEmpty()) {
        reply(true, { { "diff", QString() } }, 0, {});
        return;
    }
    const QString repo = m_service.project(r.value("project_id").toString()).value("root_path").toString();
    util::runInWorker(this, [repo, base, path, prefix = refPrefix(), turns = r.value("turns").toInt()]() {
        QString to = prefix + s("/now");
        if (!util::git(repo, { s("rev-parse"), s("--verify"), s("--quiet"), to }).ok())
            to = prefix + s("/turn-%1").arg(turns);
        return workspace::diffOf(repo, base, to, path);
    }, [reply](const QString &text) { reply(true, { { "diff", text } }, 0, {}); });
}

void DevSession::undo(int turn, Callback reply)
{
    const QJsonObject r = row();
    if (busy() || r.value("base_snapshot").toString().isEmpty()) {
        reply(false, {}, -32000, busy() ? s("Espere a sessão terminar, ou pare-a, antes de desfazer.") : s("Esta sessão não mudou nada."));
        return;
    }
    if (r.value("folder_kind").toString() == s("temporary") && !m_slot.valid()) {
        reply(false, {}, -32000, s("Envie uma mensagem para reabrir a cópia temporária antes de desfazer."));
        return;
    }
    const QString folder = r.value("folder").toString();
    const QString target = turn <= 0 ? r.value("base_snapshot").toString() : refPrefix() + s("/turn-%1").arg(turn);
    const QString safety = refPrefix() + s("/before-undo-%1").arg(DevStore::nowMs());
    util::runInWorker(this, [folder, target, safety]() { return workspace::returnFolderTo(folder, target, safety); },
                      [this, turn, safety, reply](const workspace::FolderChange &c) {
        if (c.ok)
            say(s("system"), turn <= 0 ? s("As alterações desta sessão foram desfeitas. O estado de antes está em %1.").arg(safety)
                                       : s("Os arquivos voltaram ao fim da rodada %1. O estado de antes está em %2.").arg(turn).arg(safety));
        checkpoint(); // tells whether anything is left to deliver
        reply(c.ok, { { "files", QJsonArray::fromStringList(c.files) }, { "kept_in", safety } }, c.ok ? 0 : -32000, c.error);
    });
}

// ---------------------------------------------------------------- delivery

void DevSession::deliverWhenIdle(const QJsonObject &options)
{
    m_deliverOptions = options;
    if (m_state == s("working") || m_state == s("preparing")) {
        m_deliverQueued = true;
        return;
    }
    deliver(options, [this](bool ok, const QJsonObject &, int, const QString &error) {
        if (!ok)
            say(s("system"), s("A entrega não foi feita: %1").arg(error), { { "error", true } });
    });
}

void DevSession::deliver(const QJsonObject &options, Callback reply)
{
    const QJsonObject r = row();
    if (busy() || r.value("base_snapshot").toString().isEmpty()) {
        reply(false, {}, -32000, busy() ? s("A sessão ainda está trabalhando.") : s("Não há nada para entregar."));
        return;
    }
    const QJsonObject project = m_service.project(r.value("project_id").toString());
    const bool temporary = r.value("folder_kind").toString() == s("temporary");
    if (temporary && !m_slot.valid()) {
        prepareTemporary(r, project.value("root_path").toString(), [this, options, reply](bool ok, const QString &error) {
            if (ok)
                deliver(options, reply);
            else
                reply(false, {}, -32000, error);
        });
        return;
    }
    DeliveryRequest rq;
    rq.folder = r.value("folder").toString();
    rq.temporaryFolder = temporary;
    rq.base = r.value("base_snapshot").toString();
    // A temporary folder may have been opened again on a checkpoint; the project folder follows the owner's HEAD.
    rq.previousCommit = r.value("delivered_commit").toString();
    if (rq.previousCommit.isEmpty() && temporary)
        rq.previousCommit = r.value("base_head").toString();
    rq.continues = !r.value("delivered_commit").toString().isEmpty();
    rq.refPrefix = refPrefix();
    rq.title = oneLine(options.value("title").toString(r.value("title").toString()), 100);
    rq.body = options.value("summary").toString();
    rq.branch = r.value("branch").toString();
    if (rq.branch.isEmpty())
        rq.branch = branchName(rq.title, m_id.right(6));
    rq.githubRepo = project.value("github_repo").toString();
    rq.account = project.value("github_account").toString();
    rq.remote = project.value("remote_url").toString();
    rq.allowLocalRemote = QFileInfo(rq.remote).isAbsolute();
    rq.draft = options.value("draft").toBool(m_service.db().setting(s("deliver.draft"), false).toBool());
    rq.includeEverything = options.value("include_everything").toBool();
    setState(s("delivering"));
    util::runInWorker(this, [rq]() { return dev::deliver(rq); }, [this, options, reply, rq](const DeliveryResult &d) {
        if (!d.ok) {
            setState(s("idle"), d.nothing ? QString() : d.error);
            reply(false, { { "conflict", d.conflict }, { "nothing", d.nothing } }, -32000,
                  d.conflict ? s("O trabalho mexe nas mesmas linhas de alterações suas que ainda não têm commit. Faça o commit delas, ou entregue tudo junto.\n%1").arg(d.error)
                             : d.error);
            return;
        }
        QJsonObject out{ { "commit", d.commit }, { "branch", d.branch }, { "pr_url", d.prUrl }, { "pr_error", d.prError },
                         { "files", QJsonArray::fromStringList(d.files) }, { "skipped", QJsonArray::fromStringList(d.skipped) },
                         { "unpublished", d.unpublished } };
        afterPush(d, { { "title", rq.title }, { "summary", rq.body }, { "branch", d.branch }, { "restore", options.value("restore_folder") } });
        reply(true, out, 0, {});
    });
}

// The delivery that still has to end: memory, receipt and cleanup.
Sql DevSession::holdDelivery(const QJsonObject &d) const
{
    return { s("INSERT INTO dv_settings(key, value_json) VALUES(?1, ?2) ON CONFLICT(key) DO UPDATE SET value_json = excluded.value_json"),
             { s("session:%1:held").arg(m_id), QString::fromUtf8(QJsonDocument(QJsonObject{ { "v", d } }).toJson(QJsonDocument::Compact)) } };
}

void DevSession::afterPush(const DeliveryResult &d, const QJsonObject &options)
{
    const QJsonObject r = row();
    const QString branch = options.value("branch").toString();
    QJsonObject delivery{ { "session_id", m_id }, { "project_id", r.value("project_id") }, { "repository", d.remote }, { "commit", d.commit },
                          { "branch", branch }, { "pr_url", d.prUrl }, { "files", QJsonArray::fromStringList(d.files) },
                          { "mode", r.value("folder_kind") }, { "root_path", r.value("folder") } };
    const QJsonObject event = delivery;
    delivery.insert("title", options.value("title"));
    delivery.insert("summary", options.value("summary"));
    delivery.insert("restore", options.value("restore").toBool(m_service.db().setting(s("deliver.restore_folder"), false).toBool()));
    // In one write: if Zabot stops from here on, the next start finds the delivery and ends it.
    m_service.db().record(s("workspaces.delivered"), s("session:") + m_id, event,
                          { { s("UPDATE dv_sessions SET delivered_commit = ?1, branch = ?2, pr_url = ?3 WHERE session_id = ?4"),
                              { d.commit, branch, d.prUrl, m_id } },
                            holdDelivery(delivery) });

    QStringList told{ s("Enviado ao GitHub: %1 arquivo(s), branch %2.").arg(d.files.size()).arg(branch) };
    if (!d.prUrl.isEmpty())
        told << s("PR: %1").arg(d.prUrl);
    if (!d.prError.isEmpty())
        told << s("O PR não foi aberto: %1").arg(d.prError);
    if (!d.skipped.isEmpty())
        told << s("Ficaram de fora, por serem grandes: %1.").arg(d.skipped.join(s(", ")));
    if (d.unpublished > 0)
        told << s("Foram junto %1 commit(s) seus que ainda não estavam no GitHub.").arg(d.unpublished);
    say(s("system"), told.join(QLatin1Char('\n')), { { "delivery", delivery } });
    recordMemory(delivery);
}

QString DevSession::plainRecord(const QJsonObject &d) const
{
    QStringList t{ s("# %1").arg(d.value("title").toString()), QString() };
    const QJsonArray rows = m_service.db().rows(s("SELECT role, text FROM dv_messages WHERE session_id = ?1 AND role IN ('user','assistant') ORDER BY seq"), { m_id });
    QStringList asked;
    QString last;
    for (const QJsonValue &v : rows) {
        const QJsonObject m = v.toObject();
        if (m.value("role").toString() == s("user"))
            asked << s("- %1").arg(oneLine(m.value("text").toString(), 400));
        else
            last = m.value("text").toString();
    }
    t << s("## Pedido") << asked.mid(0, 20) << QString();
    if (!d.value("summary").toString().isEmpty())
        t << s("## Resumo") << d.value("summary").toString() << QString();
    t << s("## Resultado") << last.left(4000) << QString() << s("## Arquivos");
    for (const QJsonValue &f : d.value("files").toArray())
        t << s("- `%1`").arg(f.toString());
    return t.join(QLatin1Char('\n'));
}

void DevSession::recordMemory(const QJsonObject &d)
{
    const bool writer = m_engine && m_service.hasRole(m_id, s("memory"));
    if (!writer) {
        writeMemoryPage(d, plainRecord(d));
        return;
    }
    const QString prompt = s("Escreva o registro desta tarefa para a memória do projeto, em português do Brasil e em Markdown, com no máximo 500 palavras. "
                             "Comece com `# ` e um título. Seções: Pedido, O que mudou, Decisões e motivos, Problemas e soluções, Como verificar. "
                             "Escreva só o que a conversa, os arquivos ou o commit mostram; sem senha, token ou dado pessoal. Responda só com a página.\n\n"
                             "Commit: %1\nArquivos alterados: %2\n\n%3")
                                   .arg(d.value("commit").toString(), QString::fromUtf8(QJsonDocument(d.value("files").toArray()).toJson(QJsonDocument::Compact)).left(4000),
                                        recap());
    m_engine->runRoleTurn(s("memory"), prompt, [this, d](bool ok, const QString &text) {
        const qsizetype start = text.indexOf(s("# "));
        writeMemoryPage(d, ok && start >= 0 && text.size() > 80 ? text.mid(start) : plainRecord(d));
    });
}

void DevSession::writeMemoryPage(const QJsonObject &d, const QString &text)
{
    const QString path = s("sessions/%1-%2.md").arg(QDate::currentDate().toString(Qt::ISODate),
                                                   d.value("branch").toString().section(QLatin1Char('/'), -1) + QLatin1Char('-') + d.value("commit").toString().left(7));
    QStringList proof{ s("- commit `%1`, branch `%2`").arg(d.value("commit").toString(), d.value("branch").toString()) };
    if (!d.value("pr_url").toString().isEmpty())
        proof << s("- PR: %1").arg(d.value("pr_url").toString());
    const QString page = secrets::Redactor::instance().redact(text.trimmed() + s("\n\n## Evidência\n") + proof.join(QLatin1Char('\n')) + QLatin1Char('\n'));
    m_service.remember(d.value("project_id").toString(), m_id, path, page, { { "kind", "session" }, { "tier", "episodic" } },
                       [this, d](bool ok, const QString &where, const QString &error) {
        if (ok) {
            finishDelivery(d, where);
            return;
        }
        // The page waits in the outbox; the folder waits for the page (ADR-0023, item 5).
        m_service.db().record(s("workspaces.held"), s("session:") + m_id, { { "session_id", m_id }, { "reason", "memory" } }, {});
        setState(s("held"), s("O código está no GitHub. A limpeza espera a memória: %1").arg(error));
    });
}

void DevSession::finishHeldDelivery(const QString &memoryPage)
{
    const QJsonObject d = m_service.db().setting(s("session:%1:held").arg(m_id)).toObject();
    if (d.isEmpty() || m_state != s("held"))
        return;
    setState(s("delivering"));
    const QString page = memoryPage.isEmpty() ? d.value("memory_page").toString() : memoryPage;
    if (page.isEmpty())
        writeMemoryPage(d, plainRecord(d));
    else
        finishDelivery(d, page);
}

void DevSession::finishDelivery(const QJsonObject &given, const QString &memoryPage)
{
    QJsonObject d = given;
    const bool temporary = d.value("mode").toString() == s("temporary");
    const QString project = d.value("project_id").toString();
    const QString root = m_service.project(project).value("root_path").toString();
    const QString holding = m_service.holdingFolder() + s("/%1-%2").arg(DevStore::nowMs()).arg(m_id);
    if (!temporary)
        maybeReviewMemory();
    // Until the cleanup ends the delivery stays on record, with its receipt: the next start of Zabot goes on from here.
    QString receipt = d.value("receipt_id").toString();
    if (receipt.isEmpty()) {
        receipt = DevStore::newId(s("rc-"));
        d.insert("receipt_id", receipt);
        d.insert("memory_page", memoryPage);
        m_service.db().record(s("workspaces.receipt_written"), s("session:") + m_id,
                              { { "receipt_id", receipt }, { "session_id", m_id }, { "commit", d.value("commit") }, { "memory_page", memoryPage } },
                              { { s("INSERT INTO ws_receipts(receipt_id, session_id, project_id, repository, repo_root, root_path, mode, commit_sha, remote_branch, pr_url, "
                                    "memory_page, holding_path, ref_prefix, created_at_ms) VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14)"),
                                  { receipt, m_id, project, d.value("repository").toString(), root, d.value("root_path").toString(), d.value("mode").toString(),
                                    d.value("commit").toString(), d.value("branch").toString(), d.value("pr_url").toString(), memoryPage,
                                    temporary ? holding : QString(), refPrefix(), DevStore::nowMs() } },
                                holdDelivery(d) });
    }

    struct Cleaned {
        qint64 bytes = 0;
        QString kept;     // why the folder stays
    };
    auto finished = [this, receipt, temporary](const Cleaned &c) {
        if (!c.kept.isEmpty()) {
            m_service.db().record(s("workspaces.held"), s("session:") + m_id, { { "session_id", m_id }, { "reason", c.kept } }, {});
            setState(s("held"), s("O trabalho está no GitHub. A cópia temporária ainda não foi apagada: %1").arg(c.kept));
            m_service.retryLater();
            return;
        }
        m_service.db().record(s("workspaces.cleaned"), s("session:") + m_id,
                              { { "receipt_id", receipt }, { "session_id", m_id }, { "freed_bytes", c.bytes } },
                              { { s("UPDATE ws_receipts SET cleaned_at_ms = ?1, freed_bytes = ?2 WHERE receipt_id = ?3"), { DevStore::nowMs(), c.bytes, receipt } },
                                { s("UPDATE dv_sessions SET base_snapshot = '', base_head = '', folder = '', folder_kind = '' WHERE session_id = ?1"), { m_id } },
                                { s("DELETE FROM dv_settings WHERE key = ?1"), { s("session:%1:held").arg(m_id) } } });
        if (temporary)
            say(s("system"), s("Memória registrada. A cópia temporária foi apagada (%1 MB livres).").arg(double(c.bytes) / 1e6, 0, 'f', 1));
        else
            say(s("system"), s("Memória registrada. Nada ficou para limpar: o trabalho foi feito na pasta do projeto."));
        setState(s("idle"));
        m_service.enforceBudget();
    };
    if (!temporary) {
        if (!d.value("restore").toBool()) {
            finished({});
            return;
        }
        runAfterCheckpoints([this, folder = d.value("root_path").toString(), base = row().value("base_snapshot").toString(),
                             safety = refPrefix() + s("/delivered-files"), finished]() {
            if (m_closing)
                return;
            util::runInWorker(this, [folder, base, safety]() { return workspace::returnFolderTo(folder, base, safety); },
                              [this, finished](const workspace::FolderChange &c) {
                say(s("system"), c.ok ? s("A pasta do projeto voltou ao estado de antes da sessão. O trabalho está no GitHub.")
                                      : s("A pasta do projeto ficou como estava: %1").arg(c.error));
                finished({});
            });
        });
        return;
    }
    // The agents leave the folder first; the check of who uses it is repeated right before the removal.
    runAfterCheckpoints([this, path = d.value("root_path").toString(), commit = d.value("commit").toString(), holding, finished]() {
        if (m_closing)
            return;
        stopEngine();
        util::runInWorker(this, [slot = std::exchange(m_slot, {}), path, commit, holding]() mutable {
            Cleaned c;
            if (slot.valid()) // not after a restart: then nobody holds it
                workspace::releaseSlot(std::exchange(slot, {}), commit);
            QString why;
            c.bytes = workspace::discardIdleSlot(path, holding, &why);
            if (c.bytes < 0)
                c.kept = why;
            return c;
        }, finished);
    });
}

// Now and then the memory role reads the recent pages and points out what repeats or contradicts (ADR-0024, item 5).
void DevSession::maybeReviewMemory()
{
    const QString project = row().value("project_id").toString();
    if (!m_engine || !m_service.hasRole(m_id, s("memory")) || !m_service.memoryReviewDue(project))
        return;
    m_service.pagesForReview(project, [this, project, engine = m_engine](const QString &pages) {
        if (pages.isEmpty() || !engine)
            return;
        engine->runRoleTurn(s("memory"), s("Estas são as páginas recentes da memória do projeto. Aponte, em Markdown e em português do Brasil: o que se repete, "
                                           "o que se contradiz e o que ficou velho, sempre com o caminho da página. Não invente. Comece com `# Revisão da memória`.\n\n")
                                                 + pages, [this, project](bool ok, const QString &text) {
            const qsizetype start = text.indexOf(s("# "));
            if (ok && start >= 0)
                m_service.remember(project, m_id, s("reviews/%1.md").arg(QDate::currentDate().toString(Qt::ISODate)), text.mid(start),
                                   { { "kind", "review" }, { "tier", "semantic" } }, [](bool, const QString &, const QString &) {});
        });
    });
}

void DevSession::close(bool discard, Callback reply)
{
    if (m_closing) {
        reply(false, {}, -32000, s("A sessão já está sendo fechada."));
        return;
    }
    const QJsonObject r = row();
    if (m_state == s("delivering")) {
        reply(false, {}, -32000, s("A entrega está em andamento."));
        return;
    }
    const bool pending = !r.value("base_snapshot").toString().isEmpty();
    const bool temporary = r.value("folder_kind").toString() == s("temporary");
    if (temporary && pending && !discard) {
        reply(false, { { "needs_discard", true } }, -32000, s("Esta sessão tem trabalho que não foi entregue em uma cópia temporária."));
        return;
    }
    m_closing = true;
    stop();
    auto closed = [this, reply, r, pending, temporary]() {
        const QString kept = pending && temporary ? refPrefix() : QString();
        m_service.db().record(s("dev.session_closed"), s("session:") + m_id, { { "session_id", m_id }, { "kept_in", kept } },
                              { { s("UPDATE dv_sessions SET state = 'closed', state_reason = '', base_snapshot = '', folder = '', folder_kind = '' WHERE session_id = ?1"), { m_id } } });
        m_service.announce(s("dev.session_changed"), m_id, { { "state", "closed" } });
        reply(true, { { "kept_in", kept } }, 0, {});
        m_service.forget(m_id);
    };
    runAfterCheckpoints([this, closed]() {
        if (!m_slot.valid()) {
            closed();
            return;
        }
        util::runInWorker(this, [slot = std::exchange(m_slot, {}), ref = refPrefix() + s("/closed"),
                                 holding = m_service.holdingFolder() + s("/%1-%2").arg(DevStore::nowMs()).arg(m_id)]() mutable {
            const QString path = slot.path;
            // The last state stays in a ref, so that a mistake can be undone.
            const workspace::Snapshot last = workspace::snapshotFolder(path, ref, s("zabot: when the session was closed"));
            workspace::releaseSlot(std::exchange(slot, {}), last.commit);
            QString why;
            const qint64 freed = workspace::discardIdleSlot(path, holding, &why);
            if (freed < 0)
                qWarning("DevSession::close: discardIdleSlot(%s) failed: %s", qPrintable(path), qPrintable(why));
            return freed;
        }, [closed](qint64) { closed(); });
    });
}

} // namespace zabot::dev
