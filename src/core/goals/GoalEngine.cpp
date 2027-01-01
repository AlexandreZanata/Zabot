#include "GoalEngine.h"
#include "AdaptiveSwarm.h"
#include "RunSupport.h"

#include "Git.h"
#include "GoalControl.h"
#include "ProcessTask.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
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

// A candidate whose attempt started from an older best is replayed onto the newer best and measured again at most
// this many times; after that it is compared as it was measured (ADR-0012).
constexpr int kMaxRebases = 3;

bool isObjectId(const QString &s)
{
    static const QRegularExpression re(QStringLiteral("^[0-9a-f]{40}([0-9a-f]{24})?$"));
    return re.match(s).hasMatch();
}

// One 64-bit seed per metric sample (ADR-0013), from the system CSPRNG and drawn only when the measurement starts,
// after the candidate's code is committed: an agent cannot know the inputs its code will be measured on, and 64 bits
// cannot be searched for from the inputs a metric derives from them.
QVector<quint64> drawSeeds(int samples)
{
    QVector<quint64> seeds;
    for (int i = 0; i < qMax(1, samples); ++i)
        seeds.append(QRandomGenerator::system()->generate64());
    return seeds;
}

// The journal names a set of seeds by this digest, never by the seeds: a later measurement on the same seeds (the
// current best at the proposal) runs code under test that might read the journal. SHA-256 of the decimal seeds
// joined by ",".
QString seedsDigest(const QVector<quint64> &seeds)
{
    QStringList parts;
    for (quint64 s : seeds)
        parts << QString::number(s);
    return QString::fromLatin1(
        QCryptographicHash::hash(parts.join(QLatin1Char(',')).toLatin1(), QCryptographicHash::Sha256).toHex());
}

} // namespace

GoalEngine::GoalEngine(GoalSpec spec, Options opts, QObject *parent)
    : QObject(parent), m_spec(std::move(spec)), m_opts(std::move(opts))
{
    connect(&m_monitorTimer, &QTimer::timeout, this, [this]() { triggerMonitor(QStringLiteral("tempo")); });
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
    const QString id = m_opts.runId.isEmpty() ? newRunId(m_spec.name) : m_opts.runId;
    m_runDir = root + '/' + id;
    if (!runs::validId(id) || QFileInfo(m_runDir).isSymLink()) {
        *error = QStringLiteral("Identificador de run inválido.");
        return false;
    }
    QDir().mkpath(m_runDir + QStringLiteral("/control"));
    QDir().mkpath(m_runDir + QStringLiteral("/logs"));

    m_lock = std::make_unique<QLockFile>(m_runDir + QStringLiteral("/run.lock"));
    m_lock->setStaleLockTime(0);
    if (!m_lock->tryLock(0)) {
        qint64 pid = 0;
        QString host, app;
        m_lock->getLockInfo(&pid, &host, &app);
        *error = QStringLiteral("O run %1 já está ativo (pid %2).").arg(id).arg(pid);
        return false;
    }

    if (m_opts.resume) {
        auto st = RunStore::loadState(m_runDir);
        if (!st) {
            *error = QStringLiteral("Run %1 não encontrado em %2.").arg(m_opts.runId, root);
            return false;
        }
        m_state = *st;
        m_attemptsOnResume = m_state.attempts;
        if (m_state.status == QLatin1String("goal_met")) {
            *error = QStringLiteral("O run %1 já atingiu a meta; inicie um run novo.").arg(m_state.runId);
            return false;
        }
    } else {
        m_state.runId = id;
        if (QFileInfo::exists(m_runDir + QStringLiteral("/run.json"))) {
            *error = QStringLiteral("Já existe um run com o id %1; use resume.").arg(m_state.runId);
            return false;
        }
        m_state.name = m_spec.name;
        m_state.createdAtMs = now();
        m_state.bestRef = QStringLiteral("refs/heads/zabot/goal/%1/best").arg(m_state.runId);
    }
    // A stale stop request does not apply to this execution.
    QFile::remove(m_runDir + QStringLiteral("/control/stop"));
    m_watcher.addPath(m_runDir + QStringLiteral("/control"));

    m_store = std::make_unique<RunStore>(m_runDir);
    if (m_state.runId != id || m_state.bestRef != "refs/heads/zabot/goal/" + id + "/best"
        || (m_opts.resume && !m_store->recover())) {
        *error = QStringLiteral("Checkpoint inválido ou diário incompleto.");
        return false;
    }
    m_state.deadlineMs = runs::deadline(m_state.createdAtMs, m_spec.maxHours);
    const bool specChanged = m_opts.resume && m_state.specHash != QString::fromLatin1(m_spec.specHash);
    if (specChanged)
        m_state.cooperation = {};
    m_state.specPath = m_spec.specPath;
    m_state.specHash = QString::fromLatin1(m_spec.specHash);
    m_state.status = QStringLiteral("running");
    m_state.stopReason.clear();
    auto snapshot = m_spec.raw;
    auto agents = snapshot.value("agents").toObject();
    for (const auto &key : agents.keys()) {
        auto agent = agents.value(key).toObject();
        agent.remove("env");
        agents.insert(key, agent);
    }
    snapshot.insert("agents", agents);
    if (!runs::writeJson(m_runDir + "/spec.json", snapshot)) {
        *error = QStringLiteral("Não foi possível salvar a especificação.");
        return false;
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
    runs::heartbeat(m_heartbeat, m_runDir);
    runs::armDeadline(m_deadlineTimer, m_state.deadlineMs, [this]() {
        requestStop(QStringLiteral("limite de horas da spec atingido"), QStringLiteral("limit_reached"));
    });
    if (m_finished || m_storageFailed)
        return true;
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
    QJsonObject p;
    p.insert("reason", reason);
    p.insert("status", status);
    event(QStringLiteral("goals.stop_requested"), p);
    say(QStringLiteral("Parada pedida: %1").arg(reason));
    beginShutdown(status, reason);
}

void GoalEngine::beginShutdown(const QString &status, const QString &reason)
{
    if (m_finished || m_stopRequested)
        return;
    m_stopRequested = true;
    m_stopReason = reason;
    m_stopStatus = status;
    for (QTimer *t : std::as_const(m_laneTimers))
        t->stop();
    if (!m_baselineRunning && !m_preparing && !anyActive()) {
        finishRun(status, reason);
        return;
    }
    // Lanes still working wind down on their own: cancelled turns and commands end their attempts as "stopped";
    // a candidate that is already measured and waiting to be proposed is still proposed (ADR-0012).
    const QList<AgentSlot *> agentSlots = m_slots.values();
    for (AgentSlot *s : agentSlots)
        s->cancelTurn();
    const QList<ProcessTask *> tasks = m_tasks.values();
    for (ProcessTask *t : tasks)
        t->cancel();
    m_forceStopTimer.start(45000);
}

void GoalEngine::finishRun(const QString &status, const QString &reason)
{
    if (m_finished)
        return;
    m_finished = true;
    m_monitorTimer.stop();
    m_deadlineTimer.stop();
    m_heartbeat.stop();
    m_forceStopTimer.stop();
    for (QTimer *t : std::as_const(m_laneTimers))
        t->stop();
    const QList<AgentSlot *> agentSlots = m_slots.values();
    for (AgentSlot *s : agentSlots)
        s->shutdown();
    const QList<ProcessTask *> tasks = m_tasks.values();
    for (ProcessTask *t : tasks)
        t->cancel();
    // Attempts cut short by a forced stop still close in the journal; their numbers stay used on resume.
    for (Lane &l : m_lanes) {
        if (!l.active)
            continue;
        l.active = false;
        QJsonObject p;
        p.insert("usage", m_state.lanes[l.index].usage);
        p.insert("wall_ms", now() - m_state.lanes[l.index].startedMs);
        m_state.lanes[l.index].startedMs = 0;
        p.insert("iteration", l.iteration);
        p.insert("lane", l.index + 1);
        p.insert("kept", false);
        p.insert("outcome", QStringLiteral("interrupted"));
        if (m_state.bestMetric)
            p.insert("best_metric", *m_state.bestMetric);
        event(QStringLiteral("goals.iteration_finished"), p);
    }
    m_state.status = status;
    m_state.stopReason = reason;
    QJsonObject p;
    p.insert("status", status);
    p.insert("reason", reason);
    p.insert("iteration", m_state.iteration);
    p.insert("best_commit", m_state.bestCommit);
    if (m_state.bestMetric)
        p.insert("best_metric", *m_state.bestMetric);
    event(QStringLiteral("goals.run_finished"), p);
    persist();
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
    QTimer::singleShot(0, this, [this, code]() { emit finished(m_storageFailed ? int(ExitSetupFailed) : code); });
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
                initLanes();
                persist();
                if (!m_state.baselineDone)
                    runBaseline();
                else
                    startLanes();
            });
        };

        auto createBest = [this, top, afterBest, fail]() {
            m_state.pendingRef = {{"initial", true}};
            persist();
            if (m_storageFailed)
                return;
            git::run(this, top, {"update-ref", m_state.bestRef, m_state.bestCommit, QString()},
                     [this, afterBest, fail](const ProcessResult &ru) {
                if (!ru.ok()) {
                    fail(QStringLiteral("Não foi possível criar a referência do melhor resultado."));
                    return;
                }
                m_state.pendingRef = {};
                afterBest();
            });
        };
        if (m_opts.resume && !m_state.bestCommit.isEmpty()) {
            git::run(this, top, { QStringLiteral("rev-parse"), QStringLiteral("--verify"), m_state.bestRef },
                     [this, afterBest, createBest, fail](const ProcessResult &rr) {
                const auto actual = QString::fromUtf8(rr.output).trimmed();
                const auto pending = m_state.pendingRef;
                if (!rr.ok() && pending.value("initial").toBool()) {
                    createBest();
                    return;
                }
                if (!rr.ok() || (actual != m_state.bestCommit && actual != pending.value("commit").toString())) {
                    fail(QStringLiteral("A referência do melhor resultado divergiu do checkpoint."));
                    return;
                }
                for (int k = 0; k < m_state.lanes.size(); ++k) {
                    auto &lane = m_state.lanes[k];
                    if (!lane.startedMs)
                        continue;
                    const bool kept = actual != m_state.bestCommit && pending.value("lane").toInt() == k + 1;
                    QJsonObject p{{"iteration", lane.iteration}, {"lane", k + 1}, {"kept", kept},
                                  {"outcome", kept ? "kept" : "interrupted"}, {"usage", lane.usage},
                                  {"wall_ms", now() - lane.startedMs}};
                    if (kept) {
                        m_state.bestCommit = actual;
                        m_state.bestMetric = pending.value("metric").toDouble();
                        m_state.bestVerified = pending.value("verified").toBool();
                        m_state.bestSummary = pending.value("summary").toString();
                        m_state.bestLane = k;
                        m_state.bestIteration = lane.iteration;
                        ++m_state.kept;
                        ++m_state.attempts;
                        m_state.attemptsSinceImprovement = m_state.iterationsSinceImprovement = 0;
                        lane.consecutiveFailures = 0;
                        Lane restored;
                        restored.index = k;
                        restored.iteration = lane.iteration;
                        restored.summary = m_state.bestSummary;
                        recordHistory(restored, "kept", QStringLiteral("recuperada"), actual, m_state.bestMetric);
                        event("goals.candidate_kept", pending);
                    }
                    lane.startedMs = 0;
                    event("goals.iteration_finished", p);
                }
                m_state.pendingRef = {};
                persist();
                afterBest();
            });
            return;
        }
        git::run(this, top, { QStringLiteral("rev-parse"), QStringLiteral("--verify"), m_spec.baseRef + QStringLiteral("^{commit}") },
                 [this, createBest, fail](const ProcessResult &rb) {
            if (!rb.ok()) {
                fail(QStringLiteral("workspace.base \"%1\" não é um commit (o repositório tem commits?).").arg(m_spec.baseRef));
                return;
            }
            m_state.baseCommit = QString::fromUtf8(rb.output).trimmed();
            m_state.bestCommit = m_state.baseCommit;
            createBest();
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

void GoalEngine::resetLane(int lane, const QString &commit, std::function<void(bool, QString)> done)
{
    checkLaneGitLink(lane);
    const QString dir = m_runDir + QStringLiteral("/lanes/%1").arg(lane + 1);
    QList<QStringList> steps{ { QStringLiteral("reset"), QStringLiteral("-q"), QStringLiteral("--hard"), commit } };
    if (m_spec.cleanUntracked)
        steps.append({ QStringLiteral("clean"), QStringLiteral("-q"), QStringLiteral("-fd") });
    // Ignored files survive "clean -fd" (build caches stay); under protected paths nothing outside the commit may
    // stay, whatever workspace.clean says (see scrubProtected).
    if (!m_spec.protectedPaths.isEmpty())
        steps.append(QStringList{ QStringLiteral("clean"), QStringLiteral("-q"), QStringLiteral("-ffdx"), QStringLiteral("--") }
                     + m_spec.protectedPaths);
    git::sequence(this, dir, steps, [this, lane, dir, commit, done](bool ok, const QString &err) {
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
                          QStringLiteral("-B"), branch, dir, commit } },
                      [done](bool ok2, const QString &err2) { done(ok2, err2); });
    });
}

