#include "GoalEngine.h"

#include "Git.h"
#include "ProcessTask.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>
#include <memory>
#include <numeric>
#include <cmath>
#include <unistd.h>

namespace zabot::goals {

namespace {

qint64 now() { return QDateTime::currentMSecsSinceEpoch(); }

QString oneLine(QString s, int max)
{
    s.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
    s = s.trimmed();
    if (s.size() > max)
        s = s.left(max - 1) + QStringLiteral("…");
    return s;
}

QString tail(const QString &s, int max)
{
    if (s.size() <= max)
        return s;
    return QStringLiteral("[…]\n") + s.right(max);
}

// Summary of an agent answer: the last non-empty paragraph, on a single line.
QString summarize(const QString &text)
{
    // Agents stream their narration first and end with the short summary the prompt asks for (benchmarks,
    // 2026-12-18: the start of the narration ended up in the history), so the summary is taken from the end:
    // the last lines of the last paragraph that fit, or the tail of a single long line.
    constexpr int kMax = 280;
    const QStringList paras = text.split(QRegularExpression(QStringLiteral("\\n\\s*\\n")), Qt::SkipEmptyParts);
    const QStringList lines = (paras.isEmpty() ? text : paras.last()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    QString out;
    for (qsizetype i = lines.size() - 1; i >= 0; --i) {
        const QString line = oneLine(lines[i], 100000);
        if (line.isEmpty())
            continue;
        const QString joined = out.isEmpty() ? line : line + QLatin1Char(' ') + out;
        if (!out.isEmpty() && joined.size() > kMax)
            break;
        out = joined;
    }
    if (out.size() > kMax)
        out = QStringLiteral("…") + out.right(kMax - 1);
    return out;
}

QString isoNow() { return QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")); }

} // namespace

GoalEngine::GoalEngine(GoalSpec spec, Options opts, QObject *parent)
    : QObject(parent), m_spec(std::move(spec)), m_opts(std::move(opts))
{
    m_waitTimer.setSingleShot(true);
    connect(&m_waitTimer, &QTimer::timeout, this, [this]() {
        auto action = std::move(m_waitAction);
        m_waitAction = nullptr;
        if (action && !m_finished)
            action();
    });
    connect(&m_monitorTimer, &QTimer::timeout, this, [this]() { triggerMonitor(QStringLiteral("tempo")); });
    m_deadlineTimer.setSingleShot(true);
    connect(&m_deadlineTimer, &QTimer::timeout, this, [this]() {
        requestStop(QStringLiteral("limite de horas da spec atingido"), QStringLiteral("limit_reached"));
    });
    m_forceStopTimer.setSingleShot(true);
    connect(&m_forceStopTimer, &QTimer::timeout, this, [this]() {
        if (!m_finished)
            finishRun(m_stopStatus, m_stopReason + QStringLiteral(" (encerrado à força após o prazo de parada)"));
    });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString &) { onControlChanged(); });
}

GoalEngine::~GoalEngine()
{
    for (AgentSlot *s : std::as_const(m_slots))
        s->shutdown();
    for (ProcessTask *t : std::as_const(m_tasks))
        t->cancel();
}

QString GoalEngine::newRunId(const QString &name)
{
    return QStringLiteral("%1-%2").arg(name, QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
}

std::optional<QJsonObject> GoalEngine::extractJsonObject(const QString &text)
{
    // 1) last ```json … ``` block
    static const QRegularExpression fence(QStringLiteral("```(?:json)?\\s*(\\{[\\s\\S]*?\\})\\s*```"));
    QRegularExpressionMatchIterator it = fence.globalMatch(text);
    std::optional<QJsonObject> found;
    while (it.hasNext()) {
        const QJsonDocument d = QJsonDocument::fromJson(it.next().captured(1).toUtf8());
        if (d.isObject())
            found = d.object();
    }
    if (found)
        return found;
    // 2) last balanced JSON object in the text
    int end = text.lastIndexOf(QLatin1Char('}'));
    while (end >= 0) {
        for (int start = text.lastIndexOf(QLatin1Char('{'), end); start >= 0;
             start = start > 0 ? text.lastIndexOf(QLatin1Char('{'), start - 1) : -1) {
            const QJsonDocument d = QJsonDocument::fromJson(text.mid(start, end - start + 1).toUtf8());
            if (d.isObject())
                return d.object();
        }
        end = end > 0 ? text.lastIndexOf(QLatin1Char('}'), end - 1) : -1;
    }
    return std::nullopt;
}

// ---------------------------------------------------------------------------------------------
// start, stop and control

bool GoalEngine::start(QString *error)
{
    const QString root = goalsRoot();
    if (root.isEmpty()) {
        dataRoot(error);
        return false;
    }
    m_startedMs = now();
    if (m_opts.resume) {
        m_runDir = root + QLatin1Char('/') + m_opts.runId;
        auto st = RunStore::loadState(m_runDir);
        if (!st) {
            *error = QStringLiteral("Run %1 não encontrado em %2.").arg(m_opts.runId, root);
            return false;
        }
        m_state = *st;
        if (m_state.status == QLatin1String("goal_met")) {
            *error = QStringLiteral("O run %1 já atingiu a meta; inicie um run novo.").arg(m_state.runId);
            return false;
        }
    } else {
        m_state.runId = m_opts.runId.isEmpty() ? newRunId(m_spec.name) : m_opts.runId;
        m_runDir = root + QLatin1Char('/') + m_state.runId;
        if (QFileInfo::exists(m_runDir + QStringLiteral("/run.json"))) {
            *error = QStringLiteral("Já existe um run com o id %1; use resume.").arg(m_state.runId);
            return false;
        }
        m_state.name = m_spec.name;
        m_state.createdAtMs = now();
        m_state.bestRef = QStringLiteral("refs/heads/zabot/goal/%1/best").arg(m_state.runId);
    }
    QDir().mkpath(m_runDir + QStringLiteral("/control"));
    QDir().mkpath(m_runDir + QStringLiteral("/logs"));

    m_lock = std::make_unique<QLockFile>(m_runDir + QStringLiteral("/run.lock"));
    m_lock->setStaleLockTime(0);
    if (!m_lock->tryLock(0)) {
        qint64 pid = 0;
        QString host, app;
        m_lock->getLockInfo(&pid, &host, &app);
        *error = QStringLiteral("O run %1 já está ativo (pid %2).").arg(m_state.runId).arg(pid);
        return false;
    }

    // A stale stop request does not apply to this execution.
    QFile::remove(m_runDir + QStringLiteral("/control/stop"));
    m_watcher.addPath(m_runDir + QStringLiteral("/control"));

    m_store = std::make_unique<RunStore>(m_runDir);
    const bool specChanged = m_opts.resume && m_state.specHash != QString::fromLatin1(m_spec.specHash);
    m_state.specPath = m_spec.specPath;
    m_state.specHash = QString::fromLatin1(m_spec.specHash);
    m_state.status = QStringLiteral("running");
    m_state.stopReason.clear();
    {
        QSaveFile copy(m_runDir + QStringLiteral("/spec.json"));
        if (copy.open(QIODevice::WriteOnly)) {
            copy.write(QJsonDocument(m_spec.raw).toJson(QJsonDocument::Indented));
            copy.commit();
        }
    }

    if (m_opts.resume) {
        QJsonObject p;
        p.insert("iteration", m_state.iteration);
        p.insert("spec_changed", specChanged);
        event(QStringLiteral("goals.run_resumed"), p);
        say(QStringLiteral("Retomando o run %1 na iteração %2.").arg(m_state.runId).arg(m_state.iteration));
    } else {
        QJsonObject p;
        p.insert("run_id", m_state.runId);
        p.insert("name", m_spec.name);
        p.insert("spec_hash", m_state.specHash);
        p.insert("lanes", m_spec.lanes);
        QJsonObject roles;
        for (auto it = m_spec.roles.begin(); it != m_spec.roles.end(); ++it)
            roles.insert(it.key(), QJsonArray::fromStringList(it->agents));
        p.insert("roles", roles);
        QJsonObject models;
        for (auto it = m_spec.agents.begin(); it != m_spec.agents.end(); ++it)
            models.insert(it.key(), it->model);
        p.insert("models", models);
        p.insert("sandbox", m_spec.sandboxEnabled() ? QStringLiteral("bwrap") : QStringLiteral("none"));
        event(QStringLiteral("goals.run_started"), p);
        say(QStringLiteral("Run %1 iniciado (%2 faixa(s)). Meta: %3").arg(m_state.runId).arg(m_spec.lanes)
                .arg(oneLine(m_spec.goalDescription, 160)));
    }
    persist();

    if (m_spec.monitorEveryMinutes > 0 && !m_spec.monitorRole.isEmpty())
        m_monitorTimer.start(m_spec.monitorEveryMinutes * 60 * 1000);
    if (m_spec.maxHours > 0)
        m_deadlineTimer.start(qint64(m_spec.maxHours * 3600.0 * 1000.0));

    QTimer::singleShot(0, this, &GoalEngine::prepare);
    return true;
}

void GoalEngine::onControlChanged()
{
    const QString path = m_runDir + QStringLiteral("/control/stop");
    if (!QFileInfo::exists(path) || m_stopRequested)
        return;
    QFile f(path);
    QString reason = QStringLiteral("pedido do responsável");
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        if (!o.value("reason").toString().isEmpty())
            reason = o.value("reason").toString();
    }
    requestStop(reason);
}

void GoalEngine::requestStop(const QString &reason, const QString &status)
{
    if (m_finished || m_stopRequested)
        return;
    m_stopRequested = true;
    m_stopReason = reason;
    m_stopStatus = status;
    QJsonObject p;
    p.insert("reason", reason);
    p.insert("status", status);
    event(QStringLiteral("goals.stop_requested"), p);
    say(QStringLiteral("Parada pedida: %1").arg(reason));

    if (!m_inIteration && !m_preparing) {
        finishRun(status, reason);
        return;
    }
    for (AgentSlot *s : std::as_const(m_slots))
        s->cancelTurn();
    for (ProcessTask *t : std::as_const(m_tasks))
        t->cancel();
    m_forceStopTimer.start(45000);
}

void GoalEngine::finishRun(const QString &status, const QString &reason)
{
    if (m_finished)
        return;
    m_finished = true;
    m_waitTimer.stop();
    m_monitorTimer.stop();
    m_deadlineTimer.stop();
    m_forceStopTimer.stop();
    for (AgentSlot *s : std::as_const(m_slots))
        s->shutdown();
    for (ProcessTask *t : std::as_const(m_tasks))
        t->cancel();
    m_state.status = status;
    m_state.stopReason = reason;
    persist();
    QJsonObject p;
    p.insert("status", status);
    p.insert("reason", reason);
    p.insert("iteration", m_state.iteration);
    p.insert("best_commit", m_state.bestCommit);
    if (m_state.bestMetric)
        p.insert("best_metric", *m_state.bestMetric);
    event(QStringLiteral("goals.run_finished"), p);
    say(QStringLiteral("Run encerrado: %1 — %2. Melhor: %3 em %4 (branch %5).")
            .arg(status, reason, fmtMetric(m_state.bestMetric), m_state.bestCommit.left(12),
                 QString(m_state.bestRef).remove(QStringLiteral("refs/heads/"))));
    if (m_lock)
        m_lock->unlock();
    int code = ExitStopped;
    if (status == QLatin1String("goal_met"))
        code = ExitGoalMet;
    else if (status == QLatin1String("limit_reached"))
        code = ExitLimit;
    else if (status == QLatin1String("setup_failed"))
        code = ExitSetupFailed;
    QTimer::singleShot(0, this, [this, code]() { emit finished(code); });
}

// ---------------------------------------------------------------------------------------------
// setup

void GoalEngine::prepare()
{
    m_preparing = true;
    auto fail = [this](const QString &why) {
        m_preparing = false;
        say(QStringLiteral("Falha na preparação: %1").arg(why));
        finishRun(QStringLiteral("setup_failed"), why);
    };
    git::run(this, m_spec.projectPath, { QStringLiteral("rev-parse"), QStringLiteral("--show-toplevel") },
             [this, fail](const ProcessResult &r) {
        if (m_stopRequested) {
            m_preparing = false;
            finishRun(m_stopStatus, m_stopReason);
            return;
        }
        if (!r.ok()) {
            fail(QStringLiteral("%1 não está dentro de um repositório git.").arg(m_spec.projectPath));
            return;
        }
        const QString top = QString::fromUtf8(r.output).trimmed();
        if (!m_state.repoRoot.isEmpty() && QDir::cleanPath(m_state.repoRoot) != QDir::cleanPath(top)) {
            fail(QStringLiteral("o repositório mudou de %1 para %2.").arg(m_state.repoRoot, top));
            return;
        }
        m_state.repoRoot = top;
        const QString rel = QDir(top).relativeFilePath(m_spec.projectPath);
        m_state.projectRel = rel == QLatin1String(".") ? QString() : rel;

        auto afterBest = [this, fail]() {
            ensureWorktrees(0, [this, fail](bool ok, const QString &err) {
                if (!ok) {
                    fail(err);
                    return;
                }
                m_preparing = false;
                if (m_stopRequested) {
                    finishRun(m_stopStatus, m_stopReason);
                    return;
                }
                persist();
                if (!m_state.baselineDone)
                    runBaseline();
                else
                    startIteration();
            });
        };

        if (m_opts.resume) {
            git::run(this, top, { QStringLiteral("rev-parse"), QStringLiteral("--verify"), m_state.bestRef },
                     [this, afterBest, fail](const ProcessResult &rr) {
                if (rr.ok())
                    m_state.bestCommit = QString::fromUtf8(rr.output).trimmed();
                if (m_state.bestCommit.isEmpty()) {
                    fail(QStringLiteral("branch %1 não encontrado.").arg(m_state.bestRef));
                    return;
                }
                afterBest();
            });
            return;
        }
        git::run(this, top, { QStringLiteral("rev-parse"), QStringLiteral("--verify"), m_spec.baseRef + QStringLiteral("^{commit}") },
                 [this, top, afterBest, fail](const ProcessResult &rb) {
            if (!rb.ok()) {
                fail(QStringLiteral("workspace.base \"%1\" não é um commit (o repositório tem commits?).").arg(m_spec.baseRef));
                return;
            }
            m_state.baseCommit = QString::fromUtf8(rb.output).trimmed();
            m_state.bestCommit = m_state.baseCommit;
            git::run(this, top, { QStringLiteral("update-ref"), m_state.bestRef, m_state.bestCommit },
                     [afterBest, fail](const ProcessResult &ru) {
                if (!ru.ok()) {
                    fail(QStringLiteral("não foi possível criar o branch do melhor resultado: %1")
                             .arg(QString::fromUtf8(ru.output).trimmed()));
                    return;
                }
                afterBest();
            });
        });
    });
}

void GoalEngine::ensureWorktrees(int lane, std::function<void(bool, QString)> done)
{
    if (lane >= m_spec.lanes) {
        done(true, QString());
        return;
    }
    const QString dir = m_runDir + QStringLiteral("/lanes/%1").arg(lane + 1);
    if (QFileInfo::exists(dir + QStringLiteral("/.git"))) {
        ensureWorktrees(lane + 1, std::move(done));
        return;
    }
    const QString branch = QStringLiteral("zabot/goal/%1/lane-%2").arg(m_state.runId).arg(lane + 1);
    QDir().mkpath(m_runDir + QStringLiteral("/lanes"));
    git::sequence(this, m_state.repoRoot,
                  { { QStringLiteral("worktree"), QStringLiteral("prune") },
                    { QStringLiteral("worktree"), QStringLiteral("add"), QStringLiteral("-q"), QStringLiteral("--force"),
                      QStringLiteral("-B"), branch, dir, m_state.bestCommit } },
                  [this, lane, done](bool ok, const QString &err) {
        if (!ok) {
            done(false, QStringLiteral("não foi possível criar o worktree da faixa %1: %2").arg(lane + 1).arg(err));
            return;
        }
        ensureWorktrees(lane + 1, done);
    });
}

void GoalEngine::resetLane(int lane, std::function<void(bool, QString)> done)
{
    checkLaneGitLink(lane);
    const QString dir = m_runDir + QStringLiteral("/lanes/%1").arg(lane + 1);
    QList<QStringList> steps{ { QStringLiteral("reset"), QStringLiteral("-q"), QStringLiteral("--hard"), m_state.bestCommit } };
    if (m_spec.cleanUntracked)
        steps.append({ QStringLiteral("clean"), QStringLiteral("-q"), QStringLiteral("-fd") });
    git::sequence(this, dir, steps, [this, lane, dir, done](bool ok, const QString &err) {
        if (ok) {
            done(true, QString());
            return;
        }
        // Corrupted worktree: recreate it from scratch.
        const QString branch = QStringLiteral("zabot/goal/%1/lane-%2").arg(m_state.runId).arg(lane + 1);
        say(QStringLiteral("Faixa %1: recriando o worktree (%2).").arg(lane + 1).arg(oneLine(err, 200)));
        QDir(dir).removeRecursively();
        git::sequence(this, m_state.repoRoot,
                      { { QStringLiteral("worktree"), QStringLiteral("prune") },
                        { QStringLiteral("worktree"), QStringLiteral("add"), QStringLiteral("-q"), QStringLiteral("--force"),
                          QStringLiteral("-B"), branch, dir, m_state.bestCommit } },
                      [done](bool ok2, const QString &err2) { done(ok2, err2); });
    });
}

void GoalEngine::runBaseline()
{
    m_inIteration = true;
    const quint64 gen = ++m_gen;
    say(QStringLiteral("Medindo a linha de base em %1…").arg(m_state.bestCommit.left(12)));
    resetLane(0, [this, gen](bool ok, const QString &err) {
        if (gen != m_gen || m_finished)
            return;
        if (!ok) {
            m_inIteration = false;
            finishRun(QStringLiteral("setup_failed"), err);
            return;
        }
        const QString dir = m_runDir + QStringLiteral("/lanes/1");
        const QString cwd = m_state.projectRel.isEmpty() ? dir : dir + QLatin1Char('/') + m_state.projectRel;
        measure(0, dir, cwd, m_state.bestCommit, [this, gen, dir, cwd](std::optional<double> metric, const QString &merr) {
            if (gen != m_gen || m_finished)
                return;
            auto conclude = [this, metric, merr](bool verified) {
                m_inIteration = false;
                if (m_stopRequested) {
                    finishRun(m_stopStatus, m_stopReason);
                    return;
                }
                if (!metric && m_spec.metric.baselineRequired) {
                    // Broken measurement (missing command, environment, sandbox): no experiment could be
                    // evaluated. Fail now instead of spending agent turns with no chance of success.
                    QJsonObject p;
                    p.insert("commit", m_state.bestCommit);
                    p.insert("error", merr);
                    p.insert("verified", false);
                    event(QStringLiteral("goals.baseline_measured"), p);
                    finishRun(QStringLiteral("setup_failed"),
                              QStringLiteral("a métrica não funciona na linha de base (%1). Confira o comando em "
                                             "logs/iter-0/lane-1-metric.log; se a linha de base não pode ser medida "
                                             "de propósito, use goal.metric.baseline = \"optional\".").arg(merr));
                    return;
                }
                m_state.baselineDone = true;
                m_state.bestMetric = metric;
                m_state.bestVerified = verified;
                HistoryEntry e;
                e.iteration = 0;
                e.commit = m_state.bestCommit;
                e.metric = metric;
                e.status = QStringLiteral("baseline");
                e.reason = merr;
                e.summary = QStringLiteral("linha de base");
                e.atMs = now();
                m_state.history.append(e);
                m_store->appendResult(e);
                QJsonObject p;
                p.insert("commit", m_state.bestCommit);
                if (metric)
                    p.insert("metric", *metric);
                if (!merr.isEmpty())
                    p.insert("error", merr);
                p.insert("verified", verified);
                event(QStringLiteral("goals.baseline_measured"), p);
                say(metric ? QStringLiteral("Linha de base: %1.").arg(fmtMetric(metric))
                           : QStringLiteral("Linha de base sem métrica (%1); a primeira medição válida vira o melhor.").arg(merr));
                persist();
                if (goalReached()) {
                    QJsonObject g;
                    g.insert("iteration", 0);
                    g.insert("commit", m_state.bestCommit);
                    g.insert("metric", *m_state.bestMetric);
                    event(QStringLiteral("goals.goal_met"), g);
                    if (m_spec.stopOnGoal) {
                        finishRun(QStringLiteral("goal_met"), QStringLiteral("a linha de base já atinge a meta"));
                        return;
                    }
                }
                startIteration();
            };
            const bool meetsTarget = metric && m_spec.metric.target
                    && (m_spec.metric.direction == Direction::Minimize ? *metric <= *m_spec.metric.target
                                                                       : *metric >= *m_spec.metric.target);
            if (m_spec.verify && meetsTarget) {
                track(shell(m_spec.verify->command, cwd, m_spec.verify->timeoutS * 1000, commandEnv(0),
                                         m_runDir + QStringLiteral("/logs/baseline-verify.log"),
                                         [conclude](const ProcessResult &r) { conclude(r.ok()); }));
            } else {
                conclude(false);
            }
        });
    });
}

// ---------------------------------------------------------------------------------------------
// iteration

QStringList GoalEngine::rolesInUse() const
{
    QStringList roles;
    for (const NodeSpec &n : m_spec.nodes) {
        if (n.type == NodeType::Agent && !roles.contains(n.role))
            roles << n.role;
    }
    if (!m_spec.metric.judgeRole.isEmpty() && !roles.contains(m_spec.metric.judgeRole))
        roles << m_spec.metric.judgeRole;
    return roles;
}

void GoalEngine::startIteration()
{
    if (m_finished)
        return;
    if (m_stopRequested) {
        finishRun(m_stopStatus, m_stopReason);
        return;
    }
    if (m_spec.maxIterations > 0 && m_state.iteration >= m_spec.maxIterations) {
        finishRun(QStringLiteral("limit_reached"), QStringLiteral("max_iterations (%1) atingido").arg(m_spec.maxIterations));
        return;
    }
    // Every role in use needs at least one agent that is not in cooldown.
    const qint64 wakeAt = earliestAvailability(rolesInUse());
    if (wakeAt > now()) {
        const int waitS = int((wakeAt - now() + 999) / 1000);
        QJsonObject p;
        p.insert("until_ms", double(wakeAt));
        event(QStringLiteral("goals.wait_scheduled"), p);
        scheduleNext(waitS, QStringLiteral("todos os agentes de algum papel estão esfriando"));
        return;
    }

    ++m_state.iteration;
    const quint64 gen = ++m_gen;
    m_inIteration = true;
    QJsonObject p;
    p.insert("iteration", m_state.iteration);
    event(QStringLiteral("goals.iteration_started"), p);
    persist();
    say(QStringLiteral("Iteração %1 — melhor atual %2.").arg(m_state.iteration).arg(fmtMetric(m_state.bestMetric)));

    m_lanes.clear();
    m_lanes.resize(m_spec.lanes);
    for (int k = 0; k < m_spec.lanes; ++k) {
        Lane &lane = m_lanes[k];
        lane.index = k;
        lane.dir = m_runDir + QStringLiteral("/lanes/%1").arg(k + 1);
        lane.cwd = m_state.projectRel.isEmpty() ? lane.dir : lane.dir + QLatin1Char('/') + m_state.projectRel;
        lane.nodes.resize(m_spec.nodes.size());
    }
    for (int k = 0; k < m_spec.lanes; ++k) {
        // resetLane recreates the worktree if it is missing or corrupted.
        resetLane(k, [this, gen, k](bool ok, const QString &err) {
            if (gen != m_gen || m_finished)
                return;
            if (!ok) {
                failLane(k, QStringLiteral("setup_failed"), err);
                return;
            }
            scheduleNodes(k);
        });
    }
}

void GoalEngine::scheduleNodes(int k)
{
    Lane &lane = m_lanes[k];
    if (lane.finished)
        return;
    if (lane.failed || m_stopRequested) {
        if (!lane.failed) {
            lane.failed = true;
            lane.failKind = QStringLiteral("stopped");
            lane.failReason = QStringLiteral("parada pedida");
        }
        if (lane.running == 0)
            laneDone(k);
        return;
    }
    bool allDone = true;
    for (int i : std::as_const(m_spec.topoOrder)) {
        NodeRun &nr = lane.nodes[i];
        if (nr.st != NodeRun::St::Done)
            allDone = false;
        if (nr.st != NodeRun::St::Pending)
            continue;
        bool ready = true;
        for (int p : m_spec.preds[i]) {
            if (lane.nodes[p].st != NodeRun::St::Done)
                ready = false;
        }
        if (!ready)
            continue;
        if (m_spec.nodes[i].type == NodeType::Agent)
            startAgentNode(k, i);
        else
            startCommandNode(k, i);
        if (lane.failed)
            break;
    }
    if (lane.failed) {
        if (lane.running == 0)
            laneDone(k);
        return;
    }
    if (allDone && lane.running == 0)
        finalizeLane(k);
}

void GoalEngine::startAgentNode(int k, int i)
{
    Lane &lane = m_lanes[k];
    NodeRun &nr = lane.nodes[i];
    const NodeSpec &node = m_spec.nodes[i];

    QString profile;
    QString slotKey;
    if (!node.continueFrom.isEmpty()) {
        const NodeRun &prev = lane.nodes[m_spec.nodeIndex(node.continueFrom)];
        if (!prev.profile.isEmpty() && !nr.tried.contains(prev.profile) && profileAvailable(prev.profile)) {
            profile = prev.profile;
            slotKey = prev.slotKey;
        }
    }
    if (profile.isEmpty()) {
        profile = pickProfile(node.role, k, nr.tried);
        slotKey = QStringLiteral("lane%1|%2|%3").arg(k + 1).arg(node.continueFrom.isEmpty() ? node.id : node.continueFrom, profile);
    }
    if (profile.isEmpty()) {
        if (salvageNode(k, i))
            return;
        nr.st = NodeRun::St::Failed;
        failLane(k, QStringLiteral("no_agent"), QStringLiteral("nenhum agente disponível para o papel \"%1\" na etapa \"%2\"").arg(node.role, node.id));
        return;
    }
    AgentSlot *slot = obtainSlot(slotKey, profile, lane.dir);
    nr.st = NodeRun::St::Running;
    nr.profile = profile;
    nr.slotKey = slotKey;
    nr.tried.insert(profile);
    ++lane.running;
    const QString prompt = agentPrompt(k, i, slot, slotKey);
    const int timeoutMs = (node.timeoutS > 0 ? node.timeoutS : m_spec.turnTimeoutS) * 1000;
    const quint64 gen = m_gen;
    say(QStringLiteral("  faixa %1 · %2 → %3").arg(k + 1).arg(node.id, profile));
    slot->runTurn(prompt, timeoutMs, [this, gen, k, i](const TurnResult &r) { onAgentTurn(gen, k, i, r); });
}

void GoalEngine::onAgentTurn(quint64 gen, int k, int i, const TurnResult &r)
{
    if (gen != m_gen || m_finished)
        return;
    Lane &lane = m_lanes[k];
    NodeRun &nr = lane.nodes[i];
    const NodeSpec &node = m_spec.nodes[i];
    --lane.running;
    QJsonObject where;
    where.insert("lane", k + 1);
    where.insert("node", node.id);
    recordTurn(nr.profile, r, QStringLiteral("faixa %1 · %2").arg(k + 1).arg(node.id), where);

    QJsonObject p = r.metrics();
    p.insert("iteration", m_state.iteration);
    p.insert("lane", k + 1);
    p.insert("node", node.id);
    p.insert("profile", nr.profile);
    p.insert("result", QLatin1String(TurnResult::kindName(r.kind)));
    event(QStringLiteral("goals.node_finished"), p);

    if (r.ok()) {
        nr.st = NodeRun::St::Done;
        nr.output = r.text;
        if (!lane.agentsUsed.contains(nr.profile))
            lane.agentsUsed << nr.profile;
        if (!r.text.isEmpty())
            lane.summary = summarize(r.text);
        scheduleNodes(k);
        return;
    }
    if (m_stopRequested || r.kind == TurnResult::Kind::Cancelled) {
        // A turn cancelled because the owner asked to stop is not a node failure.
        nr.st = NodeRun::St::Failed;
        failLane(k, QStringLiteral("stopped"), QStringLiteral("parada pedida"));
        return;
    }
    if (r.kind == TurnResult::Kind::Timeout && node.access == NodeAccess::Write && m_spec.salvageOnTimeout) {
        nr.timedOut = true;
        // Benchmarks (2026-12-18): retrying a timed-out research turn with another agent cost another full turn
        // and held the whole iteration. When the turn left changes, measure them now; retry only when it left
        // nothing.
        git::run(this, lane.dir, { QStringLiteral("status"), QStringLiteral("--porcelain"), QStringLiteral("--untracked-files=all") },
                 [this, gen, k, i, r](const ProcessResult &rs) {
            if (gen != m_gen || m_finished)
                return;
            if (m_stopRequested) {
                m_lanes[k].nodes[i].st = NodeRun::St::Failed;
                failLane(k, QStringLiteral("stopped"), QStringLiteral("parada pedida"));
                return;
            }
            if (rs.ok() && !rs.output.trimmed().isEmpty() && salvageNode(k, i))
                return;
            retryOrFailNode(k, i, r);
        });
        return;
    }
    retryOrFailNode(k, i, r);
}

void GoalEngine::retryOrFailNode(int k, int i, const TurnResult &r)
{
    NodeRun &nr = m_lanes[k].nodes[i];
    const NodeSpec &node = m_spec.nodes[i];
    if (nr.attempts < m_spec.nodeRetries) {
        ++nr.attempts;
        nr.st = NodeRun::St::Pending;
        say(QStringLiteral("  faixa %1 · %2: %3 (%4); nova tentativa com outro agente.")
                .arg(k + 1).arg(node.id, QLatin1String(TurnResult::kindName(r.kind)), oneLine(r.error, 160)));
        scheduleNodes(k);
        return;
    }
    if (salvageNode(k, i))
        return;
    nr.st = NodeRun::St::Failed;
    failLane(k, QStringLiteral("node_failed"), QStringLiteral("etapa \"%1\" falhou: %2 %3").arg(node.id, QLatin1String(TurnResult::kindName(r.kind)),
                                                               oneLine(r.error, 200)));
}

void GoalEngine::reportStall(int iter)
{
    // The loop never stops on its own, so a long run without progress must reach the owner. Benchmarks
    // (2026-12-18) showed agents explaining, iteration after iteration, that the goal's tests contradicted each
    // other. Report at 3, 6, 12, 24… iterations without improvement, with what the agents said.
    const int since = m_state.iterationsSinceImprovement;
    const int q = since / 3;
    if (since == 0 || since % 3 != 0 || (q & (q - 1)) != 0)
        return;
    QJsonArray summaries;
    for (const Lane &l : std::as_const(m_lanes)) {
        if (!l.summary.isEmpty())
            summaries.append(oneLine(l.summary, 300));
    }
    QJsonObject p;
    p.insert("iteration", iter);
    p.insert("iterations_since_improvement", since);
    if (m_state.bestMetric)
        p.insert("best_metric", *m_state.bestMetric);
    p.insert("summaries", summaries);
    event(QStringLiteral("goals.stalled"), p);
    say(QStringLiteral("Atenção: %1 iterações seguidas sem melhora. Última palavra dos agentes: %2")
            .arg(since)
            .arg(summaries.isEmpty() ? QStringLiteral("(nenhum resumo)") : summaries.first().toString()));
}

bool GoalEngine::salvageNode(int k, int i)
{
    // A writing turn that ran out of time usually leaves useful partial work in the worktree (benchmarks,
    // 2026-12-18: 600 s research turns were thrown away). When no other agent can retry the node, the lane goes
    // on to measurement instead of failing: the metric and goal.verify decide whether the partial work stays.
    Lane &lane = m_lanes[k];
    NodeRun &nr = lane.nodes[i];
    if (!nr.timedOut || !m_spec.salvageOnTimeout || m_stopRequested)
        return false;
    nr.st = NodeRun::St::Done;
    nr.output = QStringLiteral("(o turno terminou por tempo limite; as mudanças parciais seguem para a medição)");
    QJsonObject p;
    p.insert("iteration", m_state.iteration);
    p.insert("lane", k + 1);
    p.insert("node", m_spec.nodes[i].id);
    p.insert("profile", nr.profile);
    event(QStringLiteral("goals.node_salvaged"), p);
    say(QStringLiteral("  faixa %1 · %2: tempo esgotado; as mudanças parciais vão para a medição.")
            .arg(k + 1).arg(m_spec.nodes[i].id));
    scheduleNodes(k);
    return true;
}

void GoalEngine::startCommandNode(int k, int i)
{
    Lane &lane = m_lanes[k];
    NodeRun &nr = lane.nodes[i];
    const NodeSpec &node = m_spec.nodes[i];
    nr.st = NodeRun::St::Running;
    ++lane.running;
    const quint64 gen = m_gen;
    const int timeoutMs = (node.timeoutS > 0 ? node.timeoutS : 600) * 1000;
    const QString log = m_runDir + QStringLiteral("/logs/iter-%1/lane-%2-%3.log").arg(m_state.iteration).arg(k + 1).arg(node.id);
    say(QStringLiteral("  faixa %1 · %2 → comando").arg(k + 1).arg(node.id));
    track(shell(node.command, lane.cwd, timeoutMs, commandEnv(k), log,
                             [this, gen, k, i](const ProcessResult &r) {
        if (gen != m_gen || m_finished)
            return;
        Lane &l = m_lanes[k];
        NodeRun &n = l.nodes[i];
        const NodeSpec &ns = m_spec.nodes[i];
        --l.running;
        n.output = QStringLiteral("$ %1\n(%2)\n%3").arg(ns.command, r.describe(), tail(QString::fromUtf8(r.output), 6000));
        if (!r.ok() && (ns.onFail == OnFail::Discard || r.cancelled)) {
            n.st = NodeRun::St::Failed;
            failLane(k, QStringLiteral("command_failed"), QStringLiteral("comando \"%1\" falhou (%2)").arg(ns.id, r.describe()));
            return;
        }
        n.st = NodeRun::St::Done;
        scheduleNodes(k);
    }));
}

void GoalEngine::failLane(int k, const QString &kind, const QString &reason)
{
    Lane &lane = m_lanes[k];
    if (!lane.failed) {
        lane.failed = true;
        lane.failKind = kind;
        lane.failReason = reason;
    }
    if (lane.running == 0)
        laneDone(k);
}

void GoalEngine::finalizeLane(int k)
{
    if (m_stopRequested) {
        failLane(k, QStringLiteral("stopped"), QStringLiteral("parada pedida"));
        return;
    }
    commitLane(k, [this, k]() {
        measureLane(k, [this, k]() {
            verifyLane(k, [this, k]() { laneDone(k); });
        });
    });
}

void GoalEngine::checkLaneGitLink(int k)
{
    // The agent can write to the worktree, including the .git file that points to the metadata.
    // A swapped .git would make the engine's git (outside the sandbox) read the agent's config and
    // hooks, so the link is checked against the repository metadata (read-only in the sandbox).
    const QString link = m_runDir + QStringLiteral("/lanes/%1/.git").arg(k + 1);
    const QString admin = m_state.repoRoot + QStringLiteral("/.git/worktrees");
    if (!QFileInfo(admin).isDir())
        return;
    QByteArray expected;
    const QStringList names = QDir(admin).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &name : names) {
        QFile g(admin + QLatin1Char('/') + name + QStringLiteral("/gitdir"));
        if (g.open(QIODevice::ReadOnly)
            && QDir::cleanPath(QString::fromUtf8(g.readAll()).trimmed()) == QDir::cleanPath(link)) {
            expected = QStringLiteral("gitdir: %1/%2").arg(admin, name).toUtf8();
            break;
        }
    }
    if (expected.isEmpty())
        return;  // unknown worktree: resetLane recreates it
    const QFileInfo fi(link);
    QByteArray current;
    if (fi.isFile() && !fi.isSymLink()) {
        QFile f(link);
        if (f.open(QIODevice::ReadOnly))
            current = f.readAll().trimmed();
    }
    if (current == expected)
        return;
    if (fi.isDir() && !fi.isSymLink())
        QDir(link).removeRecursively();
    else
        QFile::remove(link);
    QSaveFile out(link);
    if (out.open(QIODevice::WriteOnly)) {
        out.write(expected + '\n');
        out.commit();
    }
    QJsonObject p;
    p.insert("iteration", m_state.iteration);
    p.insert("lane", k + 1);
    p.insert("paths", QJsonArray{ QStringLiteral(".git") });
    event(QStringLiteral("goals.protected_reverted"), p);
    say(QStringLiteral("  faixa %1: o arquivo .git do worktree foi alterado e restaurado.").arg(k + 1));
}

void GoalEngine::commitLane(int k, std::function<void()> next)
{
    checkLaneGitLink(k);
    const quint64 gen = m_gen;
    const QString dir = m_lanes[k].dir;
    const QString best = m_state.bestCommit;
    auto guard = [this, gen]() { return gen == m_gen && !m_finished; };

    auto doCommit = [this, k, dir, best, gen, guard, next]() {
        git::run(this, dir, { QStringLiteral("diff"), QStringLiteral("--cached"), QStringLiteral("--quiet"), best },
                 [this, k, dir, best, gen, guard, next](const ProcessResult &rd) {
            if (!guard())
                return;
            if (rd.started && rd.exitCode == 0) {
                failLane(k, QStringLiteral("no_changes"), QStringLiteral("sem mudanças"));
                return;
            }
            if (!rd.started || rd.exitCode != 1) {
                failLane(k, QStringLiteral("git_failed"), QStringLiteral("git diff falhou: %1").arg(rd.describe()));
                return;
            }
            auto commit = [this, k, dir, guard, next]() {
                const QString msg = QStringLiteral("goal(%1): iteração %2, faixa %3\n\n%4")
                        .arg(m_spec.name).arg(m_state.iteration).arg(k + 1).arg(m_lanes[k].summary);
                git::run(this, dir, git::commitArgs(msg), [this, k, dir, guard, next](const ProcessResult &rc) {
                    if (!guard())
                        return;
                    if (!rc.ok()) {
                        failLane(k, QStringLiteral("git_failed"), QStringLiteral("commit falhou: %1").arg(oneLine(QString::fromUtf8(rc.output), 200)));
                        return;
                    }
                    git::run(this, dir, { QStringLiteral("rev-parse"), QStringLiteral("HEAD") },
                             [this, k, guard, next](const ProcessResult &rh) {
                        if (!guard())
                            return;
                        m_lanes[k].commit = QString::fromUtf8(rh.output).trimmed();
                        m_lanes[k].changed = true;
                        next();
                    });
                });
            };
            if (!m_spec.rejectBinaryFiles) {
                commit();
                return;
            }
            // Benchmarks (2026-12-18): an agent compiled a C extension and committed the .so, which Python then
            // imported instead of the reviewed source. Binary files cannot be reviewed, so by default a candidate
            // that adds or changes one is rejected before measurement (workspace.binary_files).
            git::run(this, dir, { QStringLiteral("diff"), QStringLiteral("--cached"), QStringLiteral("--numstat"),
                                  QStringLiteral("-z"), QStringLiteral("--no-renames"), best },
                     [this, k, guard, commit](const ProcessResult &rn) {
                if (!guard())
                    return;
                if (!rn.ok()) {
                    failLane(k, QStringLiteral("git_failed"), QStringLiteral("git diff falhou: %1").arg(rn.describe()));
                    return;
                }
                QStringList binaries;
                for (const QString &entry : git::splitZ(rn.output)) {
                    // "<added>\t<deleted>\t<path>"; git prints "-\t-\t" for binary files.
                    if (entry.startsWith(QLatin1String("-\t-\t")))
                        binaries << entry.mid(4);
                }
                if (binaries.isEmpty()) {
                    commit();
                    return;
                }
                failLane(k, QStringLiteral("binary_rejected"),
                         QStringLiteral("arquivos binários não são aceitos (workspace.binary_files): %1")
                                 .arg(oneLine(binaries.join(QStringLiteral(", ")), 200)));
            });
        });
    };
    QStringList diffArgs{ QStringLiteral("diff"), QStringLiteral("--cached"), QStringLiteral("--name-only"),
                          QStringLiteral("-z"), best, QStringLiteral("--") };
    diffArgs += m_spec.protectedPaths;
    git::run(this, dir, { QStringLiteral("add"), QStringLiteral("-A") }, [=](const ProcessResult &ra) {
        if (!guard())
            return;
        if (!ra.ok()) {
            failLane(k, QStringLiteral("git_failed"), QStringLiteral("git add falhou: %1").arg(oneLine(QString::fromUtf8(ra.output), 200)));
            return;
        }
        git::run(this, dir, diffArgs, [=](const ProcessResult &rp) {
            if (!guard())
                return;
            const QStringList touched = git::splitZ(rp.output);
            if (touched.isEmpty()) {
                doCommit();
                return;
            }
            QStringList lsArgs{ QStringLiteral("ls-tree"), QStringLiteral("-r"), QStringLiteral("--name-only"),
                                QStringLiteral("-z"), best, QStringLiteral("--") };
            lsArgs += touched;
            git::run(this, dir, lsArgs, [=](const ProcessResult &rl) {
                if (!guard())
                    return;
                const QStringList existing = git::splitZ(rl.output);
                QStringList removed;
                for (const QString &t : touched) {
                    if (!existing.contains(t))
                        removed << t;
                }
                for (const QString &rm : std::as_const(removed))
                    QFile::remove(dir + QLatin1Char('/') + rm);
                QList<QStringList> steps;
                if (!existing.isEmpty())
                    steps.append(QStringList{ QStringLiteral("checkout"), best, QStringLiteral("--") } + existing);
                if (!removed.isEmpty())
                    steps.append(QStringList{ QStringLiteral("rm"), QStringLiteral("-q"), QStringLiteral("--cached"),
                                              QStringLiteral("--ignore-unmatch"), QStringLiteral("--") } + removed);
                git::sequence(this, dir, steps, [=](bool ok, const QString &err) {
                    if (!guard())
                        return;
                    if (!ok) {
                        failLane(k, QStringLiteral("protected_restore_failed"), QStringLiteral("não foi possível restaurar caminhos protegidos: %1").arg(err));
                        return;
                    }
                    QJsonObject p;
                    p.insert("iteration", m_state.iteration);
                    p.insert("lane", k + 1);
                    p.insert("paths", QJsonArray::fromStringList(touched));
                    event(QStringLiteral("goals.protected_reverted"), p);
                    say(QStringLiteral("  faixa %1: alterações em caminhos protegidos desfeitas (%2).")
                            .arg(k + 1).arg(oneLine(touched.join(QStringLiteral(", ")), 160)));
                    doCommit();
                });
            });
        });
    });
}