void GoalEngine::initLanes()
{
    qDeleteAll(m_laneTimers);
    m_laneTimers.clear();
    m_lanes.clear();
    m_lanes.resize(m_spec.lanes);
    // A run.json written before ADR-0012 has no per-lane state: every lane resumes from the run's iteration.
    const QList<LaneState> saved = m_state.lanes;
    m_state.lanes.clear();
    for (int k = 0; k < m_spec.lanes; ++k) {
        Lane &lane = m_lanes[k];
        lane.index = k;
        lane.dir = m_runDir + QStringLiteral("/lanes/%1").arg(k + 1);
        lane.cwd = m_state.projectRel.isEmpty() ? lane.dir : lane.dir + QLatin1Char('/') + m_state.projectRel;
        if (k < saved.size()) {
            lane.iteration = saved.at(k).iteration;
            lane.consecutiveFailures = saved.at(k).consecutiveFailures;
        } else {
            lane.iteration = m_state.iteration;
            lane.consecutiveFailures = m_state.consecutiveFailedIterations;
        }
        LaneState ls;
        ls.iteration = lane.iteration;
        ls.consecutiveFailures = lane.consecutiveFailures;
        m_state.lanes.append(ls);
        auto *timer = new QTimer(this);
        timer->setSingleShot(true);
        // The lane is either waiting or running. Reuse its timer so long watchdogs do not pile up.
        timer->setTimerType(Qt::PreciseTimer);
        connect(timer, &QTimer::timeout, this, [this, k]() {
            if (m_lanes[k].active)
                requestStop(QStringLiteral("Tempo limite da tentativa atingido."), "stopped");
            else
                startAttempt(k);
        });
        m_laneTimers.append(timer);
    }
    if (m_state.attemptsSinceImprovement < 0)
        m_state.attemptsSinceImprovement = m_state.iterationsSinceImprovement * m_spec.lanes;
}

void GoalEngine::runBaseline()
{
    m_baselineRunning = true;
    const quint64 gen = ++m_gen;
    const Alive alive = [this, gen]() { return gen == m_gen && !m_finished; };
    const QString base = m_state.bestCommit;
    say(QStringLiteral("Medindo a linha de base em %1…").arg(base.left(12)));
    resetLane(0, base, [this, alive, base](bool ok, const QString &err) {
        if (!alive())
            return;
        if (!ok) {
            m_baselineRunning = false;
            finishRun(QStringLiteral("setup_failed"), err);
            return;
        }
        const QString dir = m_lanes[0].dir;
        const QString cwd = m_lanes[0].cwd;
        measure(0, dir, cwd, base, base, alive, [this, alive, cwd](std::optional<double> metric, const QString &merr) {
            if (!alive())
                return;
            auto conclude = [this, metric, merr](bool verified) {
                m_baselineRunning = false;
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
                startLanes();
            };
            const bool meetsTarget = metric && m_spec.metric.target
                    && (m_spec.metric.direction == Direction::Minimize ? *metric <= *m_spec.metric.target
                                                                       : *metric >= *m_spec.metric.target);
            if (m_spec.verify && meetsTarget) {
                runMeasured(0, m_spec.verify->command, cwd, m_spec.verify->timeoutS * 1000, commandEnv(0),
                            m_runDir + QStringLiteral("/logs/baseline-verify.log"), alive,
                            [conclude](const ProcessResult &r) { conclude(r.ok()); });
            } else {
                conclude(false);
            }
        });
    });
}

// ---------------------------------------------------------------------------------------------
// lane loop (ADR-0012): every lane repeats attempts on its own; there is no barrier between lanes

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

void GoalEngine::startLanes()
{
    if (m_finished)
        return;
    if (m_stopRequested) {
        finishRun(m_stopStatus, m_stopReason);
        return;
    }
    if (m_spec.stopOnGoal && m_state.iteration > 0 && goalReached()) {
        finishRun(QStringLiteral("goal_met"), QStringLiteral("o melhor já atinge a meta"));
        return;
    }
    for (int k = 0; k < m_lanes.size() && !m_finished; ++k)
        startAttempt(k);
}

bool GoalEngine::anyActive() const
{
    for (const Lane &l : m_lanes) {
        if (l.active)
            return true;
    }
    return false;
}

void GoalEngine::finishIfIdle()
{
    if (m_finished || m_preparing || m_baselineRunning || anyActive())
        return;
    if (m_stopRequested) {
        finishRun(m_stopStatus, m_stopReason);
        return;
    }
    if (m_spec.maxIterations <= 0 || m_lanes.isEmpty())
        return;
    for (const Lane &l : m_lanes) {
        if (l.iteration < m_spec.maxIterations)
            return;  // this lane still has budget (it is waiting for its next attempt)
    }
    finishRun(QStringLiteral("limit_reached"), QStringLiteral("max_iterations (%1) atingido").arg(m_spec.maxIterations));
}

void GoalEngine::scheduleLane(int k, int delayS, const QString &why)
{
    if (m_finished)
        return;
    if (m_stopRequested) {
        finishIfIdle();
        return;
    }
    if (delayS > 0) {
        const QString who = m_spec.lanes > 1 ? QStringLiteral("Faixa %1: aguardando").arg(k + 1) : QStringLiteral("Aguardando");
        say(QStringLiteral("%1 %2 s%3.").arg(who).arg(delayS).arg(why.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(why)));
    }
    m_laneTimers[k]->start(qMax(0, delayS) * 1000);
}

void GoalEngine::startAttempt(int k)
{
    if (m_finished)
        return;
    Lane &l = m_lanes[k];
    if (l.active)
        return;
    if (m_stopRequested) {
        finishIfIdle();
        return;
    }
    if (m_spec.maxIterations > 0 && l.iteration >= m_spec.maxIterations) {
        if (!l.capped && m_spec.lanes > 1)
            say(QStringLiteral("Faixa %1: limite de %2 iterações atingido.").arg(k + 1).arg(m_spec.maxIterations));
        l.capped = true;
        finishIfIdle();
        return;
    }
    // Optional adaptive readers in cooldown must not hold the author.
    const qint64 wakeAt = earliestAvailability(m_spec.adaptive ? QStringList{m_spec.nodes[m_spec.author].role}
                                                             : rolesInUse());
    if (wakeAt > now()) {
        const int waitS = int((wakeAt - now() + 999) / 1000);
        QJsonObject p;
        p.insert("until_ms", double(wakeAt));
        p.insert("lane", k + 1);
        event(QStringLiteral("goals.wait_scheduled"), p);
        scheduleLane(k, waitS, QStringLiteral("todos os agentes de algum papel estão esfriando"));
        return;
    }

    ++l.iteration;
    ++l.gen;
    l.active = true;
    l.base = m_state.bestCommit;
    l.baseMetric = m_state.bestMetric;
    l.nodes = QVector<NodeRun>(int(m_spec.nodes.size()));
    l.failed = false;
    l.failReason.clear();
    l.failKind.clear();
    l.settled = false;
    l.running = 0;
    l.commit.clear();
    l.metric.reset();
    l.verified = false;
    l.verifyFailed = false;
    l.summary.clear();
    l.agentsUsed.clear();
    l.measureTag.clear();
    l.rebasedCommit.clear();
    l.rebasedBase.clear();
    l.rebasedMetric.reset();
    l.rebasedVerified = false;
    l.rebasedVerifyFailed = false;
    l.rebases = 0;
    l.rebaseConflict = false;
    l.confirmed.clear();
    l.unconfirmed = false;
    l.seeds.clear();
    l.baseRef.reset();
    l.rebasedSeeds.clear();
    l.rebasedBaseRef.reset();
    l.bestRefs.clear();
    l.confirmedValues.clear();
    l.bestReferences = 0;
    l.repairs = 0;
    l.verifyOutput.clear();
    l.repairedFrom.clear();
    m_state.iteration = qMax(m_state.iteration, l.iteration);
    m_state.lanes[k].iteration = l.iteration;
    m_state.lanes[k].startedMs = now();
    m_state.lanes[k].usage = {};
    if (m_spec.attemptTimeoutS > 0)
        m_laneTimers[k]->start(m_spec.attemptTimeoutS * 1000);

    QJsonObject p;
    p.insert("iteration", l.iteration);
    p.insert("lane", k + 1);
    p.insert("base_commit", l.base);
    event(QStringLiteral("goals.iteration_started"), p);
    if (m_spec.adaptive)
        planTeam(l);
    persist();
    if (m_spec.lanes > 1)
        say(QStringLiteral("Faixa %1 · iteração %2 — melhor atual %3.").arg(k + 1).arg(l.iteration).arg(fmtMetric(m_state.bestMetric)));
    else
        say(QStringLiteral("Iteração %1 — melhor atual %2.").arg(l.iteration).arg(fmtMetric(m_state.bestMetric)));

    // resetLane recreates the worktree if it is missing or corrupted.
    const Alive alive = laneAlive(k);
    resetLane(k, l.base, [this, k, alive](bool ok, const QString &err) {
        if (!alive())
            return;
        if (!ok) {
            failLane(k, QStringLiteral("setup_failed"), err);
            return;
        }
        scheduleNodes(k);
    });
}

void GoalEngine::scheduleNodes(int k)
{
    Lane &lane = m_lanes[k];
    if (lane.settled || !lane.active)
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
        if (nr.st == NodeRun::St::Done)
            continue;
        if (nr.st != NodeRun::St::Pending) {
            allDone = false;
            continue;
        }
        bool ready = true;
        for (int p : m_spec.preds[i]) {
            if (lane.nodes[p].st != NodeRun::St::Done)
                ready = false;
        }
        if (ready && m_spec.adaptive && i == m_spec.integration && canSkipIntegration(lane)) {
            nr.st = NodeRun::St::Done;
            lane.integrationSkipped = true;
            continue;
        }
        allDone = false;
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
        if (nr.timedOut)
            endNodeWithoutRetry(k, i, QStringLiteral("node_failed"),
                                QStringLiteral("a etapa \"%1\" terminou por tempo limite e nenhum outro agente do papel \"%2\" está disponível para refazê-la")
                                        .arg(node.id, node.role));
        else
            endNodeWithoutRetry(k, i, QStringLiteral("no_agent"),
                                QStringLiteral("nenhum agente disponível para o papel \"%1\" na etapa \"%2\"").arg(node.role, node.id));
        return;
    }
    AgentSlot *slot = obtainSlot(slotKey, profile, lane.dir, m_spec.adaptive && node.access == NodeAccess::Read);
    if (m_spec.adaptive && i == m_spec.author && lane.teamSize > 1
        && slot->turnsInSession() + 2 > m_spec.sessionMaxTurns)
        slot->renewSession();
    nr.st = NodeRun::St::Running;
    nr.profile = profile;
    nr.slotKey = slotKey;
    nr.tried.insert(profile);
    ++lane.running;
    const QString prompt = agentPrompt(k, i, slot, slotKey);
    const int timeoutMs = (node.timeoutS > 0 ? node.timeoutS : m_spec.turnTimeoutS) * 1000;
    const quint64 gen = lane.gen;
    say(QStringLiteral("  faixa %1 · %2 → %3").arg(k + 1).arg(node.id, profile));
    slot->runTurn(prompt, timeoutMs, [this, gen, k, i](const TurnResult &r) { onAgentTurn(gen, k, i, r); });
}

void GoalEngine::onAgentTurn(quint64 gen, int k, int i, const TurnResult &r)
{
    if (gen != m_lanes[k].gen || m_finished)
        return;
    Lane &lane = m_lanes[k];
    NodeRun &nr = lane.nodes[i];
    const NodeSpec &node = m_spec.nodes[i];
    --lane.running;
    QJsonObject where;
    where.insert("iteration", lane.iteration);
    where.insert("lane", k + 1);
    where.insert("node", node.id);
    recordTurn(nr.profile, r, QStringLiteral("faixa %1 · %2").arg(k + 1).arg(node.id), where);

    QJsonObject p = r.metrics();
    p.insert("iteration", lane.iteration);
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
        if (!r.text.isEmpty() && (!m_spec.adaptive || node.access == NodeAccess::Write)) {
            QString text = r.text.trimmed();
            if (m_spec.adaptive && text.contains(QLatin1Char('\n')) && text.section(QLatin1Char('\n'), -1).contains("\"used\""))
                text = text.section(QLatin1Char('\n'), 0, -2);
            lane.summary = summarize(text);
        }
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
            if (gen != m_lanes[k].gen || m_finished)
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
    if (nr.attempts < m_spec.nodeRetries && retryAgentAvailable(k, i)) {
        ++nr.attempts;
        nr.st = NodeRun::St::Pending;
        say(QStringLiteral("  faixa %1 · %2: %3 (%4); nova tentativa com outro agente.")
                .arg(k + 1).arg(node.id, QLatin1String(TurnResult::kindName(r.kind)), oneLine(r.error, 160)));
        scheduleNodes(k);
        return;
    }
    // Benchmarks round 6 (2026-12-19): with one agent per role the engine announced a retry with another agent that
    // did not exist, then reported a timed-out turn that had changed nothing as salvaged.
    endNodeWithoutRetry(k, i, QStringLiteral("node_failed"),
                        QStringLiteral("etapa \"%1\" falhou: %2 %3").arg(node.id, QLatin1String(TurnResult::kindName(r.kind)),
                                                                       oneLine(r.error, 200)));
}