void GoalEngine::measureLane(int k, std::function<void()> next)
{
    if (m_stopRequested) {
        failLane(k, QStringLiteral("stopped"), QStringLiteral("parada pedida"));
        return;
    }
    const quint64 gen = m_gen;
    measure(k, m_lanes[k].dir, m_lanes[k].cwd, m_lanes[k].commit,
            [this, k, gen, next](std::optional<double> metric, const QString &err) {
        if (gen != m_gen || m_finished)
            return;
        if (!metric) {
            failLane(k, QStringLiteral("metric_failed"), QStringLiteral("métrica indisponível: %1").arg(err));
            return;
        }
        m_lanes[k].metric = metric;
        say(QStringLiteral("  faixa %1: métrica %2.").arg(k + 1).arg(fmtMetric(metric)));
        next();
    });
}

void GoalEngine::verifyLane(int k, std::function<void()> next)
{
    if (!m_spec.verify || !improves(*m_lanes[k].metric)) {
        next();
        return;
    }
    if (m_stopRequested) {
        failLane(k, QStringLiteral("stopped"), QStringLiteral("parada pedida"));
        return;
    }
    const quint64 gen = m_gen;
    const QString log = m_runDir + QStringLiteral("/logs/iter-%1/lane-%2-verify.log").arg(m_state.iteration).arg(k + 1);
    track(shell(m_spec.verify->command, m_lanes[k].cwd, m_spec.verify->timeoutS * 1000, commandEnv(k), log,
                             [this, k, gen, next](const ProcessResult &r) {
        if (gen != m_gen || m_finished)
            return;
        if (!r.ok()) {
            failLane(k, QStringLiteral("verify_failed"), QStringLiteral("verificação falhou (%1)").arg(r.describe()));
            return;
        }
        m_lanes[k].verified = true;
        next();
    }));
}

void GoalEngine::laneDone(int k)
{
    Lane &lane = m_lanes[k];
    if (lane.finished)
        return;
    lane.finished = true;
    for (const Lane &l : std::as_const(m_lanes)) {
        if (!l.finished)
            return;
    }
    concludeIteration();
}

void GoalEngine::concludeIteration()
{
    const int iter = m_state.iteration;
    // Pick the best lane that beats the current best.
    int winner = -1;
    for (const Lane &l : std::as_const(m_lanes)) {
        if (l.failed || !l.metric || !improves(*l.metric))
            continue;
        if (m_spec.verify && !l.verified)
            continue;
        if (winner < 0)
            winner = l.index;
        else {
            const double a = *l.metric, b = *m_lanes[winner].metric;
            if (m_spec.metric.direction == Direction::Minimize ? a < b : a > b)
                winner = l.index;
        }
    }

    auto record = [this, iter](const Lane &l, const QString &status, const QString &reason) {
        HistoryEntry e;
        e.iteration = iter;
        e.lane = l.index;
        e.agents = l.agentsUsed.join(QLatin1Char(','));
        e.commit = l.commit;
        e.metric = l.metric;
        e.status = status;
        e.reason = reason;
        e.summary = l.summary;
        e.atMs = now();
        m_state.history.append(e);
        while (m_state.history.size() > 200)
            m_state.history.removeFirst();
        m_store->appendResult(e);
    };

    auto afterSelection = [this, iter, winner, record](bool kept) {
        int ok = 0;
        for (const Lane &l : std::as_const(m_lanes)) {
            if (l.index == winner && kept)
                continue;
            QJsonObject p;
            p.insert("iteration", iter);
            p.insert("lane", l.index + 1);
            if (l.failed) {
                ++m_state.failedLanes;
                p.insert("reason", l.failReason);
                p.insert("kind", l.failKind);
                // Candidates that never reached measurement are discards, not lane failures.
                const bool noChanges = l.failKind == QLatin1String("no_changes")
                        || l.failKind == QLatin1String("binary_rejected");
                event(noChanges ? QStringLiteral("goals.candidate_discarded") : QStringLiteral("goals.lane_failed"), p);
                record(l, noChanges ? QStringLiteral("discarded") : QStringLiteral("failed"), l.failReason);
                say(QStringLiteral("  faixa %1: descartada — %2").arg(l.index + 1).arg(oneLine(l.failReason, 200)));
            } else {
                ++ok;
                ++m_state.discarded;
                const bool verifyFailed = m_spec.verify && l.metric && improves(*l.metric) && !l.verified;
                const QString why = verifyFailed ? QStringLiteral("verificação falhou") : QStringLiteral("não superou o melhor");
                p.insert("commit", l.commit);
                if (l.metric)
                    p.insert("metric", *l.metric);
                p.insert("reason", why);
                p.insert("kind", verifyFailed ? QStringLiteral("verify_failed") : QStringLiteral("not_better"));
                event(QStringLiteral("goals.candidate_discarded"), p);
                record(l, QStringLiteral("discarded"), why);
                say(QStringLiteral("  faixa %1: descartada — %2 (%3).").arg(l.index + 1).arg(why, fmtMetric(l.metric)));
            }
        }
        if (kept)
            ++ok;
        m_state.consecutiveFailedIterations = ok == 0 ? m_state.consecutiveFailedIterations + 1 : 0;
        m_state.iterationsSinceImprovement = kept ? 0 : m_state.iterationsSinceImprovement + 1;
        reportStall(iter);

        QJsonObject p;
        p.insert("iteration", iter);
        p.insert("kept", kept);
        if (m_state.bestMetric)
            p.insert("best_metric", *m_state.bestMetric);
        event(QStringLiteral("goals.iteration_finished"), p);
        m_inIteration = false;
        persist();

        if (m_stopRequested) {
            finishRun(m_stopStatus, m_stopReason);
            return;
        }
        if (kept && goalReached()) {
            QJsonObject g;
            g.insert("iteration", iter);
            g.insert("commit", m_state.bestCommit);
            g.insert("metric", *m_state.bestMetric);
            event(QStringLiteral("goals.goal_met"), g);
            say(QStringLiteral("Meta atingida na iteração %1: %2.").arg(iter).arg(fmtMetric(m_state.bestMetric)));
            if (m_spec.stopOnGoal) {
                finishRun(QStringLiteral("goal_met"), QStringLiteral("meta atingida"));
                return;
            }
        }
        if (m_spec.monitorEveryIterations > 0 && iter % m_spec.monitorEveryIterations == 0)
            triggerMonitor(QStringLiteral("iterações"));
        int delay = m_spec.pauseS;
        if (m_state.consecutiveFailedIterations > 0) {
            const int idx = qMin(m_state.consecutiveFailedIterations - 1, int(m_spec.backoffS.size()) - 1);
            delay = qMax(delay, m_spec.backoffS.value(idx));
        }
        scheduleNext(delay, m_state.consecutiveFailedIterations > 0
                                ? QStringLiteral("%1 iteração(ões) seguidas sem candidato válido").arg(m_state.consecutiveFailedIterations)
                                : QString());
    };

    if (winner < 0) {
        afterSelection(false);
        return;
    }
    const Lane &w = m_lanes[winner];
    const QString oldBest = m_state.bestCommit;
    const quint64 gen = m_gen;
    // Advance best by CAS: only if nobody has moved it since the iteration started.
    git::run(this, m_state.repoRoot, { QStringLiteral("update-ref"), m_state.bestRef, w.commit, oldBest },
             [this, gen, winner, oldBest, iter, record, afterSelection](const ProcessResult &r) {
        if (gen != m_gen || m_finished)
            return;
        const Lane &l = m_lanes[winner];
        if (!r.ok()) {
            say(QStringLiteral("  faixa %1: CAS do melhor falhou (%2); candidato descartado.")
                    .arg(winner + 1).arg(oneLine(QString::fromUtf8(r.output), 160)));
            m_lanes[winner].failed = true;
            m_lanes[winner].failKind = QStringLiteral("cas_conflict");
            m_lanes[winner].failReason = QStringLiteral("conflito ao avançar o melhor (CAS)");
            afterSelection(false);
            return;
        }
        const std::optional<double> previous = m_state.bestMetric;
        m_state.bestCommit = l.commit;
        m_state.bestMetric = l.metric;
        m_state.bestVerified = l.verified || !m_spec.verify;
        m_state.bestIteration = iter;
        m_state.bestLane = winner;
        m_state.bestSummary = l.summary;
        ++m_state.kept;
        record(l, QStringLiteral("kept"), QString());
        QJsonObject p;
        p.insert("iteration", iter);
        p.insert("lane", winner + 1);
        p.insert("commit", l.commit);
        p.insert("previous_commit", oldBest);
        p.insert("metric", *l.metric);
        if (previous)
            p.insert("previous_metric", *previous);
        p.insert("agents", QJsonArray::fromStringList(l.agentsUsed));
        event(QStringLiteral("goals.candidate_kept"), p);
        say(QStringLiteral("  faixa %1: MANTIDA — %2 → %3 (%4).")
                .arg(winner + 1).arg(fmtMetric(previous), fmtMetric(l.metric), l.agentsUsed.join(QStringLiteral(", "))));
        afterSelection(true);
    });
}