bool GoalEngine::retryAgentAvailable(int k, int i) const
{
    // The same choice startAgentNode makes: the session the node continues, or another agent of its role.
    const Lane &lane = m_lanes[k];
    const NodeRun &nr = lane.nodes[i];
    const NodeSpec &node = m_spec.nodes[i];
    if (!node.continueFrom.isEmpty()) {
        const NodeRun &prev = lane.nodes[m_spec.nodeIndex(node.continueFrom)];
        if (!prev.profile.isEmpty() && !nr.tried.contains(prev.profile) && profileAvailable(prev.profile))
            return true;
    }
    return !pickProfile(node.role, k, nr.tried).isEmpty();
}

void GoalEngine::endNodeWithoutRetry(int k, int i, const QString &kind, const QString &reason)
{
    Lane &lane = m_lanes[k];
    auto fail = [this, k, i, kind, reason]() {
        m_lanes[k].nodes[i].st = NodeRun::St::Failed;
        failLane(k, kind, reason);
    };
    if (!lane.nodes[i].timedOut || !m_spec.salvageOnTimeout || m_stopRequested) {
        fail();
        return;
    }
    // Salvage only real partial work: the worktree must hold changes (the agent may also have written after the
    // check made when its turn timed out). Running while it checks, so scheduleNodes does not start the node again.
    lane.nodes[i].st = NodeRun::St::Running;
    const quint64 gen = lane.gen;
    git::run(this, lane.dir, { QStringLiteral("status"), QStringLiteral("--porcelain"), QStringLiteral("--untracked-files=all") },
             [this, gen, k, i, fail](const ProcessResult &rs) {
        if (gen != m_lanes[k].gen || m_finished)
            return;
        if (m_stopRequested) {
            m_lanes[k].nodes[i].st = NodeRun::St::Failed;
            failLane(k, QStringLiteral("stopped"), QStringLiteral("parada pedida"));
            return;
        }
        if (rs.ok() && !rs.output.trimmed().isEmpty() && salvageNode(k, i))
            return;
        fail();
    });
}