void GoalEngine::scheduleNext(int delayS, const QString &why)
{
    if (m_finished)
        return;
    if (m_stopRequested) {
        finishRun(m_stopStatus, m_stopReason);
        return;
    }
    if (delayS <= 0) {
        QTimer::singleShot(0, this, &GoalEngine::startIteration);
        return;
    }
    say(QStringLiteral("Aguardando %1 s%2.").arg(delayS).arg(why.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(why)));
    m_waitAction = [this]() { startIteration(); };
    m_waitTimer.start(delayS * 1000);
}

// ---------------------------------------------------------------------------------------------
// measurement

void GoalEngine::measure(int k, const QString &laneDir, const QString &cwd, const QString &candidateCommit,
                         std::function<void(std::optional<double>, QString)> done)
{
    if (m_spec.metric.samples <= 1 || !m_spec.metric.judgeRole.isEmpty()) {
        measureOnce(k, laneDir, cwd, candidateCommit, 0, done);
        return;
    }
    // Noisy metrics (timings on a shared host) kept lucky single samples in the benchmarks (2026-12-18);
    // goal.metric.samples runs the command several times and aggregates (median by default).
    auto values = std::make_shared<QVector<double>>();
    auto step = std::make_shared<std::function<void()>>();
    const quint64 gen = m_gen;
    *step = [this, k, laneDir, cwd, candidateCommit, values, step, done, gen]() {
        measureOnce(k, laneDir, cwd, candidateCommit, values->size(),
                    [this, values, step, done, gen](std::optional<double> v, const QString &err) {
            if (gen != m_gen || m_finished) {
                *step = nullptr;  // break the self-reference
                return;
            }
            if (!v) {
                *step = nullptr;
                done(std::nullopt, err);
                return;
            }
            values->append(*v);
            if (values->size() < m_spec.metric.samples) {
                (*step)();
                return;
            }
            QVector<double> xs = *values;
            std::sort(xs.begin(), xs.end());
            double r = 0;
            switch (m_spec.metric.aggregate) {
            case MetricSpec::Aggregate::Min: r = xs.first(); break;
            case MetricSpec::Aggregate::Max: r = xs.last(); break;
            case MetricSpec::Aggregate::Mean: r = std::accumulate(xs.begin(), xs.end(), 0.0) / xs.size(); break;
            case MetricSpec::Aggregate::Median:
                r = xs.size() % 2 ? xs[xs.size() / 2] : (xs[xs.size() / 2 - 1] + xs[xs.size() / 2]) / 2;
                break;
            }
            QStringList shown;
            for (double x : std::as_const(*values))
                shown << fmtMetric(x);
            say(QStringLiteral("    amostras da métrica: %1").arg(shown.join(QStringLiteral(", "))));
            *step = nullptr;
            done(r, QString());
        });
    };
    (*step)();
}

void GoalEngine::measureOnce(int k, const QString &laneDir, const QString &cwd, const QString &candidateCommit,
                             int sample, std::function<void(std::optional<double>, QString)> done)
{
    if (!m_spec.metric.judgeRole.isEmpty()) {
        const QString base = m_state.bestCommit;
        git::run(this, laneDir, { QStringLiteral("diff"), QStringLiteral("--stat"), QStringLiteral("-p"), base, candidateCommit },
                 [this, k, laneDir, done](const ProcessResult &r) {
            const QString diff = QString::fromUtf8(r.output);
            judge(k, laneDir, diff, 0, {}, done);
        });
        return;
    }
    const QString log = m_runDir + (sample > 0
            ? QStringLiteral("/logs/iter-%1/lane-%2-metric-%3.log").arg(m_state.iteration).arg(k + 1).arg(sample + 1)
            : QStringLiteral("/logs/iter-%1/lane-%2-metric.log").arg(m_state.iteration).arg(k + 1));
    track(shell(m_spec.metric.command, cwd, m_spec.metric.timeoutS * 1000, commandEnv(k), log,
                             [this, done](const ProcessResult &r) {
        if (!r.ok()) {
            QString lastLine;
            const QStringList lines = QString::fromUtf8(r.output).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            if (!lines.isEmpty())
                lastLine = QStringLiteral(" — ") + oneLine(lines.last(), 200);
            done(std::nullopt, QStringLiteral("comando da métrica: %1%2").arg(r.describe(), lastLine));
            return;
        }
        const QRegularExpression re(m_spec.metric.pattern, QRegularExpression::MultilineOption);
        QRegularExpressionMatchIterator it = re.globalMatch(QString::fromUtf8(r.output));
        QString last;
        while (it.hasNext())
            last = it.next().captured(1);
        bool ok = false;
        const double v = last.trimmed().replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
        if (!ok || !std::isfinite(v)) {
            done(std::nullopt, QStringLiteral("o padrão da métrica não encontrou um número na saída"));
            return;
        }
        done(v, QString());
    }));
}

void GoalEngine::judge(int k, const QString &laneDir, const QString &diff, int attempt, QSet<QString> tried,
                       std::function<void(std::optional<double>, QString)> done)
{
    const QString profile = pickProfile(m_spec.metric.judgeRole, k, tried);
    if (profile.isEmpty()) {
        done(std::nullopt, QStringLiteral("nenhum agente juiz disponível"));
        return;
    }
    tried.insert(profile);
    const QString key = QStringLiteral("lane%1|__judge|%2").arg(k + 1).arg(profile);
    AgentSlot *slot = obtainSlot(key, profile, laneDir);
    QString prompt = QStringLiteral(
            "Você é o JUIZ de um loop autônomo do Zabot. Avalie o estado do projeto no diretório atual em relação à meta.\n\n%1\n")
            .arg(goalBlock());
    if (!m_spec.metric.rubric.isEmpty())
        prompt += QStringLiteral("\n## Rubrica\n%1\n").arg(m_spec.metric.rubric);
    prompt += diff.trimmed().isEmpty()
            ? QStringLiteral("\n## Mudanças do candidato\n(sem mudanças: avalie o estado atual)\n")
            : QStringLiteral("\n## Mudanças do candidato (diff contra o melhor atual)\n```diff\n%1\n```\n").arg(tail(diff, 30000));
    prompt += QStringLiteral(
            "\n## Regras\n- Não altere arquivos.\n- Responda SOMENTE com um bloco JSON: "
            "{\"score\": <número; quanto %1, melhor>, \"reason\": \"<uma frase>\"}\n")
            .arg(m_spec.metric.direction == Direction::Minimize ? QStringLiteral("menor") : QStringLiteral("maior"));
    if (slot->turnsInSession() >= m_spec.sessionMaxTurns)
        slot->renewSession();
    const quint64 gen = m_gen;
    slot->runTurn(prompt, m_spec.metric.timeoutS * 1000,
                  [this, gen, k, laneDir, diff, attempt, tried, profile, done](const TurnResult &r) {
        if (m_finished || (gen != m_gen))
            return;
        QJsonObject where;
        where.insert("lane", k + 1);
        where.insert("node", QStringLiteral("__judge"));
        recordTurn(profile, r, QStringLiteral("juiz faixa %1").arg(k + 1), where);
        if (r.ok()) {
            const auto obj = extractJsonObject(r.text);
            if (obj && obj->value("score").isDouble()) {
                done(obj->value("score").toDouble(), QString());
                return;
            }
        }
        if (!m_stopRequested && attempt < m_spec.nodeRetries) {
            judge(k, laneDir, diff, attempt + 1, tried, done);
            return;
        }
        done(std::nullopt, r.ok() ? QStringLiteral("o juiz não devolveu {\"score\": n}") : r.error);
    });
}

// ---------------------------------------------------------------------------------------------
// agents

bool GoalEngine::profileAvailable(const QString &profile) const
{
    return m_state.health.value(profile).cooldownUntilMs <= now();
}

QString GoalEngine::pickProfile(const QString &roleId, int lane, const QSet<QString> &exclude) const
{
    const RoleSpec role = m_spec.roles.value(roleId);
    const int n = int(role.agents.size());
    if (n == 0)
        return QString();
    int start = 0;
    if (role.assign == AssignStrategy::Rotate)
        start = (qMax(lane, 0) + m_state.iteration) % n;
    else if (role.assign == AssignStrategy::Spread)
        start = qMax(lane, 0) % n;
    for (int i = 0; i < n; ++i) {
        const QString p = role.agents.at((start + i) % n);
        if (!exclude.contains(p) && profileAvailable(p))
            return p;
    }
    return QString();
}