void GoalEngine::reportStall(int k)
{
    // The loop never stops on its own, so a long run without progress must reach the owner. Benchmarks
    // (2026-12-18) showed agents explaining, iteration after iteration, that the goal's tests contradicted each
    // other. Report at 3, 6, 12, 24… iterations without improvement, with what the agents said. With
    // asynchronous lanes an iteration is worth graph.lanes finished attempts (ADR-0012).
    const int lanes = qMax(1, m_spec.lanes);
    if (m_state.attemptsSinceImprovement == 0 || m_state.attemptsSinceImprovement % lanes != 0)
        return;
    const int since = m_state.attemptsSinceImprovement / lanes;
    const int q = since / 3;
    if (since % 3 != 0 || (q & (q - 1)) != 0)
        return;
    QJsonArray summaries;
    const int from = qMax(0, int(m_state.history.size()) - lanes);
    for (int i = from; i < m_state.history.size(); ++i) {
        const HistoryEntry &e = m_state.history.at(i);
        if (!e.summary.isEmpty() && e.status != QLatin1String("baseline"))
            summaries.append(oneLine(e.summary, 300));
    }
    QJsonObject p;
    p.insert("iteration", m_lanes[k].iteration);
    p.insert("lane", k + 1);
    p.insert("iterations_since_improvement", since);
    p.insert("attempts_since_improvement", m_state.attemptsSinceImprovement);
    if (m_state.bestMetric)
        p.insert("best_metric", *m_state.bestMetric);
    p.insert("summaries", summaries);
    event(QStringLiteral("goals.stalled"), p);
    const QString lastWord = summaries.isEmpty() ? QStringLiteral("(nenhum resumo)") : summaries.last().toString();
    control::appendGoalAlert(m_state.runId, QStringLiteral("stalled"),
                             QStringLiteral("%1 iterações sem melhora. Última palavra: %2").arg(since).arg(lastWord), p);
    say(QStringLiteral("Atenção: %1 iterações seguidas sem melhora. Última palavra dos agentes: %2")
            .arg(since)
            .arg(lastWord));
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
    nr.salvaged = true;
    nr.output = QStringLiteral("(o turno terminou por tempo limite; as mudanças parciais seguem para a medição)");
    // The partial work is this agent's: credit it, so a kept candidate names its author (benchmarks round 5,
    // 2026-12-19: a salvaged winner was kept with an empty agent list and left out of the per-model wins).
    if (!lane.agentsUsed.contains(nr.profile))
        lane.agentsUsed << nr.profile;
    QJsonObject p;
    p.insert("iteration", lane.iteration);
    p.insert("lane", k + 1);
    p.insert("node", m_spec.nodes[i].id);
    p.insert("profile", nr.profile);
    event(QStringLiteral("goals.node_salvaged"), p);
    control::appendGoalAlert(m_state.runId, QStringLiteral("node_salvaged"),
                             QStringLiteral("Faixa %1 · %2: turno cortado; mudanças parciais enviadas para medição.")
                                     .arg(k + 1).arg(m_spec.nodes[i].id), p);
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
    const quint64 gen = lane.gen;
    const int timeoutMs = (node.timeoutS > 0 ? node.timeoutS : 600) * 1000;
    say(QStringLiteral("  faixa %1 · %2 → comando").arg(k + 1).arg(node.id));
    track(shell(node.command, lane.cwd, timeoutMs, commandEnv(k), laneLog(k, node.id),
                [this, gen, k, i](const ProcessResult &r) {
        if (gen != m_lanes[k].gen || m_finished)
            return;
        Lane &l = m_lanes[k];
        NodeRun &n = l.nodes[i];
        const NodeSpec &ns = m_spec.nodes[i];
        --l.running;
        n.output = QStringLiteral("$ %1\n(%2)\n%3").arg(ns.command, r.describe(), tail(QString::fromUtf8(r.output), 6000));
        if (!r.ok() && (ns.onFail == OnFail::Discard || r.cancelled)) {
            n.st = NodeRun::St::Failed;
            if (m_stopRequested)
                failLane(k, QStringLiteral("stopped"), QStringLiteral("parada pedida"));
            else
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
    p.insert("iteration", laneIteration(k));
    p.insert("lane", k + 1);
    p.insert("paths", QJsonArray{ QStringLiteral(".git") });
    event(QStringLiteral("goals.protected_reverted"), p);
    say(QStringLiteral("  faixa %1: o arquivo .git do worktree foi alterado e restaurado.").arg(k + 1));
}

void GoalEngine::commitLane(int k, std::function<void()> next)
{
    checkLaneGitLink(k);
    const QString dir = m_lanes[k].dir;
    // Changes are taken against the best the attempt started from, even if best moved meanwhile (ADR-0012).
    const QString best = m_lanes[k].base;
    const Alive guard = laneAlive(k);

    auto doCommit = [this, k, dir, best, guard, next]() {
        git::run(this, dir, { QStringLiteral("diff"), QStringLiteral("--cached"), QStringLiteral("--quiet"), best },
                 [this, k, dir, best, guard, next](const ProcessResult &rd) {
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
                const Lane &lc = m_lanes[k];
                const QString repaired = lc.repairs > 0 ? QStringLiteral(" (conserto %1)").arg(lc.repairs) : QString();
                const QString msg = QStringLiteral("goal(%1): iteração %2, faixa %3%4\n\n%5")
                        .arg(m_spec.name).arg(lc.iteration).arg(k + 1).arg(repaired, lc.summary);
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
                    p.insert("iteration", m_lanes[k].iteration);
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
    const Alive alive = laneAlive(k);
    Lane &l = m_lanes[k];
    l.seeds = drawSeeds(m_spec.metric.samples);
    measureSamples(k, l.dir, l.cwd, l.base, l.commit, l.seeds, alive,
                   [this, k, alive, next](std::optional<double> metric, const QString &err) {
        if (!alive())
            return;
        if (!metric) {
            if (m_stopRequested)
                failLane(k, QStringLiteral("stopped"), QStringLiteral("parada pedida"));
            else
                failLane(k, QStringLiteral("metric_failed"), QStringLiteral("métrica indisponível: %1").arg(err));
            return;
        }
        m_lanes[k].metric = metric;
        say(QStringLiteral("  faixa %1: métrica %2.").arg(k + 1).arg(fmtMetric(metric)));
        if (!m_spec.metric.paired) {
            next();
            return;
        }
        // goal.metric.paired (ADR-0013): the commit the attempt started from, measured on the candidate's seeds, outside
        // the proposal queue; then the worktree goes back to the candidate (for goal.verify).
        if (m_stopRequested) {
            failLane(k, QStringLiteral("stopped"), QStringLiteral("parada pedida"));
            return;
        }
        const Lane &lp = m_lanes[k];
        measureReference(k, lp.base, lp.commit, *metric, lp.seeds, QStringLiteral("base"), QStringLiteral("-ref"), alive,
                         [this, k, alive, next](std::optional<double> ref, const QString &rerr) {
            if (!alive())
                return;
            if (!ref) {
                if (m_stopRequested)
                    failLane(k, QStringLiteral("stopped"), QStringLiteral("parada pedida"));
                else
                    failLane(k, QStringLiteral("metric_failed"),
                             QStringLiteral("medição pareada do ponto de partida indisponível: %1").arg(rerr));
                return;
            }
            m_lanes[k].baseRef = ref;
            resetLane(k, m_lanes[k].commit, [this, k, alive, next](bool ok, const QString &e) {
                if (!alive())
                    return;
                if (!ok) {
                    failLane(k, QStringLiteral("git_failed"), QStringLiteral("não foi possível voltar ao candidato: %1").arg(e));
                    return;
                }
                next();
            });
        });
    });
}

void GoalEngine::verifyLane(int k, std::function<void()> next)
{
    // Verification only matters for a candidate that beats the current best; a candidate that does not is either
    // discarded or replayed onto a newer best and verified there (ADR-0012).
    // Paired (ADR-0013): whether the candidate improves is known only against its base on the same seeds.
    const Lane &lv = m_lanes[k];
    if (!m_spec.verify || !improvesOn(*lv.metric, lv.baseRef, m_state.bestMetric)) {
        next();
        return;
    }
    if (m_stopRequested) {
        failLane(k, QStringLiteral("stopped"), QStringLiteral("parada pedida"));
        return;
    }
    verifyWithAnalysis(k, [this, k, next](bool ok, const QString &err) {
        if (!ok) {
            Lane &l = m_lanes[k];
            if (m_stopRequested) {
                failLane(k, QStringLiteral("stopped"), QStringLiteral("parada pedida"));
            } else if (l.base != m_state.bestCommit) {
                // Built on an older best: the newer best may hold what this tree lacks (e.g. another lane fixed a
                // test). The candidate cannot be kept as it is, but its combination with the new best is still
                // measured and verified (ADR-0012).
                l.verifyFailed = true;
                say(QStringLiteral("  faixa %1: a verificação falhou sobre o melhor antigo; tentando combinar com o novo melhor.").arg(k + 1));
                next();
            } else {
                const QString reason = QStringLiteral("verificação falhou (%1)").arg(err);
                if (!requestRepair(k, reason))
                    failLane(k, QStringLiteral("verify_failed"), reason);
            }
            return;
        }
        m_lanes[k].verified = true;
        next();
    });
}

void GoalEngine::verifyCandidate(int k, Alive alive, std::function<void(bool, QString)> done)
{
    const Lane &l = m_lanes[k];
    runMeasured(k, m_spec.verify->command, l.cwd, m_spec.verify->timeoutS * 1000, commandEnv(k),
                laneLog(k, QStringLiteral("verify") + l.measureTag), alive,
                [this, k, alive, done](const ProcessResult &r) {
        if (!alive())
            return;
        m_lanes[k].verifyOutput = QString::fromUtf8(r.output);  // for a repair turn (ADR-0014); never journaled
        done(r.ok(), r.describe());
    });
}

bool GoalEngine::requestRepair(int k, const QString &reason)
{
    Lane &l = m_lanes[k];
    if (!m_spec.verify || l.repairs >= m_spec.verify->repairTurns || m_stopRequested || l.commit.isEmpty())
        return false;
    // ADR-0014: the agent of the last writing agent node knows the candidate. It repairs even while cooling down from
    // that node's own timeout (salvaged work: the agent is slow, not broken); cooling down for any other failure,
    // another agent of the same role repairs it in a fresh session.
    int node = -1;
    for (int j = int(m_spec.topoOrder.size()) - 1; j >= 0 && node < 0; --j) {
        const int i = m_spec.topoOrder[j];
        const NodeSpec &ns = m_spec.nodes[i];
        if (ns.type == NodeType::Agent && ns.access == NodeAccess::Write && !ns.role.isEmpty()
            && l.nodes[i].st == NodeRun::St::Done && !l.nodes[i].profile.isEmpty())
            node = i;
    }
    if (node < 0)
        return false;
    const NodeSpec &ns = m_spec.nodes[node];
    const NodeRun &nr = l.nodes[node];
    QString profile;
    QString slotKey;
    if (profileAvailable(nr.profile) || nr.salvaged) {
        profile = nr.profile;
        slotKey = nr.slotKey;
    } else {
        profile = pickProfile(ns.role, k, {});
        if (profile.isEmpty())
            return false;
        slotKey = QStringLiteral("lane%1|%2|%3").arg(k + 1).arg(ns.continueFrom.isEmpty() ? ns.id : ns.continueFrom, profile);
    }
    ++l.repairs;
    l.repairedFrom = l.commit;
    QJsonObject p;
    p.insert("iteration", l.iteration);
    p.insert("lane", k + 1);
    p.insert("commit", l.commit);
    p.insert("node", ns.id);
    p.insert("profile", profile);
    p.insert("attempt", l.repairs);
    p.insert("reason", oneLine(reason, 300));
    event(QStringLiteral("goals.repair_requested"), p);
    say(QStringLiteral("  faixa %1: a verificação falhou; %2 tenta consertar o candidato (conserto %3 de %4).")
            .arg(k + 1).arg(profile).arg(l.repairs).arg(m_spec.verify->repairTurns));
    // The lane goes back to exactly the candidate's commit: files left by the verification are not the repair's.
    ++l.running;
    const quint64 gen = l.gen;
    const Alive alive = laneAlive(k);
    resetLane(k, l.commit, [this, k, gen, alive, node, profile, slotKey, reason](bool ok, const QString &err) {
        if (!alive())
            return;
        Lane &lr = m_lanes[k];
        if (!ok || m_stopRequested) {
            --lr.running;
            if (m_stopRequested)
                failLane(k, QStringLiteral("stopped"), QStringLiteral("parada pedida"));
            else
                failLane(k, QStringLiteral("verify_failed"),
                         QStringLiteral("%1; não foi possível preparar o conserto: %2").arg(reason, oneLine(err, 160)));
            return;
        }
        const NodeSpec &nsr = m_spec.nodes[node];
        AgentSlot *slot = obtainSlot(slotKey, profile, lr.dir);
        const QString prompt = repairPrompt(k, node, slot, slotKey);
        const int timeoutMs = (nsr.timeoutS > 0 ? nsr.timeoutS : m_spec.turnTimeoutS) * 1000;
        say(QStringLiteral("  faixa %1 · conserto → %2").arg(k + 1).arg(profile));
        slot->runTurn(prompt, timeoutMs, [this, gen, k, node, profile, reason](const TurnResult &r) {
            onRepairTurn(gen, k, node, profile, reason, r);
        });
    });
    return true;
}

void GoalEngine::onRepairTurn(quint64 gen, int k, int node, const QString &profile, const QString &reason,
                              const TurnResult &r)
{
    if (gen != m_lanes[k].gen || m_finished)
        return;
    Lane &l = m_lanes[k];
    --l.running;
    QJsonObject where;
    where.insert("iteration", l.iteration);
    where.insert("lane", k + 1);
    where.insert("node", m_spec.nodes[node].id);
    where.insert("repair", l.repairs);
    recordTurn(profile, r, QStringLiteral("faixa %1 · conserto").arg(k + 1), where);
    if (m_stopRequested || r.kind == TurnResult::Kind::Cancelled) {
        failLane(k, QStringLiteral("stopped"), QStringLiteral("parada pedida"));
        return;
    }
    // A repair turn that ran out of time is measured like a salvaged node: the tree comparison below and the fresh
    // measurement decide.
    const bool salvaged = r.kind == TurnResult::Kind::Timeout && m_spec.salvageOnTimeout;
    if (!r.ok() && !salvaged) {
        failLane(k, QStringLiteral("verify_failed"), QStringLiteral("%1; o conserto falhou (%2)")
                         .arg(reason, QLatin1String(TurnResult::kindName(r.kind))));
        return;
    }
    if (!l.agentsUsed.contains(profile))
        l.agentsUsed << profile;
    if (l.summary.isEmpty() && !r.text.isEmpty())
        l.summary = summarize(r.text);
    // The candidate and its repair become one commit on the attempt's base, measured and verified from scratch.
    const Alive alive = laneAlive(k);
    git::run(this, l.dir, { QStringLiteral("reset"), QStringLiteral("-q"), QStringLiteral("--soft"), l.base },
             [this, k, alive, reason](const ProcessResult &rr) {
        if (!alive())
            return;
        if (!rr.ok()) {
            failLane(k, QStringLiteral("git_failed"), QStringLiteral("reset do conserto falhou: %1").arg(rr.describe()));
            return;
        }
        if (m_stopRequested) {
            failLane(k, QStringLiteral("stopped"), QStringLiteral("parada pedida"));
            return;
        }
        Lane &lc = m_lanes[k];
        lc.commit.clear();
        lc.metric.reset();
        lc.verified = false;
        lc.verifyFailed = false;
        lc.seeds.clear();
        lc.baseRef.reset();
        lc.measureTag = QStringLiteral("-repair%1").arg(lc.repairs);
        commitLane(k, [this, k, alive, reason]() {
            const Lane &lt = m_lanes[k];
            git::run(this, lt.dir, { QStringLiteral("diff"), QStringLiteral("--quiet"), lt.repairedFrom, lt.commit },
                     [this, k, alive, reason](const ProcessResult &rd) {
                if (!alive())
                    return;
                if (rd.started && rd.exitCode == 0) {
                    // Nothing changed outside the protected paths: the verification would fail the same way.
                    failLane(k, QStringLiteral("verify_failed"),
                             QStringLiteral("%1; o conserto não mudou o candidato").arg(reason));
                    return;
                }
                measureLane(k, [this, k]() {
                    verifyLane(k, [this, k]() { laneDone(k); });
                });
            });
        });
    });
}

void GoalEngine::laneDone(int k)
{
    Lane &lane = m_lanes[k];
    if (lane.settled || !lane.active)
        return;
    lane.settled = true;
    if (lane.failed) {
        finishAttempt(k, Outcome::Failed);
        return;
    }
    queueProposal(k);
}

void GoalEngine::recordHistory(const Lane &l, const QString &status, const QString &reason, const QString &commit,
                               const std::optional<double> &metric)
{
    HistoryEntry e;
    e.iteration = l.iteration;
    e.lane = l.index;
    e.agents = l.agentsUsed.join(QLatin1Char(','));
    e.commit = commit;
    e.metric = metric;
    e.status = status;
    e.reason = reason;
    e.summary = l.summary;
    e.atMs = now();
    m_state.history.append(e);
    while (m_state.history.size() > 200)
        m_state.history.removeFirst();
    m_store->appendResult(e);
}

void GoalEngine::finishAttempt(int k, Outcome outcome)
{
    Lane &l = m_lanes[k];
    if (!l.active)
        return;
    if (outcome == Outcome::Failed) {
        ++m_state.failedLanes;
        QJsonObject p;
        p.insert("iteration", l.iteration);
        p.insert("lane", k + 1);
        p.insert("reason", l.failReason);
        p.insert("kind", l.failKind);
        // Candidates that never reached measurement are discards, not lane failures.
        const bool noChanges = l.failKind == QLatin1String("no_changes") || l.failKind == QLatin1String("binary_rejected");
        event(noChanges ? QStringLiteral("goals.candidate_discarded") : QStringLiteral("goals.lane_failed"), p);
        recordHistory(l, noChanges ? QStringLiteral("discarded") : QStringLiteral("failed"), l.failReason, l.commit, l.metric);
        say(QStringLiteral("  faixa %1: descartada — %2").arg(k + 1).arg(oneLine(l.failReason, 200)));
    }
    const bool kept = outcome == Outcome::Kept;
    // An attempt cut short by a stop is not the lane's failure: it counts neither toward the backoff on resume nor
    // toward the stall alert.
    const bool stopped = outcome == Outcome::Failed && l.failKind == QLatin1String("stopped");
    m_laneTimers[k]->stop();
    l.active = false;
    if (outcome != Outcome::Failed)
        l.consecutiveFailures = 0;
    else if (!stopped)
        ++l.consecutiveFailures;
    m_state.lanes[k].consecutiveFailures = l.consecutiveFailures;
    int fewest = l.consecutiveFailures;
    for (const Lane &o : std::as_const(m_lanes))
        fewest = qMin(fewest, o.consecutiveFailures);
    m_state.consecutiveFailedIterations = fewest;  // attempts in a row in which no lane had a valid candidate
    ++m_state.attempts;
    if (!stopped) {
        m_state.attemptsSinceImprovement = kept ? 0 : m_state.attemptsSinceImprovement + 1;
        m_state.iterationsSinceImprovement = m_state.attemptsSinceImprovement / qMax(1, m_spec.lanes);
        reportStall(k);
    }

    QJsonObject p;
    p.insert("iteration", l.iteration);
    p.insert("lane", k + 1);
    p.insert("kept", kept);
    p.insert("outcome", kept ? QStringLiteral("kept")
                             : outcome == Outcome::Discarded ? QStringLiteral("discarded") : QStringLiteral("failed"));
    if (m_state.bestMetric)
        p.insert("best_metric", *m_state.bestMetric);
    p.insert("wall_ms", now() - m_state.lanes[k].startedMs);
    p.insert("usage", m_state.lanes[k].usage);
    if (m_spec.adaptive && !stopped)
        rememberTeam(l, kept);
    m_state.lanes[k].startedMs = 0;
    event(QStringLiteral("goals.iteration_finished"), p);
    persist();
    releaseProposal(k);

    if (kept && goalReached()) {
        QJsonObject g;
        g.insert("iteration", l.iteration);
        g.insert("lane", k + 1);
        g.insert("commit", m_state.bestCommit);
        g.insert("metric", *m_state.bestMetric);
        if (m_spec.metric.confirmSamples > 0)
            g.insert("confirm_samples", m_spec.metric.confirmSamples);  // the metric is the confirmation's value
        event(QStringLiteral("goals.goal_met"), g);
        say(m_spec.lanes > 1 ? QStringLiteral("Meta atingida na iteração %1 da faixa %2: %3.").arg(l.iteration).arg(k + 1).arg(fmtMetric(m_state.bestMetric))
                             : QStringLiteral("Meta atingida na iteração %1: %2.").arg(l.iteration).arg(fmtMetric(m_state.bestMetric)));
        if (m_spec.stopOnGoal) {
            if (m_stopRequested) {
                // A candidate proposed while stopping met the goal: the run ends as goal_met, not stopped.
                m_stopStatus = QStringLiteral("goal_met");
                m_stopReason = QStringLiteral("meta atingida");
            } else {
                // The other lanes' work in progress is cancelled and recorded as stopped (ADR-0012).
                beginShutdown(QStringLiteral("goal_met"), QStringLiteral("meta atingida"));
                return;
            }
        }
    }
    if (m_stopRequested) {
        finishIfIdle();
        return;
    }
    if (m_spec.monitorEveryIterations > 0
        && m_state.attempts % (m_spec.monitorEveryIterations * qMax(1, m_spec.lanes)) == 0)
        triggerMonitor(QStringLiteral("iterações"));
    if (m_spec.maxIterations > 0 && l.iteration >= m_spec.maxIterations) {
        startAttempt(k);  // marks the lane as capped and ends the run once every lane has used its budget
        return;
    }
    int delay = m_spec.pauseS;
    if (l.consecutiveFailures > 0) {
        const int idx = qMin(l.consecutiveFailures - 1, int(m_spec.backoffS.size()) - 1);
        delay = qMax(delay, m_spec.backoffS.value(idx));
    }
    scheduleLane(k, delay, l.consecutiveFailures > 0
                               ? QStringLiteral("%1 tentativa(s) seguidas sem candidato válido").arg(l.consecutiveFailures)
                               : QString());
}

// ---------------------------------------------------------------------------------------------
// proposals (ADR-0012): one at a time, in arrival order; best only advances by compare-and-swap

void GoalEngine::queueProposal(int k)
{
    if (!m_proposals.contains(k))
        m_proposals.append(k);
    pumpProposals();
}

void GoalEngine::pumpProposals()
{
    if (m_finished || m_proposing >= 0)
        return;
    while (!m_proposals.isEmpty()) {
        const int k = m_proposals.takeFirst();
        if (!m_lanes[k].active)
            continue;
        m_proposing = k;
        propose(k);
        return;
    }
}

void GoalEngine::releaseProposal(int k)
{
    if (m_proposing != k)
        return;
    m_proposing = -1;
    QTimer::singleShot(0, this, &GoalEngine::pumpProposals);
}

void GoalEngine::propose(int k)
{
    Lane &l = m_lanes[k];
    const QString best = m_state.bestCommit;
    const bool paired = m_spec.metric.paired;
    // best moved while the lane worked: first replay the candidate's change onto the new best and measure the
    // combination (only for a candidate that improved on its own base; never while stopping).
    const bool stale = l.base != best && l.rebasedBase != best;
    if (stale && !m_stopRequested && !m_rebaseUnavailable && !l.rebaseConflict && l.rebases < kMaxRebases
        && l.metric && improvesOn(*l.metric, l.baseRef, l.baseMetric)) {
        rebaseCandidate(k);
        return;
    }

    // What was measured: the candidate as built by the lane and, if any, its combination with a newer best.
    // A tree that sits on the current best is kept as is; one that does not is kept as a new commit on top of the
    // current best with the same (measured) tree ("replaced"). The better of the two wins.
    struct Option {
        QString commit;
        QString base;                    // the commit it was built on (and, paired, measured against)
        std::optional<double> metric;
        std::optional<double> baseRef;   // paired: the base on the option's seeds
        QVector<quint64> seeds;
        bool verified = false;
        QString onBest;                  // how it enters best when its base is the current best
    };
    const Option options[] = {
        { l.commit, l.base, l.metric, l.baseRef, l.seeds, l.verified, QStringLiteral("direct") },
        { l.rebasedCommit, l.rebasedBase, l.rebasedMetric, l.rebasedBaseRef, l.rebasedSeeds, l.rebasedVerified,
          QStringLiteral("rebased") },
    };
    auto eligible = [&](const Option &o) {
        return !o.commit.isEmpty() && o.metric && (o.verified || !m_spec.verify)
               && (!paired || improvesOn(*o.metric, o.baseRef, std::nullopt));
    };

    // goal.metric.paired (ADR-0013): an option whose base is no longer the best is compared with the current best
    // measured on the option's own seeds. The proposal stays with this lane meanwhile, so best cannot move.
    bool stopPending = false;  // an option still needs a reference, and a stop prevents measuring it
    QString referenceError;
    if (paired) {
        for (const Option &o : options) {
            if (!eligible(o) || o.base == best)
                continue;
            const auto it = l.bestRefs.constFind(o.commit);
            if (it != l.bestRefs.cend() && it->best == best) {
                if (!it->value)
                    referenceError = it->error;
                continue;
            }
            if (m_stopRequested) {
                stopPending = true;
                continue;
            }
            measureBestReference(k, o.commit, o.seeds, *o.metric);
            return;
        }
    }

    struct Pick {
        QString commit;
        std::optional<double> metric;
        std::optional<double> reference;  // paired: the current best on the option's seeds
        double gain = 0;                  // paired: by how much it beats that reference; otherwise its own value
        bool verified = false;
        QString via;
    };
    std::optional<Pick> pick;
    for (const Option &o : options) {
        if (!eligible(o))
            continue;
        std::optional<double> reference;
        if (paired) {
            if (o.base == best) {
                reference = o.baseRef;
            } else {
                const auto it = l.bestRefs.constFind(o.commit);
                if (it != l.bestRefs.cend() && it->best == best)
                    reference = it->value;
            }
            if (!reference || !beats(*o.metric, *reference))
                continue;
        } else if (!improves(*o.metric)) {
            continue;
        }
        const double value = paired ? *o.metric - *reference : *o.metric;
        const double gain = m_spec.metric.direction == Direction::Minimize ? -value : value;
        const QString via = o.base == best ? o.onBest : QStringLiteral("replaced");
        if (pick && !(gain > pick->gain)
            && !(gain == pick->gain && pick->via == QLatin1String("replaced") && via != QLatin1String("replaced")))
            continue;
        pick = Pick{ o.commit, o.metric, reference, gain, o.verified, via };
    }
    // goal.metric.confirm_samples: a candidate that meets the target is measured again with fresh runs before it is
    // kept; the proposal stays with this lane meanwhile, so best cannot move.
    if (pick && m_spec.metric.confirmSamples > 0 && hitsTarget(*pick->metric) && !l.confirmed.contains(pick->commit)) {
        const bool rebased = pick->commit == l.rebasedCommit;
        confirmCandidate(k, pick->commit, rebased ? l.rebasedBase : l.base, *pick->metric);
        return;
    }
    if (pick) {
        // Paired: the improvement was decided on common seeds; what is stored is the confirmation's fresh value, if any.
        const auto confirmedValue = l.confirmedValues.constFind(pick->commit);
        const std::optional<double> stored = confirmedValue != l.confirmedValues.cend()
                ? std::optional<double>(*confirmedValue) : pick->metric;
        keepCandidate(k, pick->commit, stored, pick->verified, pick->via, pick->reference);
        return;
    }
    if (stopPending) {
        failProposal(k, QStringLiteral("stopped"), QStringLiteral("parada pedida antes da medição pareada com o melhor atual"));
        return;
    }
    if (!referenceError.isEmpty()) {
        failProposal(k, QStringLiteral("metric_failed"),
                     QStringLiteral("medição pareada do melhor atual indisponível: %1").arg(referenceError));
        return;
    }
    if (l.unconfirmed)
        discardCandidate(k, QStringLiteral("unconfirmed"),
                         QStringLiteral("a medição de confirmação não sustentou a melhora"));
    else if (l.rebasedVerifyFailed)
        discardCandidate(k, QStringLiteral("verify_failed"), QStringLiteral("verificação falhou após combinar com o melhor"));
    else if (l.verifyFailed)
        discardCandidate(k, QStringLiteral("verify_failed"), QStringLiteral("verificação falhou e a combinação com o melhor não foi possível"));
    else if (l.rebaseConflict)
        discardCandidate(k, QStringLiteral("rebase_conflict"),
                         QStringLiteral("conflito ao combinar com o melhor atual, e sozinho não o supera"));
    else if (!paired)
        discardCandidate(k, QStringLiteral("not_better"), QStringLiteral("não superou o melhor"));
    else {
        // Paired: say what the candidate lost to, on its own seeds (its base, or the best it was compared with).
        std::optional<double> reference = l.baseRef;
        QString lostTo = l.base == best ? QStringLiteral("o melhor") : QStringLiteral("o ponto de partida");
        const auto it = l.bestRefs.constFind(l.commit);
        if (l.base != best && it != l.bestRefs.cend() && it->best == best && it->value) {
            reference = it->value;
            lostTo = QStringLiteral("o melhor");
        }
        discardCandidate(k, QStringLiteral("not_better"),
                         reference ? QStringLiteral("não superou %1 nas mesmas entradas (%2 contra %3)")
                                             .arg(lostTo, fmtMetric(l.metric), fmtMetric(reference))
                                   : QStringLiteral("não superou o melhor nas mesmas entradas"),
                         reference);
    }
}

void GoalEngine::measureBestReference(int k, const QString &commit, const QVector<quint64> &seeds, double candidateMetric)
{
    Lane &l = m_lanes[k];
    const QString best = m_state.bestCommit;
    const Alive alive = laneAlive(k);
    ++l.bestReferences;
    measureReference(k, best, commit, candidateMetric, seeds, QStringLiteral("best"),
                     QStringLiteral("-best%1").arg(l.bestReferences), alive,
                     [this, k, alive, commit, best](std::optional<double> value, const QString &err) {
        if (!alive())
            return;
        // Cancelled by a stop: nothing is known, and propose() ends the attempt as stopped.
        if (value || !m_stopRequested)
            m_lanes[k].bestRefs.insert(commit, Lane::BestRef{ best, value, err });
        propose(k);
    });
}

void GoalEngine::failProposal(int k, const QString &kind, const QString &reason)
{
    Lane &l = m_lanes[k];
    l.failed = true;
    l.failKind = kind;
    l.failReason = reason;
    finishAttempt(k, Outcome::Failed);
}

void GoalEngine::confirmCandidate(int k, const QString &commit, const QString &baseCommit, double measured)
{
    Lane &l = m_lanes[k];
    l.confirmed.insert(commit);
    const Alive alive = laneAlive(k);
    say(QStringLiteral("  faixa %1: %2 atinge a meta; confirmando com %3 medição(ões) nova(s).")
            .arg(k + 1).arg(fmtMetric(measured)).arg(m_spec.metric.confirmSamples));
    auto settle = [this, k, alive, commit, measured](std::optional<double> fresh, const QString &err) {
        if (!alive())
            return;
        Lane &lc = m_lanes[k];
        if (!fresh && m_stopRequested) {
            // A stop cancelled the confirmation: nothing is known about the candidate's real score.
            failProposal(k, QStringLiteral("stopped"), QStringLiteral("parada pedida durante a confirmação da meta"));
            return;
        }
        const bool confirmed = fresh && hitsTarget(*fresh);
        QJsonObject p;
        p.insert("iteration", lc.iteration);
        p.insert("lane", k + 1);
        p.insert("commit", commit);
        p.insert("metric", measured);
        if (fresh)
            p.insert("confirm_metric", *fresh);
        else
            p.insert("error", oneLine(err, 300));
        p.insert("samples", m_spec.metric.confirmSamples);
        p.insert("confirmed", confirmed);
        event(QStringLiteral("goals.goal_confirmation"), p);
        say(confirmed ? QStringLiteral("  faixa %1: meta confirmada (%2).").arg(k + 1).arg(fmtMetric(fresh))
                      : QStringLiteral("  faixa %1: meta NÃO confirmada: %2 na medição nova (antes %3).")
                            .arg(k + 1).arg(fresh ? fmtMetric(fresh) : oneLine(err, 160), fmtMetric(measured)));
        // The fresh value replaces the first one: a measurement picked because it met the target is biased in the
        // candidate's favour, and later candidates must beat what this one really scores. Paired (ADR-0013): the
        // improvement was already decided on common seeds, so the fresh value is only what is stored.
        const bool paired = m_spec.metric.paired;
        if (paired && fresh) {
            lc.confirmedValues.insert(commit, *fresh);
        } else if (commit == lc.rebasedCommit) {
            lc.rebasedMetric = fresh;
        } else {
            lc.metric = fresh;
        }
        if (!fresh || (!paired && !improves(*fresh)))
            lc.unconfirmed = true;
        propose(k);
    };
    resetLane(k, commit, [this, k, alive, commit, baseCommit, settle](bool ok, const QString &err) {
        if (!alive())
            return;
        if (!ok) {
            settle(std::nullopt, err);
            return;
        }
        Lane &lm = m_lanes[k];
        lm.measureTag = QStringLiteral("-confirm");
        measureSamples(k, lm.dir, lm.cwd, baseCommit, commit, drawSeeds(m_spec.metric.confirmSamples), alive, settle);
    });
}

void GoalEngine::rebaseCandidate(int k)
{
    Lane &l = m_lanes[k];
    ++l.rebases;
    const QString onto = m_state.bestCommit;
    const Alive alive = laneAlive(k);
    // Three-way merge on git objects only (base of the attempt → candidate, replayed onto the current best): nothing
    // in a worktree written by agents is involved.
    git::run(this, m_state.repoRoot,
             { QStringLiteral("merge-tree"), QStringLiteral("--write-tree"), QStringLiteral("--merge-base=") + l.base,
               onto, l.commit },
             [this, k, alive, onto](const ProcessResult &rm) {
        if (!alive())
            return;
        if (m_stopRequested) {
            propose(k);  // while stopping, only what is already measured is proposed
            return;
        }
        Lane &l = m_lanes[k];
        const QString tree = QString::fromUtf8(rm.output).section(QLatin1Char('\n'), 0, 0).trimmed();
        if (rm.started && rm.exitCode == 1) {
            l.rebaseConflict = true;
            say(QStringLiteral("  faixa %1: o melhor avançou e o candidato conflita com ele; vale a medição do candidato sozinho.").arg(k + 1));
            propose(k);
            return;
        }
        if (!rm.ok() || !isObjectId(tree)) {
            if (rm.started && rm.exitCode == 129) {
                m_rebaseUnavailable = true;
                say(QStringLiteral("Aviso: este git não combina candidatos (merge-tree --merge-base exige git ≥ 2.40); "
                                   "candidatos de um melhor antigo valem pela própria medição."));
            } else {
                l.rebases = kMaxRebases;
                say(QStringLiteral("  faixa %1: não foi possível combinar com o melhor (%2).")
                        .arg(k + 1).arg(oneLine(QString::fromUtf8(rm.output), 160)));
            }
            propose(k);
            return;
        }
        git::run(this, m_state.repoRoot, { QStringLiteral("rev-parse"), onto + QStringLiteral("^{tree}") },
                 [this, k, alive, onto, tree](const ProcessResult &rt) {
            if (!alive())
                return;
            if (m_stopRequested) {
                propose(k);
                return;
            }
            Lane &l = m_lanes[k];
            if (rt.ok() && QString::fromUtf8(rt.output).trimmed() == tree) {
                l.rebases = kMaxRebases;  // the change is already in best: nothing new to measure
                propose(k);
                return;
            }
            const QString msg = QStringLiteral("goal(%1): iteração %2, faixa %3 (combinada com o melhor %4)\n\n%5")
                    .arg(m_spec.name).arg(l.iteration).arg(k + 1).arg(onto.left(12), l.summary);
            git::run(this, m_state.repoRoot, git::commitTreeArgs(tree, onto, msg),
                     [this, k, alive, onto](const ProcessResult &rc) {
                if (!alive())
                    return;
                if (m_stopRequested) {
                    propose(k);
                    return;
                }
                Lane &l = m_lanes[k];
                const QString combined = QString::fromUtf8(rc.output).section(QLatin1Char('\n'), 0, 0).trimmed();
                if (!rc.ok() || !isObjectId(combined)) {
                    l.rebases = kMaxRebases;
                    say(QStringLiteral("  faixa %1: não foi possível gravar a combinação (%2).")
                            .arg(k + 1).arg(oneLine(QString::fromUtf8(rc.output), 160)));
                    propose(k);
                    return;
                }
                QJsonObject p;
                p.insert("iteration", l.iteration);
                p.insert("lane", k + 1);
                p.insert("commit", combined);
                p.insert("candidate_commit", l.commit);
                p.insert("onto", onto);
                p.insert("rebases", l.rebases);
                event(QStringLiteral("goals.candidate_rebased"), p);
                say(QStringLiteral("  faixa %1: o melhor avançou; candidato combinado com %2, medindo de novo.")
                        .arg(k + 1).arg(onto.left(12)));
                // Other lanes may propose while this one measures the combination.
                releaseProposal(k);
                l.measureTag = QStringLiteral("-rebase%1").arg(l.rebases);
                const QVector<quint64> seeds = drawSeeds(m_spec.metric.samples);
                auto requeue = [this, k, combined, onto, seeds](std::optional<double> metric, std::optional<double> ref,
                                                                bool verified, bool verifyFailed) {
                    Lane &lr = m_lanes[k];
                    if (!metric) {
                        // Not measured (failure or stop): no more replays, and an earlier measured combination, if
                        // any, stays the one to compare.
                        lr.rebases = kMaxRebases;
                    } else {
                        lr.rebasedCommit = combined;
                        lr.rebasedBase = onto;
                        lr.rebasedMetric = metric;
                        lr.rebasedSeeds = seeds;
                        lr.rebasedBaseRef = ref;
                        lr.rebasedVerified = verified;
                        lr.rebasedVerifyFailed = verifyFailed;
                    }
                    queueProposal(k);
                };
                resetLane(k, combined, [this, k, alive, combined, onto, seeds, requeue](bool ok, const QString &err) {
                    if (!alive())
                        return;
                    if (!ok || m_stopRequested) {
                        if (!ok)
                            say(QStringLiteral("  faixa %1: não foi possível preparar a combinação (%2).").arg(k + 1).arg(oneLine(err, 160)));
                        requeue(std::nullopt, std::nullopt, false, false);
                        return;
                    }
                    const Lane &lm = m_lanes[k];
                    measureSamples(k, lm.dir, lm.cwd, onto, combined, seeds, alive,
                                   [this, k, alive, combined, onto, seeds, requeue](std::optional<double> metric, const QString &merr) {
                        if (!alive())
                            return;
                        if (!metric) {
                            say(QStringLiteral("  faixa %1: medição da combinação falhou: %2").arg(k + 1).arg(oneLine(merr, 160)));
                            requeue(std::nullopt, std::nullopt, false, false);
                            return;
                        }
                        say(QStringLiteral("  faixa %1: métrica da combinação %2.").arg(k + 1).arg(fmtMetric(metric)));
                        auto verifyStep = [this, k, alive, requeue, metric](std::optional<double> ref) {
                            if (!m_spec.verify || !improvesOn(*metric, ref, m_state.bestMetric)) {
                                requeue(metric, ref, false, false);
                                return;
                            }
                            if (m_stopRequested) {
                                requeue(std::nullopt, std::nullopt, false, false);  // unverified: not proposed while stopping
                                return;
                            }
                            verifyCandidate(k, alive, [this, requeue, metric, ref](bool ok, const QString &) {
                                // A verification cancelled by a stop is not a failed verification.
                                if (!ok && m_stopRequested)
                                    requeue(std::nullopt, std::nullopt, false, false);
                                else
                                    requeue(metric, ref, ok, !ok);
                            });
                        };
                        if (!m_spec.metric.paired) {
                            verifyStep(std::nullopt);
                            return;
                        }
                        if (m_stopRequested) {
                            requeue(std::nullopt, std::nullopt, false, false);  // not compared: not proposed while stopping
                            return;
                        }
                        // goal.metric.paired (ADR-0013): the best the change was replayed onto, on the combination's seeds.
                        measureReference(k, onto, combined, *metric, seeds, QStringLiteral("base"),
                                         m_lanes[k].measureTag + QStringLiteral("-ref"), alive,
                                         [this, k, alive, combined, requeue, verifyStep](std::optional<double> ref, const QString &) {
                            if (!alive())
                                return;
                            if (!ref) {
                                requeue(std::nullopt, std::nullopt, false, false);
                                return;
                            }
                            resetLane(k, combined, [this, k, alive, requeue, verifyStep, ref](bool ok, const QString &e) {
                                if (!alive())
                                    return;
                                if (!ok) {
                                    say(QStringLiteral("  faixa %1: não foi possível voltar à combinação (%2).").arg(k + 1).arg(oneLine(e, 160)));
                                    requeue(std::nullopt, std::nullopt, false, false);
                                    return;
                                }
                                verifyStep(ref);
                            });
                        });
                    });
                });
            });
        });
    });
}

void GoalEngine::keepCandidate(int k, const QString &commit, const std::optional<double> &metric, bool verified,
                               const QString &via, const std::optional<double> &reference)
{
    const QString oldBest = m_state.bestCommit;
    const Alive alive = laneAlive(k);
    auto cas = [this, k, alive, oldBest, metric, verified, via, reference](const QString &newCommit) {
        m_state.pendingRef = {{"previous_commit", oldBest}, {"commit", newCommit}, {"lane", k + 1},
                              {"iteration", m_lanes[k].iteration}, {"metric", *metric}, {"via", via},
                              {"summary", m_lanes[k].summary}, {"verified", verified || !m_spec.verify}};
        persist();
        if (m_storageFailed)
            return;
        // Advance best by CAS: only if nobody moved it since this proposal was decided.
        git::run(this, m_state.repoRoot, { QStringLiteral("update-ref"), m_state.bestRef, newCommit, oldBest },
                 [this, k, alive, oldBest, newCommit, metric, verified, via, reference](const ProcessResult &r) {
            if (!alive())
                return;
            Lane &l = m_lanes[k];
            m_state.pendingRef = {};
            if (!r.ok()) {
                say(QStringLiteral("  faixa %1: CAS do melhor falhou (%2); candidato descartado.")
                        .arg(k + 1).arg(oneLine(QString::fromUtf8(r.output), 160)));
                failProposal(k, QStringLiteral("cas_conflict"), QStringLiteral("conflito ao avançar o melhor (CAS)"));
                return;
            }
            const std::optional<double> previous = m_state.bestMetric;
            m_state.bestCommit = newCommit;
            m_state.bestMetric = metric;
            m_state.bestVerified = verified || !m_spec.verify;
            m_state.bestIteration = l.iteration;
            m_state.bestLane = k;
            m_state.bestSummary = l.summary;
            ++m_state.kept;
            QString how;
            if (via == QLatin1String("rebased"))
                how = QStringLiteral("combinada com o melhor");
            else if (via == QLatin1String("replaced"))
                how = QStringLiteral("substituiu o melhor");
            if (reference) {
                // Paired (ADR-0013): values of different measurements are not comparable; say what it beat.
                const QString vs = QStringLiteral("melhor nas mesmas entradas: %1").arg(fmtMetric(reference));
                how = how.isEmpty() ? vs : how + QStringLiteral("; ") + vs;
            }
            if (l.repairs > 0) {
                const QString fixed = QStringLiteral("consertada após a verificação");
                how = how.isEmpty() ? fixed : fixed + QStringLiteral("; ") + how;
            }
            recordHistory(l, QStringLiteral("kept"), how, newCommit, metric);
            QJsonObject p;
            p.insert("iteration", l.iteration);
            p.insert("lane", k + 1);
            p.insert("commit", newCommit);
            p.insert("previous_commit", oldBest);
            p.insert("base_commit", l.base);
            p.insert("via", via);
            p.insert("metric", *metric);
            if (previous)
                p.insert("previous_metric", *previous);
            if (reference)
                p.insert("reference_metric", *reference);
            p.insert("agents", QJsonArray::fromStringList(l.agentsUsed));
            if (l.repairs > 0)
                p.insert("repairs", l.repairs);
            event(QStringLiteral("goals.candidate_kept"), p);
            say(QStringLiteral("  faixa %1: MANTIDA — %2 → %3 (%4)%5.")
                    .arg(k + 1).arg(fmtMetric(previous), fmtMetric(metric), l.agentsUsed.join(QStringLiteral(", ")),
                                    how.isEmpty() ? QString() : QStringLiteral(" [%1]").arg(how)));
            finishAttempt(k, Outcome::Kept);
        });
    };
    if (via != QLatin1String("replaced")) {
        cas(commit);
        return;
    }
    // The measured tree, as a new commit on top of the current best: best stays a linear chain of measured commits.
    const Lane &l = m_lanes[k];
    const QString msg = QStringLiteral("goal(%1): iteração %2, faixa %3 (substitui o melhor %4)\n\n%5")
            .arg(m_spec.name).arg(l.iteration).arg(k + 1).arg(oldBest.left(12), l.summary);
    git::run(this, m_state.repoRoot, git::commitTreeArgs(commit + QStringLiteral("^{tree}"), oldBest, msg),
             [this, k, alive, cas](const ProcessResult &rc) {
        if (!alive())
            return;
        const QString replaced = QString::fromUtf8(rc.output).section(QLatin1Char('\n'), 0, 0).trimmed();
        if (!rc.ok() || !isObjectId(replaced)) {
            failProposal(k, QStringLiteral("git_failed"),
                         QStringLiteral("commit sobre o melhor falhou: %1").arg(oneLine(QString::fromUtf8(rc.output), 200)));
            return;
        }
        cas(replaced);
    });
}

void GoalEngine::discardCandidate(int k, const QString &kind, const QString &reason, const std::optional<double> &reference)
{
    const Lane &l = m_lanes[k];
    ++m_state.discarded;
    QJsonObject p;
    p.insert("iteration", l.iteration);
    p.insert("lane", k + 1);
    p.insert("commit", l.commit);
    if (l.metric)
        p.insert("metric", *l.metric);
    if (!l.rebasedCommit.isEmpty()) {
        p.insert("rebased_commit", l.rebasedCommit);
        if (l.rebasedMetric)
            p.insert("rebased_metric", *l.rebasedMetric);
    }
    if (reference)
        p.insert("reference_metric", *reference);
    p.insert("reason", reason);
    p.insert("kind", kind);
    event(QStringLiteral("goals.candidate_discarded"), p);
    recordHistory(l, QStringLiteral("discarded"), reason, l.commit, l.metric);
    say(QStringLiteral("  faixa %1: descartada — %2 (%3).").arg(k + 1).arg(reason, fmtMetric(l.metric)));
    finishAttempt(k, Outcome::Discarded);
}

// ---------------------------------------------------------------------------------------------
// measurement

void GoalEngine::measure(int k, const QString &laneDir, const QString &cwd, const QString &baseCommit,
                         const QString &candidateCommit, Alive alive, MetricDone done)
{
    measureSamples(k, laneDir, cwd, baseCommit, candidateCommit, drawSeeds(m_spec.metric.samples), alive, done);
}

void GoalEngine::measureSamples(int k, const QString &laneDir, const QString &cwd, const QString &baseCommit,
                                const QString &candidateCommit, const QVector<quint64> &seeds, Alive alive, MetricDone done)
{
    const int samples = int(seeds.size());
    if (samples <= 1 || !m_spec.metric.judgeRole.isEmpty()) {
        measureOnce(k, laneDir, cwd, baseCommit, candidateCommit, 0, seeds.value(0), alive, done);
        return;
    }
    // Noisy metrics (timings on a shared host) kept lucky single samples in the benchmarks (2026-12-18);
    // goal.metric.samples runs the command several times and aggregates (median by default).
    auto values = std::make_shared<QVector<double>>();
    auto step = std::make_shared<std::function<void()>>();
    *step = [this, k, laneDir, cwd, baseCommit, candidateCommit, seeds, samples, values, step, alive, done]() {
        const int sample = int(values->size());
        measureOnce(k, laneDir, cwd, baseCommit, candidateCommit, sample, seeds.at(sample), alive,
                    [this, samples, values, step, alive, done](std::optional<double> v, const QString &err) {
            if (!alive()) {
                *step = nullptr;  // break the self-reference
                return;
            }
            if (!v) {
                *step = nullptr;
                done(std::nullopt, err);
                return;
            }
            values->append(*v);
            if (values->size() < samples) {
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

void GoalEngine::measureOnce(int k, const QString &laneDir, const QString &cwd, const QString &baseCommit,
                             const QString &candidateCommit, int sample, quint64 seed, Alive alive, MetricDone done)
{
    if (!m_spec.metric.judgeRole.isEmpty()) {
        // The judge sees the candidate's own change: from the best its attempt started from (or the best it was
        // replayed onto), not from a best that moved since.
        git::run(this, laneDir, { QStringLiteral("diff"), QStringLiteral("--stat"), QStringLiteral("-p"), baseCommit, candidateCommit },
                 [this, k, laneDir, alive, done](const ProcessResult &r) {
            if (!alive())
                return;
            const QString diff = QString::fromUtf8(r.output);
            judge(k, laneDir, diff, 0, {}, alive, done);
        });
        return;
    }
    const QString tag = (k >= 0 && k < m_lanes.size()) ? m_lanes[k].measureTag : QString();
    const QString log = laneLog(k, sample > 0 ? QStringLiteral("metric%1-%2").arg(tag).arg(sample + 1)
                                              : QStringLiteral("metric") + tag);
    // Metrics with random inputs derive them from the seed, so a reference can be measured on the same inputs
    // (goal.metric.paired, ADR-0013). The seed goes only to the command's standard input, a pipe the metric drains before
    // any code under test runs: an environment variable stays readable in /proc/<pid>/environ of the processes that
    // inherit it, the code under test included.
    runMeasured(k, m_spec.metric.command, cwd, m_spec.metric.timeoutS * 1000, commandEnv(k), log, alive,
                [this, alive, done](const ProcessResult &r) {
        if (!alive())
            return;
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
    }, QByteArray::number(seed) + '\n');
}

void GoalEngine::scrubProtected(int k, std::function<void(bool, QString)> done)
{
    // The commit being measured is the lane's HEAD: resetLane or commitLane put it there, and HEAD lives in the
    // repository metadata, which no sandboxed process can write (checkLaneGitLink restores the link to it).
    checkLaneGitLink(k);
    if (m_spec.protectedPaths.isEmpty()) {  // never a clean without pathspec: it would take the build caches
        done(true, QString());
        return;
    }
    const QString dir = m_runDir + QStringLiteral("/lanes/%1").arg(k + 1);
    auto failed = [](const QString &what, const ProcessResult &r) {
        return QStringLiteral("git %1: %2 — %3").arg(what, r.describe(), oneLine(QString::fromUtf8(r.output), 200));
    };
    // -x: ignored files too (a bytecode cache next to a protected source); -ff: also a nested repository.
    const QStringList cleanArgs = QStringList{ QStringLiteral("clean"), QStringLiteral("-q"), QStringLiteral("-ffdx"),
                                               QStringLiteral("--") } + m_spec.protectedPaths;
    git::run(this, dir, cleanArgs, [this, k, dir, failed, done](const ProcessResult &rc) {
        if (!rc.ok()) {
            done(false, failed(QStringLiteral("clean"), rc));
            return;
        }
        const QStringList diffArgs = QStringList{ QStringLiteral("diff"), QStringLiteral("--name-only"), QStringLiteral("-z"),
                                                  QStringLiteral("--no-renames"), QStringLiteral("HEAD"), QStringLiteral("--") }
                + m_spec.protectedPaths;
        git::run(this, dir, diffArgs, [this, k, dir, failed, done](const ProcessResult &rd) {
            if (!rd.ok()) {
                done(false, failed(QStringLiteral("diff"), rd));
                return;
            }
            // Tracked files changed after the commit: by code that an earlier metric or verification run executed
            // (the agent's own changes were already undone before the commit, in commitLane).
            const QStringList changed = git::splitZ(rd.output);
            if (changed.isEmpty()) {
                done(true, QString());
                return;
            }
            git::run(this, dir, QStringList{ QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("HEAD"),
                                             QStringLiteral("--") } + changed,
                     [this, k, changed, failed, done](const ProcessResult &ro) {
                if (!ro.ok()) {
                    done(false, failed(QStringLiteral("checkout"), ro));
                    return;
                }
                if (!m_finished) {
                    QJsonObject p;
                    p.insert("iteration", laneIteration(k));
                    p.insert("lane", k + 1);
                    p.insert("paths", QJsonArray::fromStringList(changed));
                    p.insert("stage", QStringLiteral("measurement"));
                    event(QStringLiteral("goals.protected_reverted"), p);
                    say(QStringLiteral("  faixa %1: caminhos protegidos alterados durante a medição foram restaurados (%2).")
                            .arg(k + 1).arg(oneLine(changed.join(QStringLiteral(", ")), 160)));
                }
                done(true, QString());
            });
        });
    });
}

void GoalEngine::runMeasured(int k, const QString &command, const QString &cwd, int timeoutMs,
                             const QProcessEnvironment &env, const QString &logPath, Alive alive,
                             std::function<void(const ProcessResult &)> done, const QByteArray &stdinData)
{
    // A stop requested while the protected paths are scrubbed cancels the command as if it had already started;
    // one started while stopping (a goal confirmation that is still proposed) runs as before.
    const bool stopping = m_stopRequested;
    scrubProtected(k, [this, command, cwd, timeoutMs, env, logPath, alive, stopping, done, stdinData](bool ok,
                                                                                                     const QString &err) {
        if (!alive())
            return;
        ProcessResult r;
        if (!ok) {
            r.error = QStringLiteral("não foi possível limpar os caminhos protegidos (%1)").arg(err);
            done(r);
            return;
        }
        if (m_stopRequested && !stopping) {
            r.started = true;
            r.cancelled = true;
            done(r);
            return;
        }
        track(shell(command, cwd, timeoutMs, env, logPath, done, stdinData));
    });
}

void GoalEngine::judge(int k, const QString &laneDir, const QString &diff, int attempt, QSet<QString> tried,
                       Alive alive, MetricDone done)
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
            : QStringLiteral("\n## Mudanças do candidato (diff contra o melhor do qual ele partiu)\n```diff\n%1\n```\n").arg(tail(diff, 30000));
    prompt += QStringLiteral(
            "\n## Regras\n- Não altere arquivos.\n- Responda SOMENTE com um bloco JSON: "
            "{\"score\": <número; quanto %1, melhor>, \"reason\": \"<uma frase>\"}\n")
            .arg(m_spec.metric.direction == Direction::Minimize ? QStringLiteral("menor") : QStringLiteral("maior"));
    if (slot->turnsInSession() >= m_spec.sessionMaxTurns)
        slot->renewSession();
    slot->runTurn(prompt, m_spec.metric.timeoutS * 1000,
                  [this, k, laneDir, diff, attempt, tried, profile, alive, done](const TurnResult &r) {
        if (!alive())
            return;
        QJsonObject where;
        where.insert("iteration", laneIteration(k));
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
            judge(k, laneDir, diff, attempt + 1, tried, alive, done);
            return;
        }
        done(std::nullopt, r.ok() ? QStringLiteral("o juiz não devolveu {\"score\": n}") : r.error);
    });
}

void GoalEngine::measureReference(int k, const QString &reference, const QString &candidate, double candidateMetric,
                                  const QVector<quint64> &seeds, const QString &against, const QString &tag, Alive alive,
                                  MetricDone done)
{
    // goal.metric.paired (ADR-0013): the reference runs the same metric on the candidate's seeds, in the same order, so
    // what both programs are measured on is the same; only the difference between them is left to the noise.
    auto report = [this, k, reference, candidate, candidateMetric, seeds, against, done](std::optional<double> value,
                                                                                         const QString &err) {
        QJsonObject p;
        p.insert("iteration", laneIteration(k));
        p.insert("lane", k + 1);
        p.insert("commit", candidate);
        p.insert("metric", candidateMetric);
        p.insert("reference_commit", reference);
        if (value)
            p.insert("reference_metric", *value);
        else
            p.insert("error", oneLine(err, 300));
        p.insert("against", against);
        p.insert("seeds_digest", seedsDigest(seeds));
        p.insert("samples", int(seeds.size()));
        event(QStringLiteral("goals.reference_measured"), p);
        const QString what = against == QLatin1String("best") ? QStringLiteral("melhor atual") : QStringLiteral("ponto de partida");
        say(value ? QStringLiteral("  faixa %1: %2 %3 nas mesmas entradas: %4 (candidato %5).")
                            .arg(k + 1).arg(what, reference.left(12), fmtMetric(value), fmtMetric(candidateMetric))
                  : QStringLiteral("  faixa %1: a medição do %2 %3 nas mesmas entradas falhou: %4")
                            .arg(k + 1).arg(what, reference.left(12), oneLine(err, 160)));
        done(value, err);
    };
    resetLane(k, reference, [this, k, reference, seeds, tag, alive, report](bool ok, const QString &err) {
        if (!alive())
            return;
        if (!ok) {
            report(std::nullopt, err);
            return;
        }
        Lane &l = m_lanes[k];
        const QString previousTag = l.measureTag;
        l.measureTag = tag;
        measureSamples(k, l.dir, l.cwd, reference, reference, seeds, alive,
                       [this, k, previousTag, alive, report](std::optional<double> value, const QString &merr) {
            if (!alive())
                return;
            m_lanes[k].measureTag = previousTag;
            report(value, merr);
        });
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
        start = (qMax(lane, 0) + laneIteration(lane)) % n;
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

AgentSlot *GoalEngine::obtainSlot(const QString &key, const QString &profile, const QString &cwd, bool readOnly)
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
        auto policy = agentSandbox(prof, cwd);
        if (readOnly) {
            policy.writable.removeAll(cwd);
            policy.guarded << cwd;
        }
        slot = new AgentSlot(prof, cwd, m_runDir + QStringLiteral("/logs/agents/%1.log").arg(logName),
                             m_spec.allowPermissions, policy, this);
        slot->setMaxToolCalls(m_spec.maxToolCalls);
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
    const auto prof = m_spec.agents.value(profile);
    const auto usage = runs::turnUsage(r.usage, prof.agent, r.model.isEmpty() ? prof.model : r.model,
                                       r.durationMs, where.contains("repair") || h.consecutiveFailures > 0
                                           || (m_opts.resume && m_state.attempts == m_attemptsOnResume));
    runs::accumulate(m_state.usage, usage);
    const int lane = where.value("lane").toInt() - 1;
    if (m_spec.adaptive && lane >= 0 && lane < m_lanes.size()) {
        auto &all = m_lanes[lane].contributions;
        auto entry = all.value(profile).toObject();
        entry.insert("turns", entry.value("turns").toInt() + 1);
        entry.insert("ms", entry.value("ms").toInteger() + r.durationMs);
        entry.insert("tokens", entry.value("tokens").toInteger() + usage.value("total_tokens").toInteger());
        entry.insert("failures", entry.value("failures").toInt() + int(!r.ok()));
        all.insert(profile, entry);
    }
    if (lane >= 0 && lane < m_state.lanes.size())
        runs::accumulate(m_state.lanes[lane].usage, usage);
    h.busyMs += r.durationMs;
    h.toolCalls += r.toolCalls;
    h.inputTokens += qint64(r.usage.value("inputTokens").toDouble());
    h.outputTokens += qint64(r.usage.value("outputTokens").toDouble());
    h.thoughtTokens += qint64(r.usage.value("thoughtTokens").toDouble());
    h.cachedReadTokens += qint64(r.usage.value("cachedReadTokens").toDouble());
    const int iteration = where.contains(QStringLiteral("iteration")) ? where.value("iteration").toInt() : m_state.iteration;
    {
        QJsonObject p = r.metrics();
        p.insert("iteration", iteration);
        for (auto it = where.begin(); it != where.end(); ++it)
            p.insert(it.key(), it.value());
        p.insert("profile", profile);
        p.insert("context", context);
        p.insert("result", QLatin1String(TurnResult::kindName(r.kind)));
        if (!r.ok())
            p.insert("error", oneLine(r.error, 300));
        p.insert("usage", usage);
        event(QStringLiteral("goals.turn_finished"), p);
        persist();
    }
    if (m_outcomeSink) {
        const AgentProfile prof = m_spec.agents.value(profile);
        m_outcomeSink(profile, prof.agent, prof.model, context, prof.effort,
                      r.ok(), false, false, 0, r.durationMs);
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
    p.insert("iteration", iteration);
    if (where.contains(QStringLiteral("lane")))
        p.insert("lane", where.value("lane"));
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
    if (m_spec.monitorAllowGraphPatch && obj->value("graph_patch").isObject())
        applyGraphPatch(profile, obj->value("graph_patch").toObject());
    persist();
}

void GoalEngine::applyGraphPatch(const QString &profile, const QJsonObject &patch)
{
    // ADR-0015: bounded, validated DAG mutations by the monitor. Never touches goal/metric/verify/protected/stop.
    GoalSpec candidate = m_spec;
    QJsonArray addedNodesJson;
    QJsonArray removedNodesJson;
    QJsonArray addedEdgesJson;
    QJsonObject roleAssignJson;

    const QJsonObject roleAssign = patch.value("role_assign").toObject();
    for (auto it = roleAssign.begin(); it != roleAssign.end(); ++it) {
        if (!candidate.roles.contains(it.key()))
            continue;
        const QString s = it.value().toString().trimmed();
        if (s == QLatin1String("rotate")) candidate.roles[it.key()].assign = AssignStrategy::Rotate;
        else if (s == QLatin1String("spread")) candidate.roles[it.key()].assign = AssignStrategy::Spread;
        else if (s == QLatin1String("failover")) candidate.roles[it.key()].assign = AssignStrategy::Failover;
        else continue;
        roleAssignJson.insert(it.key(), s);
    }

    QStringList removeIds;
    for (const QJsonValue &rv : patch.value("remove_nodes").toArray()) {
        if (rv.isString())
            removeIds << rv.toString().trimmed();
    }
    if (!removeIds.isEmpty()) {
        QVector<int> keepOldToNew(candidate.nodes.size(), -1);
        QVector<NodeSpec> kept;
        for (int i = 0; i < candidate.nodes.size(); ++i) {
            if (removeIds.contains(candidate.nodes[i].id)) {
                removedNodesJson.append(candidate.nodes[i].id);
                continue;
            }
            keepOldToNew[i] = kept.size();
            kept.append(candidate.nodes[i]);
        }
        QVector<QPair<int, int>> remapped;
        for (const auto &e : std::as_const(candidate.edges)) {
            if (keepOldToNew[e.first] >= 0 && keepOldToNew[e.second] >= 0)
                remapped.append({ keepOldToNew[e.first], keepOldToNew[e.second] });
        }
        candidate.nodes = kept;
        candidate.edges = remapped;
    }

    for (const QJsonValue &nv : patch.value("add_nodes").toArray()) {
        if (!nv.isObject())
            continue;
        const QJsonObject no = nv.toObject();
        NodeSpec n;
        n.id = no.value("id").toString().trimmed();
        const QString type = no.value("type").toString(QStringLiteral("agent"));
        if (type == QLatin1String("command")) {
            n.type = NodeType::Command;
            n.command = no.value("command").toString().trimmed();
            n.onFail = no.value("on_fail").toString() == QLatin1String("continue") ? OnFail::Continue : OnFail::Discard;
            if (n.command.isEmpty())
                continue;
        } else {
            n.type = NodeType::Agent;
            n.role = no.value("role").toString().trimmed();
            n.task = no.value("task").toString().trimmed();
            n.continueFrom = no.value("continue").toString().trimmed();
            n.access = no.value("access").toString(QStringLiteral("read")) == QLatin1String("write")
                    ? NodeAccess::Write : NodeAccess::Read;
            if (n.task.isEmpty())
                continue;
        }
        n.timeoutS = no.value("timeout_s").toInt(0);
        candidate.nodes.append(n);
        addedNodesJson.append(n.id);
    }

    for (const QJsonValue &ev : patch.value("add_edges").toArray()) {
        const QJsonArray e = ev.toArray();
        if (e.size() != 2 || !e[0].isString() || !e[1].isString())
            continue;
        const int a = candidate.nodeIndex(e[0].toString().trimmed());
        const int b = candidate.nodeIndex(e[1].toString().trimmed());
        if (a < 0 || b < 0)
            continue;
        candidate.edges.append({ a, b });
        addedEdgesJson.append(QJsonArray{ e[0].toString(), e[1].toString() });
    }

    if (addedNodesJson.isEmpty() && removedNodesJson.isEmpty() && addedEdgesJson.isEmpty() && roleAssignJson.isEmpty())
        return;

    QStringList errs;
    if (!validateGoalGraph(&candidate, &errs)) {
        say(QStringLiteral("Monitor propôs graph_patch inválido (ignorado): %1").arg(errs.join(QStringLiteral("; "))));
        return;
    }
    m_spec.roles = candidate.roles;
    m_spec.nodes = candidate.nodes;
    m_spec.edges = candidate.edges;
    m_spec.preds = candidate.preds;
    m_spec.topoOrder = candidate.topoOrder;
    QJsonObject gp;
    gp.insert("profile", profile);
    gp.insert("iteration", m_state.iteration);
    gp.insert("added_nodes", addedNodesJson);
    gp.insert("removed_nodes", removedNodesJson);
    gp.insert("added_edges", addedEdgesJson);
    gp.insert("role_assign", roleAssignJson);
    event(QStringLiteral("goals.graph_patched"), gp);
    say(QStringLiteral("Monitor ajustou o grafo (+%1 nós, -%2 nós, +%3 arestas).")
                .arg(addedNodesJson.size()).arg(removedNodesJson.size()).arg(addedEdgesJson.size()));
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
    if (m_spec.metric.paired)
        s += QStringLiteral("Medição pareada: a cada comparação, o candidato e o melhor são medidos nas mesmas entradas, "
                            "sorteadas de novo a cada medição. Valores de medições diferentes não são comparáveis entre si.\n");
    if (m_spec.lanes > 1 && m_state.bestLane >= 0)
        s += QStringLiteral("Melhor resultado até agora: %1 (iteração %2 da faixa %3).\n")
                .arg(fmtMetric(m_state.bestMetric)).arg(m_state.bestIteration).arg(m_state.bestLane + 1);
    else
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

QString GoalEngine::instructionsBlock(AgentSlot *slot, const QString &slotKey)
{
    QByteArray hash;
    const QString instructions = readInstructions(&hash);
    const bool includeInstructions = slot->sessionFresh() || m_slotInstrHash.value(slotKey) != hash;
    m_slotInstrHash.insert(slotKey, hash);
    if (includeInstructions)
        return QStringLiteral("## Instruções do programa\n%1\n\n").arg(instructions.trimmed());
    return QStringLiteral("## Instruções do programa\n(inalteradas; valem as enviadas no início desta conversa)\n\n");
}

QString GoalEngine::rulesBlock(int k, const NodeSpec &node) const
{
    const Lane &lane = m_lanes[k];
    QString s = QStringLiteral("## Regras\n- Trabalhe só no diretório atual: %1\n").arg(lane.cwd);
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

QString GoalEngine::agentPrompt(int k, int i, AgentSlot *slot, const QString &slotKey)
{
    const NodeSpec &node = m_spec.nodes[i];
    const Lane &lane = m_lanes[k];
    QString s = QStringLiteral("Você é um agente nativo trabalhando num loop autônomo do Zabot (meta contínua). "
                               "Iteração %1, faixa %2 de %3, etapa \"%4\" (papel \"%5\").\n\n")
            .arg(lane.iteration).arg(k + 1).arg(m_spec.lanes).arg(node.id, node.role);
    s += goalBlock() + QLatin1Char('\n');
    s += instructionsBlock(slot, slotKey);
    const QString hist = historyBlock(m_spec.historyWindow);
    if (!hist.isEmpty())
        s += hist + QLatin1Char('\n');
    const QString mon = monitorBlock(k);
    if (!mon.isEmpty())
        s += mon + QLatin1Char('\n');
    if (m_spec.lanes > 1)
        s += QStringLiteral("Outras %1 faixas trabalham em paralelo, cada uma no seu ritmo: o melhor resultado pode avançar "
                            "enquanto você trabalha, e o Zabot combina as mudanças compatíveis. Prefira uma direção diferente "
                            "das tentativas recentes.\n\n").arg(m_spec.lanes - 1);
    QString prev;
    for (int p : m_spec.preds[i]) {
        const NodeRun &nr = lane.nodes[p];
        if (!nr.output.isEmpty())
            prev += QStringLiteral("### %1\n%2\n\n").arg(m_spec.nodes[p].id, tail(nr.output, 6000));
    }
    if (!prev.isEmpty())
        s += QStringLiteral("## Saídas das etapas anteriores desta faixa\n%1").arg(prev);
    s += QStringLiteral("## Sua tarefa nesta etapa\n%1\n\n").arg(node.task);
    s += rulesBlock(k, node);
    if (m_spec.adaptive)
        s += swarm::guidance(m_spec, i, m_state.cooperation);
    return s;
}

QString GoalEngine::repairPrompt(int k, int i, AgentSlot *slot, const QString &slotKey)
{
    // ADR-0014: the candidate is in the worktree; the agent sees why the verification failed and fixes only that.
    const NodeSpec &node = m_spec.nodes[i];
    const Lane &lane = m_lanes[k];
    QString s = QStringLiteral("Você é um agente nativo trabalhando num loop autônomo do Zabot (meta contínua). "
                               "Iteração %1, faixa %2 de %3: CONSERTO do candidato desta tentativa (etapa \"%4\", "
                               "papel \"%5\"; conserto %6 de %7).\n\n")
            .arg(lane.iteration).arg(k + 1).arg(m_spec.lanes).arg(node.id, node.role)
            .arg(lane.repairs).arg(m_spec.verify->repairTurns);
    s += goalBlock() + QLatin1Char('\n');
    s += instructionsBlock(slot, slotKey);
    const std::optional<double> reference = m_spec.metric.paired ? lane.baseRef : lane.baseMetric;
    const QString against = m_spec.metric.paired ? QStringLiteral("do ponto de partida, nas mesmas entradas")
                                                 : QStringLiteral("do melhor de quando a tentativa começou");
    s += QStringLiteral("## O que aconteceu\nO candidato desta tentativa (as mudanças que estão no diretório) melhorou a "
                        "métrica: %1, contra %2 %3. Mas a verificação `%4` falhou, e sem conserto o candidato é "
                        "descartado.\n\n")
            .arg(fmtMetric(lane.metric), fmtMetric(reference), against, m_spec.verify->command);
    const QString out = tail(lane.verifyOutput.trimmed(), 4000);
    s += QStringLiteral("## Saída da verificação (final)\n```\n%1\n```\n\n")
            .arg(out.isEmpty() ? QStringLiteral("(sem saída)") : out);
    s += QStringLiteral("## Sua tarefa\nFaça a menor mudança que faça `%1` passar, mantendo a ideia que melhorou a "
                        "métrica. Não desfaça a melhoria nem troque de abordagem. Depois do seu turno o Zabot mede e "
                        "verifica o candidato de novo: o conserto só fica se ele continuar melhor e passar.\n\n")
            .arg(m_spec.verify->command);
    s += rulesBlock(k, node);
    return s;
}

QString GoalEngine::monitorPrompt() const
{
    const double hours = double(now() - m_state.createdAtMs) / 3600000.0;
    QString s = QStringLiteral(
            "Você é o MONITOR de um loop autônomo do Zabot. Revise o andamento e oriente os próximos experimentos. "
            "Você não pode parar o loop nem mudar a meta; só orientar.\n\n");
    s += goalBlock() + QLatin1Char('\n');
    QStringList laneIters;
    for (const Lane &l : m_lanes)
        laneIters << QStringLiteral("faixa %1: %2").arg(l.index + 1).arg(l.iteration);
    s += QStringLiteral("## Estado\n- Iteração mais alta: %1 (nesta execução há %2 h); tentativas concluídas: %3\n"
                        "- Mantidos: %4 · descartados: %5 · faixas com falha: %6\n"
                        "- Iterações sem melhora: %7\n- Faixas em paralelo, cada uma no seu ritmo: %8 (%9)\n\n")
            .arg(m_state.iteration).arg(hours, 0, 'f', 2).arg(m_state.attempts).arg(m_state.kept).arg(m_state.discarded)
            .arg(m_state.failedLanes).arg(m_state.iterationsSinceImprovement).arg(m_spec.lanes)
            .arg(laneIters.join(QStringLiteral(", ")));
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
            "\"lane_hints\": [\"direção para a faixa 1\", \"…\"], \"restart_sessions\": false%1}\n```\n"
            "Use restart_sessions=true só se os agentes parecem presos num caminho (contexto viciado).\n")
            .arg(m_spec.monitorAllowGraphPatch
                         ? QStringLiteral(", \"graph_patch\": {\"role_assign\": {}, \"add_nodes\": [], \"add_edges\": [], \"remove_nodes\": []}")
                         : QString());
    if (m_spec.monitorAllowGraphPatch) {
        s += QStringLiteral("Opcional: em `graph_patch` você pode ajustar `role_assign` (rotate|spread|failover) ou adicionar/remover nós e arestas do DAG (nós de escrita nunca em paralelo; máx. 16 nós).\n");
    }
    return s;
}

// ---------------------------------------------------------------------------------------------
// utilities

bool GoalEngine::beats(double candidate, const std::optional<double> &reference) const
{
    if (!reference)
        return true;
    if (m_spec.metric.direction == Direction::Minimize)
        return candidate < *reference - m_spec.metric.minDelta;
    return candidate > *reference + m_spec.metric.minDelta;
}

bool GoalEngine::improves(double candidate) const
{
    return beats(candidate, m_state.bestMetric);
}

bool GoalEngine::improvesOn(double candidate, const std::optional<double> &pairedRef,
                            const std::optional<double> &stored) const
{
    // Did a measured candidate improve on what it is compared with? Paired (ADR-0013): on the reference measured on the
    // candidate's own seeds, and nothing is known without one; otherwise on the reference's stored value.
    if (m_spec.metric.paired)
        return pairedRef && beats(candidate, *pairedRef);
    return beats(candidate, stored);
}

int GoalEngine::laneIteration(int lane) const
{
    return lane >= 0 && lane < m_lanes.size() ? m_lanes[lane].iteration : m_state.iteration;
}

QString GoalEngine::laneLog(int lane, const QString &what) const
{
    return m_runDir + QStringLiteral("/logs/iter-%1/lane-%2-%3.log").arg(laneIteration(lane)).arg(lane + 1).arg(what);
}

GoalEngine::Alive GoalEngine::laneAlive(int lane) const
{
    const quint64 gen = m_lanes[lane].gen;
    return [this, lane, gen]() { return !m_finished && m_lanes[lane].gen == gen; };
}

bool GoalEngine::goalReached() const
{
    if (!m_state.bestMetric)
        return false;
    return hitsTarget(*m_state.bestMetric) && (!m_spec.verify || m_state.bestVerified);
}

bool GoalEngine::hitsTarget(double metric) const
{
    if (!m_spec.metric.target)
        return false;
    return m_spec.metric.direction == Direction::Minimize ? metric <= *m_spec.metric.target
                                                          : metric >= *m_spec.metric.target;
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
    p.useZabotSandbox = true;
    p.allowHosts = m_spec.sandbox.allowHosts;
    p.failClosedNetwork = m_spec.sandbox.failClosedNetwork;
    p.proxyUrl = m_proxyUrl;
    p.useSystemdScope = m_spec.sandbox.useSystemdScope;
    p.memoryMax = m_spec.sandbox.memoryMax.isEmpty() ? QStringLiteral("2G") : m_spec.sandbox.memoryMax;
    p.cpuWeight = m_spec.sandbox.cpuWeight;
    p.tasksMax = m_spec.sandbox.tasksMax > 0 ? m_spec.sandbox.tasksMax : 256;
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
                               const QString &logPath, std::function<void(const ProcessResult &)> done,
                               const QByteArray &stdinData)
{
    ProcessTask::Options o;
    o.program = QStringLiteral("/bin/sh");
    o.args = QStringList{ QStringLiteral("-c"), command };
    o.cwd = cwd;
    o.timeoutMs = timeoutMs;
    o.env = env;
    o.logPath = logPath;
    o.stdinData = stdinData;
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
    env.insert(QStringLiteral("ZABOT_GOAL_ITERATION"), QString::number(laneIteration(lane)));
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
    if (m_store && !m_storageFailed && !m_store->saveState(m_state)) {
        m_storageFailed = true;
        say(QStringLiteral("Falha ao gravar o checkpoint. Execução interrompida."));
        QTimer::singleShot(0, this, [this]() { requestStop(QStringLiteral("falha de persistência")); });
    }
}

void GoalEngine::event(const QString &type, const QJsonObject &payload)
{
    const QString stream = QStringLiteral("run:%1").arg(m_state.runId);
    const auto safe = runs::redactFields(payload);
    if (m_store)
        m_store->appendEvent(type, stream, safe);
    if (m_eventSink)
        m_eventSink(type, stream, safe);
}

void GoalEngine::say(const QString &line)
{
    const QString stamped = QStringLiteral("[%1] %2").arg(isoNow(), runs::redact(line));
    if (!m_runDir.isEmpty())
        runs::appendLog(m_runDir + "/logs/engine.log", (stamped + '\n').toUtf8());
    emit log(stamped);
}

} // namespace zabot::goals