qint64 GoalEngine::earliestAvailability(const QStringList &roles) const
{
    qint64 wake = 0;
    for (const QString &roleId : roles) {
        qint64 best = std::numeric_limits<qint64>::max();
        for (const QString &p : m_spec.roles.value(roleId).agents)
            best = qMin(best, m_state.health.value(p).cooldownUntilMs);
        if (best != std::numeric_limits<qint64>::max())
            wake = qMax(wake, best);
    }
    return wake;
}

AgentSlot *GoalEngine::obtainSlot(const QString &key, const QString &profile, const QString &cwd)
{
    AgentSlot *slot = m_slots.value(key);
    if (!slot) {
        // Warm-session limit: evict the least recently used idle session.
        while (m_slots.size() >= m_spec.maxWarmSessions) {
            QString victim;
            qint64 oldest = std::numeric_limits<qint64>::max();
            for (auto it = m_slots.begin(); it != m_slots.end(); ++it) {
                if (!it.value()->busy() && it.value()->lastUsedMs() < oldest) {
                    oldest = it.value()->lastUsedMs();
                    victim = it.key();
                }
            }
            if (victim.isEmpty())
                break;
            AgentSlot *v = m_slots.take(victim);
            if (v == m_monitorSlot)
                m_monitorSlot = nullptr;
            v->shutdown();
            v->deleteLater();
        }
        QString logName = key;
        logName.replace(QLatin1Char('|'), QLatin1Char('-'));
        const AgentProfile prof = m_spec.agents.value(profile);
        slot = new AgentSlot(prof, cwd, m_runDir + QStringLiteral("/logs/agents/%1.log").arg(logName),
                             m_spec.allowPermissions, agentSandbox(prof, cwd), this);
        m_slots.insert(key, slot);
        m_slotEpoch.insert(key, m_sessionEpoch);
    }
    if (m_slotEpoch.value(key) < m_sessionEpoch || slot->turnsInSession() >= m_spec.sessionMaxTurns) {
        slot->renewSession();
        m_slotEpoch.insert(key, m_sessionEpoch);
    }
    return slot;
}

void GoalEngine::recordTurn(const QString &profile, const TurnResult &r, const QString &context,
                            const QJsonObject &where)
{
    AgentHealth &h = m_state.health[profile];
    h.busyMs += r.durationMs;
    h.toolCalls += r.toolCalls;
    h.inputTokens += qint64(r.usage.value("inputTokens").toDouble());
    h.outputTokens += qint64(r.usage.value("outputTokens").toDouble());
    h.thoughtTokens += qint64(r.usage.value("thoughtTokens").toDouble());
    h.cachedReadTokens += qint64(r.usage.value("cachedReadTokens").toDouble());
    {
        QJsonObject p = r.metrics();
        for (auto it = where.begin(); it != where.end(); ++it)
            p.insert(it.key(), it.value());
        p.insert("iteration", m_state.iteration);
        p.insert("profile", profile);
        p.insert("context", context);
        p.insert("result", QLatin1String(TurnResult::kindName(r.kind)));
        if (!r.ok())
            p.insert("error", oneLine(r.error, 300));
        event(QStringLiteral("goals.turn_finished"), p);
    }
    if (r.ok()) {
        ++h.turns;
        h.consecutiveFailures = 0;
        return;
    }
    if (r.kind == TurnResult::Kind::Cancelled)
        return;
    ++h.failures;
    ++h.consecutiveFailures;
    h.lastError = oneLine(r.error, 300);
    qint64 coolS = 0;
    if (r.kind == TurnResult::Kind::Quota) {
        coolS = m_spec.quotaCooldownS;
    } else {
        coolS = qint64(m_spec.failureCooldownS) * (qint64(1) << qMin(h.consecutiveFailures - 1, 5));
        coolS = qMin<qint64>(coolS, 3600);
    }
    h.cooldownUntilMs = now() + coolS * 1000;
    QJsonObject p;
    p.insert("iteration", m_state.iteration);
    p.insert("context", context);
    p.insert("profile", profile);
    p.insert("kind", QLatin1String(TurnResult::kindName(r.kind)));
    p.insert("error", h.lastError);
    p.insert("cooldown_until_ms", double(h.cooldownUntilMs));
    event(QStringLiteral("goals.agent_failed"), p);
    say(QStringLiteral("  agente %1 (%2): %3 — esfriando %4 s.")
            .arg(profile, context, QLatin1String(TurnResult::kindName(r.kind))).arg(coolS));
}

// ---------------------------------------------------------------------------------------------
// monitor

void GoalEngine::triggerMonitor(const QString &why)
{
    if (m_monitorBusy || m_spec.monitorRole.isEmpty() || m_finished || m_stopRequested || m_state.iteration == 0)
        return;
    const QString profile = pickProfile(m_spec.monitorRole, -1, {});
    if (profile.isEmpty()) {
        say(QStringLiteral("Monitor sem agente disponível agora (%1).").arg(why));
        return;
    }
    const QString key = QStringLiteral("monitor|%1").arg(profile);
    const QString monitorDir = m_runDir + QStringLiteral("/monitor");
    QDir().mkpath(monitorDir);
    AgentSlot *slot = obtainSlot(key, profile, monitorDir);
    m_monitorSlot = slot;
    m_monitorBusy = true;
    say(QStringLiteral("Monitor (%1) revisando o run (%2).").arg(profile, why));
    slot->runTurn(monitorPrompt(), m_spec.turnTimeoutS * 1000,
                  [this, profile](const TurnResult &r) { onMonitorTurn(profile, r); });
}

void GoalEngine::onMonitorTurn(const QString &profile, const TurnResult &r)
{
    m_monitorBusy = false;
    if (m_finished)
        return;
    QJsonObject where;
    where.insert("node", QStringLiteral("__monitor"));
    recordTurn(profile, r, QStringLiteral("monitor"), where);
    if (!r.ok())
        return;
    const auto obj = extractJsonObject(r.text);
    if (!obj) {
        say(QStringLiteral("Monitor respondeu sem o bloco JSON esperado; orientação ignorada."));
        return;
    }
    const QString notes = obj->value("notes").toString().trimmed().left(2000);
    QStringList hints;
    for (const QJsonValue &v : obj->value("lane_hints").toArray()) {
        if (v.isString())
            hints << v.toString().trimmed().left(600);
    }
    const bool restart = obj->value("restart_sessions").toBool(false);
    if (!notes.isEmpty())
        m_state.monitorNotes = notes;
    m_state.laneHints = hints;
    ++m_state.monitorReviews;
    if (restart)
        ++m_sessionEpoch;
    QJsonObject p;
    p.insert("profile", profile);
    p.insert("iteration", m_state.iteration);
    p.insert("notes", notes);
    p.insert("lane_hints", QJsonArray::fromStringList(hints));
    p.insert("restart_sessions", restart);
    event(QStringLiteral("goals.monitor_reviewed"), p);
    say(QStringLiteral("Monitor: %1%2").arg(oneLine(notes, 200), restart ? QStringLiteral(" [sessões renovadas]") : QString()));
    persist();
}

// ---------------------------------------------------------------------------------------------
// prompts

QString GoalEngine::readInstructions(QByteArray *hash) const
{
    QFile f(m_spec.instructionsPath);
    QByteArray bytes;
    if (f.open(QIODevice::ReadOnly))
        bytes = f.readAll();
    if (hash)
        *hash = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
    return QString::fromUtf8(bytes);
}

QString GoalEngine::goalBlock() const
{
    QString s = QStringLiteral("## Meta\n%1\n\nMétrica: %2.\n").arg(m_spec.goalDescription, m_spec.metricLabel());
    if (m_spec.verify)
        s += QStringLiteral("Toda melhoria só é aceita se `%1` passar.\n").arg(m_spec.verify->command);
    s += QStringLiteral("Melhor resultado até agora: %1 (iteração %2).\n")
            .arg(fmtMetric(m_state.bestMetric)).arg(m_state.bestIteration);
    return s;
}

QString GoalEngine::historyBlock(int maxRows) const
{
    if (maxRows <= 0 || m_state.history.isEmpty())
        return QString();
    QString s = QStringLiteral("## Histórico recente (mais novo por último)\n| iter | faixa | agentes | métrica | resultado | resumo |\n|---|---|---|---|---|---|\n");
    const int from = qMax(0, int(m_state.history.size()) - maxRows);
    for (int i = from; i < m_state.history.size(); ++i) {
        const HistoryEntry &e = m_state.history.at(i);
        QString res = e.status;
        if (!e.reason.isEmpty())
            res += QStringLiteral(": ") + oneLine(e.reason, 60);
        s += QStringLiteral("| %1 | %2 | %3 | %4 | %5 | %6 |\n")
                .arg(e.iteration)
                .arg(e.lane < 0 ? QStringLiteral("-") : QString::number(e.lane + 1))
                .arg(e.agents.isEmpty() ? QStringLiteral("-") : e.agents, fmtMetric(e.metric), res,
                     oneLine(e.summary, 140).replace(QLatin1Char('|'), QLatin1Char('/')));
    }
    return s;
}

QString GoalEngine::monitorBlock(int lane) const
{
    QString s;
    if (!m_state.monitorNotes.isEmpty())
        s += QStringLiteral("## Orientação do monitor\n%1\n").arg(m_state.monitorNotes);
    if (lane >= 0 && lane < m_state.laneHints.size() && !m_state.laneHints.at(lane).isEmpty())
        s += QStringLiteral("\nDireção sugerida para a sua faixa: %1\n").arg(m_state.laneHints.at(lane));
    return s;
}

QString GoalEngine::agentPrompt(int k, int i, AgentSlot *slot, const QString &slotKey)
{
    const NodeSpec &node = m_spec.nodes[i];
    const Lane &lane = m_lanes[k];
    QByteArray hash;
    const QString instructions = readInstructions(&hash);
    const bool includeInstructions = slot->sessionFresh() || m_slotInstrHash.value(slotKey) != hash;
    m_slotInstrHash.insert(slotKey, hash);

    QString s = QStringLiteral("Você é um agente nativo trabalhando num loop autônomo do Zabot (meta contínua). "
                               "Iteração %1, faixa %2 de %3, etapa \"%4\" (papel \"%5\").\n\n")
            .arg(m_state.iteration).arg(k + 1).arg(m_spec.lanes).arg(node.id, node.role);
    s += goalBlock() + QLatin1Char('\n');
    if (includeInstructions)
        s += QStringLiteral("## Instruções do programa\n%1\n\n").arg(instructions.trimmed());
    else
        s += QStringLiteral("## Instruções do programa\n(inalteradas; valem as enviadas no início desta conversa)\n\n");
    const QString hist = historyBlock(m_spec.historyWindow);
    if (!hist.isEmpty())
        s += hist + QLatin1Char('\n');
    const QString mon = monitorBlock(k);
    if (!mon.isEmpty())
        s += mon + QLatin1Char('\n');
    if (m_spec.lanes > 1)
        s += QStringLiteral("Outras %1 faixas trabalham em paralelo a partir do mesmo ponto; prefira uma direção diferente das "
                            "tentativas recentes.\n\n").arg(m_spec.lanes - 1);
    QString prev;
    for (int p : m_spec.preds[i]) {
        const NodeRun &nr = lane.nodes[p];
        if (!nr.output.isEmpty())
            prev += QStringLiteral("### %1\n%2\n\n").arg(m_spec.nodes[p].id, tail(nr.output, 6000));
    }
    if (!prev.isEmpty())
        s += QStringLiteral("## Saídas das etapas anteriores desta faixa\n%1").arg(prev);
    s += QStringLiteral("## Sua tarefa nesta etapa\n%1\n\n").arg(node.task);
    s += QStringLiteral("## Regras\n- Trabalhe só no diretório atual: %1\n").arg(lane.cwd);
    if (node.access == NodeAccess::Read)
        s += QStringLiteral("- Esta etapa é de LEITURA: não altere arquivos.\n");
    else
        s += QStringLiteral("- Altere os arquivos necessários neste diretório.\n");
    s += QStringLiteral("- Não faça commit, não troque de branch e não altere %1. O Zabot mede o resultado e decide o que fica.\n")
            .arg(m_spec.protectedPaths.join(QStringLiteral(", ")));
    if (node.access != NodeAccess::Read) {
        // Benchmarks with real agents (2026-12-18) showed agents tuning the measurement instead of the task
        // (import-time precomputation, shrinking the file to speed up module reloads). State the rule up front.
        s += QStringLiteral("- Melhore o código da tarefa, não a medição: não explore o comando da métrica, caches entre "
                            "execuções, respostas pré-calculadas nem detalhes da máquina.\n");
    }
    // The same benchmarks showed single turns of 4–5 minutes with 50+ tool calls; give the budget explicitly.
    const int timeoutS = node.timeoutS > 0 ? node.timeoutS : m_spec.turnTimeoutS;
    const int budgetMin = std::max(1, timeoutS / 60);
    s += QStringLiteral("- Tempo: o turno é cancelado após %1 min. Planeje terminar bem antes; rode a métrica e a "
                        "verificação no máximo poucas vezes.\n").arg(budgetMin);
    s += QStringLiteral("- Faça só esta etapa e termine; o loop é do Zabot.\n"
                        "- Termine com um resumo curto (até 5 linhas): o que fez e por quê.\n");
    return s;
}

QString GoalEngine::monitorPrompt() const
{
    const double hours = double(now() - m_startedMs) / 3600000.0;
    QString s = QStringLiteral(
            "Você é o MONITOR de um loop autônomo do Zabot. Revise o andamento e oriente os próximos experimentos. "
            "Você não pode parar o loop nem mudar a meta; só orientar.\n\n");
    s += goalBlock() + QLatin1Char('\n');
    s += QStringLiteral("## Estado\n- Iteração: %1 (nesta execução há %2 h)\n- Mantidos: %3 · descartados: %4 · faixas com falha: %5\n"
                        "- Iterações sem melhora: %6\n- Faixas por iteração: %7\n\n")
            .arg(m_state.iteration).arg(hours, 0, 'f', 2).arg(m_state.kept).arg(m_state.discarded)
            .arg(m_state.failedLanes).arg(m_state.iterationsSinceImprovement).arg(m_spec.lanes);
    s += QStringLiteral("## Saúde dos agentes\n");
    for (auto it = m_spec.agents.begin(); it != m_spec.agents.end(); ++it) {
        const AgentHealth h = m_state.health.value(it.key());
        s += QStringLiteral("- %1 (%2 %3): %4 turnos, %5 falhas%6\n")
                .arg(it.key(), it->agent, it->model).arg(h.turns).arg(h.failures)
                .arg(h.cooldownUntilMs > now() ? QStringLiteral(", esfriando") : QString());
    }
    s += QLatin1Char('\n') + historyBlock(30) + QLatin1Char('\n');
    if (!m_state.monitorNotes.isEmpty())
        s += QStringLiteral("## Sua orientação anterior\n%1\n\n").arg(m_state.monitorNotes);
    s += QStringLiteral(
            "## Responda SOMENTE com um bloco JSON\n"
            "```json\n{\"notes\": \"orientação para os próximos experimentos (até 1500 caracteres)\", "
            "\"lane_hints\": [\"direção para a faixa 1\", \"…\"], \"restart_sessions\": false}\n```\n"
            "Use restart_sessions=true só se os agentes parecem presos num caminho (contexto viciado).\n");
    return s;
}

// ---------------------------------------------------------------------------------------------
// utilities

bool GoalEngine::improves(double candidate) const
{
    if (!m_state.bestMetric)
        return true;
    const double best = *m_state.bestMetric;
    if (m_spec.metric.direction == Direction::Minimize)
        return candidate < best - m_spec.metric.minDelta;
    return candidate > best + m_spec.metric.minDelta;
}

bool GoalEngine::goalReached() const
{
    if (!m_spec.metric.target || !m_state.bestMetric)
        return false;
    const bool hit = m_spec.metric.direction == Direction::Minimize ? *m_state.bestMetric <= *m_spec.metric.target
                                                                    : *m_state.bestMetric >= *m_spec.metric.target;
    return hit && (!m_spec.verify || m_state.bestVerified);
}

QString GoalEngine::fmtMetric(const std::optional<double> &m) const
{
    return m ? QString::number(*m, 'g', 10) : QStringLiteral("—");
}

SandboxPolicy GoalEngine::agentSandbox(const AgentProfile &profile, const QString &cwd) const
{
    SandboxPolicy p;
    p.enabled = m_spec.sandboxEnabled();
    if (!p.enabled)
        return p;
    p.hideHome = m_spec.sandbox.hideHome;
    p.network = m_spec.sandbox.agentNetwork;
    p.toolchains = m_spec.sandbox.toolchains;
    p.writable << cwd;
    p.writable += sandbox::agentWritable(profile.agent);
    p.writable += profile.sandboxWritable;
    p.writable += m_spec.sandbox.writable;
    // The agent reads the git history (read-only): it cannot rewrite config or hooks.
    p.readable << m_state.repoRoot + QStringLiteral("/.git");
    p.readable += sandbox::agentReadable(profile.agent);
    p.readable += profile.sandboxReadable;
    p.readable += m_spec.sandbox.readable;
    p.masked = sandbox::agentMasked(profile.agent);
    return p;
}

ProcessTask *GoalEngine::shell(const QString &command, const QString &cwd, int timeoutMs, const QProcessEnvironment &env,
                               const QString &logPath, std::function<void(const ProcessResult &)> done)
{
    ProcessTask::Options o;
    o.program = QStringLiteral("/bin/sh");
    o.args = QStringList{ QStringLiteral("-c"), command };
    o.cwd = cwd;
    o.timeoutMs = timeoutMs;
    o.env = env;
    o.logPath = logPath;
    if (m_spec.sandboxEnabled()) {
        SandboxPolicy p;
        p.enabled = true;
        p.hideHome = m_spec.sandbox.hideHome;
        p.network = m_spec.sandbox.commandNetwork;
        p.toolchains = m_spec.sandbox.toolchains;
        p.cwd = cwd;
        // Metric, verify and command nodes: they write only to the lane's worktree.
        QString laneRoot = cwd;
        const QString lanesPrefix = m_runDir + QStringLiteral("/lanes/");
        if (cwd.startsWith(lanesPrefix))
            laneRoot = lanesPrefix + cwd.mid(lanesPrefix.size()).section(QLatin1Char('/'), 0, 0);
        p.writable << laneRoot;
        p.writable += m_spec.sandbox.writable;
        p.readable << m_state.repoRoot + QStringLiteral("/.git") << QStringLiteral("~/.gitconfig");
        p.readable += m_spec.sandbox.readable;
        sandbox::wrap(p, env, &o.program, &o.args);
    }
    return ProcessTask::start(this, o, std::move(done));
}

QProcessEnvironment GoalEngine::commandEnv(int lane) const
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("ZABOT_GOAL_RUN_ID"), m_state.runId);
    env.insert(QStringLiteral("ZABOT_GOAL_LANE"), QString::number(lane + 1));
    env.insert(QStringLiteral("ZABOT_GOAL_ITERATION"), QString::number(m_state.iteration));
    return env;
}

ProcessTask *GoalEngine::track(ProcessTask *t)
{
    m_tasks.insert(t);
    connect(t, &QObject::destroyed, this, [this, t]() { m_tasks.remove(t); });
    return t;
}

void GoalEngine::persist()
{
    m_state.updatedAtMs = now();
    if (m_store)
        m_store->saveState(m_state);
}

void GoalEngine::event(const QString &type, const QJsonObject &payload)
{
    if (m_store)
        m_store->appendEvent(type, QStringLiteral("run:%1").arg(m_state.runId), payload);
}

void GoalEngine::say(const QString &line)
{
    const QString stamped = QStringLiteral("[%1] %2").arg(isoNow(), line);
    if (!m_runDir.isEmpty()) {
        QFile f(m_runDir + QStringLiteral("/logs/engine.log"));
        if (f.open(QIODevice::Append))
            f.write((stamped + QLatin1Char('\n')).toUtf8());
    }
    emit log(stamped);
}

} // namespace zabot::goals
