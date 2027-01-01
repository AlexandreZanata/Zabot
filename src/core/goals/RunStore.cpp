#include "../goals/RunSupport.h"
#include "RunStore.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QUuid>

namespace zabot::goals {

QString dataRoot(QString *error)
{
    QString root;
    const QByteArray env = qgetenv("ZABOT_DATA_DIR");
    if (!env.isEmpty()) {
        root = QString::fromLocal8Bit(env);
    } else {
        const QByteArray xdg = qgetenv("XDG_DATA_HOME");
        const QString base = xdg.isEmpty() ? QDir::homePath() + QStringLiteral("/.local/share") : QString::fromLocal8Bit(xdg);
        root = base + QStringLiteral("/zabot-orq");
    }
    root = QDir::cleanPath(QFileInfo(root).absoluteFilePath());
    const QString legacy = QDir::cleanPath(QDir::homePath() + QStringLiteral("/.local/share/zabot"));
    if (root == legacy || root.startsWith(legacy + QLatin1Char('/'))) {
        if (error)
            *error = QStringLiteral("O diretório de dados %1 é do zabot 0.6.x e é somente leitura (INV-12). "
                                    "Use ZABOT_DATA_DIR ou o padrão ~/.local/share/zabot-orq.").arg(root);
        return QString();
    }
    QDir().mkpath(root);
    return root;
}

QString goalsRoot()
{
    const QString root = dataRoot();
    if (root.isEmpty())
        return QString();
    const QString d = root + QStringLiteral("/goals");
    QDir().mkpath(d);
    return d;
}

QJsonObject HistoryEntry::toJson() const
{
    QJsonObject o;
    o.insert("iteration", iteration);
    o.insert("lane", lane);
    o.insert("agents", agents);
    o.insert("commit", commit);
    if (metric)
        o.insert("metric", *metric);
    o.insert("status", status);
    if (!reason.isEmpty())
        o.insert("reason", reason);
    o.insert("summary", summary);
    o.insert("at_ms", double(atMs));
    return o;
}

HistoryEntry HistoryEntry::fromJson(const QJsonObject &o)
{
    HistoryEntry e;
    e.iteration = o.value("iteration").toInt();
    e.lane = o.value("lane").toInt(-1);
    e.agents = o.value("agents").toString();
    e.commit = o.value("commit").toString();
    if (o.value("metric").isDouble())
        e.metric = o.value("metric").toDouble();
    e.status = o.value("status").toString();
    e.reason = o.value("reason").toString();
    e.summary = o.value("summary").toString();
    e.atMs = qint64(o.value("at_ms").toDouble());
    return e;
}

QJsonObject RunState::toJson() const
{
    QJsonObject o;
    o.insert("version", 1);
    o.insert("run_id", runId);
    o.insert("name", name);
    o.insert("spec_path", specPath);
    o.insert("spec_hash", specHash);
    o.insert("status", status);
    o.insert("stop_reason", stopReason);
    o.insert("repo_root", repoRoot);
    o.insert("project_rel", projectRel);
    o.insert("base_commit", baseCommit);
    o.insert("best_ref", bestRef);
    QJsonObject best;
    best.insert("commit", bestCommit);
    if (bestMetric)
        best.insert("metric", *bestMetric);
    best.insert("verified", bestVerified);
    best.insert("iteration", bestIteration);
    best.insert("lane", bestLane);
    best.insert("summary", bestSummary);
    o.insert("best", best);
    o.insert("baseline_done", baselineDone);
    o.insert("iteration", iteration);
    QJsonArray laneArr;
    for (const LaneState &l : lanes) {
        QJsonObject lo;
        lo.insert("iteration", l.iteration);
        lo.insert("consecutive_failures", l.consecutiveFailures);
        lo.insert("started_ms", l.startedMs);
        lo.insert("usage", l.usage);
        laneArr.append(lo);
    }
    o.insert("lanes", laneArr);
    QJsonObject stats;
    stats.insert("attempts", attempts);
    stats.insert("kept", kept);
    stats.insert("discarded", discarded);
    stats.insert("failed_lanes", failedLanes);
    stats.insert("consecutive_failed_iterations", consecutiveFailedIterations);
    stats.insert("iterations_since_improvement", iterationsSinceImprovement);
    stats.insert("attempts_since_improvement", attemptsSinceImprovement);
    o.insert("stats", stats);
    o.insert("created_at_ms", double(createdAtMs));
    o.insert("updated_at_ms", double(updatedAtMs));
    QJsonObject monitor;
    monitor.insert("notes", monitorNotes);
    monitor.insert("lane_hints", QJsonArray::fromStringList(laneHints));
    monitor.insert("reviews", monitorReviews);
    o.insert("monitor", monitor);
    QJsonArray hist;
    for (const HistoryEntry &e : history)
        hist.append(e.toJson());
    o.insert("history", hist);
    if (!cooperation.isEmpty())
        o.insert("cooperation", cooperation);
    QJsonObject h;
    for (auto it = health.begin(); it != health.end(); ++it) {
        QJsonObject a;
        a.insert("turns", it->turns);
        a.insert("failures", it->failures);
        a.insert("consecutive_failures", it->consecutiveFailures);
        a.insert("cooldown_until_ms", double(it->cooldownUntilMs));
        a.insert("last_error", it->lastError);
        a.insert("busy_ms", double(it->busyMs));
        a.insert("input_tokens", double(it->inputTokens));
        a.insert("output_tokens", double(it->outputTokens));
        a.insert("thought_tokens", double(it->thoughtTokens));
        a.insert("cached_read_tokens", double(it->cachedReadTokens));
        a.insert("tool_calls", it->toolCalls);
        h.insert(it.key(), a);
    }
    o.insert("agents", h);
    o.insert("deadline_ms", deadlineMs);
    o.insert("usage", usage);
    if (!pendingRef.isEmpty())
        o.insert("pending_ref", pendingRef);
    return o;
}

RunState RunState::fromJson(const QJsonObject &o)
{
    RunState s;
    s.runId = o.value("run_id").toString();
    s.name = o.value("name").toString();
    s.specPath = o.value("spec_path").toString();
    s.specHash = o.value("spec_hash").toString();
    s.status = o.value("status").toString();
    s.stopReason = o.value("stop_reason").toString();
    s.repoRoot = o.value("repo_root").toString();
    s.projectRel = o.value("project_rel").toString();
    s.baseCommit = o.value("base_commit").toString();
    s.bestRef = o.value("best_ref").toString();
    const QJsonObject best = o.value("best").toObject();
    s.bestCommit = best.value("commit").toString();
    if (best.value("metric").isDouble())
        s.bestMetric = best.value("metric").toDouble();
    s.bestVerified = best.value("verified").toBool();
    s.bestIteration = best.value("iteration").toInt();
    s.bestLane = best.value("lane").toInt(-1);
    s.bestSummary = best.value("summary").toString();
    s.baselineDone = o.value("baseline_done").toBool();
    s.iteration = o.value("iteration").toInt();
    for (const QJsonValue &v : o.value("lanes").toArray()) {
        const QJsonObject lo = v.toObject();
        LaneState l;
        l.iteration = lo.value("iteration").toInt();
        l.consecutiveFailures = lo.value("consecutive_failures").toInt();
        l.startedMs = lo.value("started_ms").toInteger();
        l.usage = lo.value("usage").toObject();
        s.lanes.append(l);
    }
    const QJsonObject stats = o.value("stats").toObject();
    s.kept = stats.value("kept").toInt();
    s.discarded = stats.value("discarded").toInt();
    s.failedLanes = stats.value("failed_lanes").toInt();
    s.consecutiveFailedIterations = stats.value("consecutive_failed_iterations").toInt();
    s.iterationsSinceImprovement = stats.value("iterations_since_improvement").toInt();
    // Fields added by ADR-0012; an older run.json gets them derived (the engine knows the number of lanes).
    s.attemptsSinceImprovement = stats.value("attempts_since_improvement").toInt(-1);
    s.attempts = stats.contains(QStringLiteral("attempts")) ? stats.value("attempts").toInt()
                                                            : s.kept + s.discarded + s.failedLanes;
    s.createdAtMs = qint64(o.value("created_at_ms").toDouble());
    s.updatedAtMs = qint64(o.value("updated_at_ms").toDouble());
    const QJsonObject monitor = o.value("monitor").toObject();
    s.monitorNotes = monitor.value("notes").toString();
    for (const QJsonValue &v : monitor.value("lane_hints").toArray())
        s.laneHints << v.toString();
    s.monitorReviews = monitor.value("reviews").toInt();
    for (const QJsonValue &v : o.value("history").toArray())
        s.history.append(HistoryEntry::fromJson(v.toObject()));
    const QJsonObject h = o.value("agents").toObject();
    for (auto it = h.begin(); it != h.end(); ++it) {
        const QJsonObject a = it.value().toObject();
        AgentHealth ah;
        ah.turns = a.value("turns").toInt();
        ah.failures = a.value("failures").toInt();
        ah.consecutiveFailures = a.value("consecutive_failures").toInt();
        ah.cooldownUntilMs = qint64(a.value("cooldown_until_ms").toDouble());
        ah.lastError = a.value("last_error").toString();
        ah.busyMs = qint64(a.value("busy_ms").toDouble());
        ah.inputTokens = qint64(a.value("input_tokens").toDouble());
        ah.outputTokens = qint64(a.value("output_tokens").toDouble());
        ah.thoughtTokens = qint64(a.value("thought_tokens").toDouble());
        ah.cachedReadTokens = qint64(a.value("cached_read_tokens").toDouble());
        ah.toolCalls = a.value("tool_calls").toInt();
        s.health.insert(it.key(), ah);
    }
    s.deadlineMs = o.value("deadline_ms").toInteger();
    s.usage = o.value("usage").toObject();
    s.cooperation = o.value("cooperation").toArray();
    s.pendingRef = o.value("pending_ref").toObject();
    return s;
}

RunStore::RunStore(const QString &runDir) : m_dir(runDir)
{
    QDir().mkpath(m_dir);
    m_nextSeq = runs::readJson(path("run.json")).value("checkpoint").toObject().value("next_seq").toInteger(1);
}

bool RunStore::recover()
{
    const auto cp = runs::readJson(path("run.json")).value("checkpoint").toObject();
    return runs::recover(m_dir, "/journal.jsonl", cp, &m_nextSeq);
}

QString RunStore::path(const QString &rel) const
{
    return m_dir + QLatin1Char('/') + rel;
}

bool RunStore::saveState(const RunState &state)
{
    if (!m_healthy)
        return false;
    auto object = state.toJson();
    object.insert("checkpoint", runs::offsets(m_dir, "/journal.jsonl", m_nextSeq));
    m_healthy = runs::writeJson(path("run.json"), object);
    if (m_healthy && state.status != "running")
        m_healthy = runs::writeJson(path("report.json"), runs::report(object, state.attempts));
    return m_healthy;
}

std::optional<RunState> RunStore::loadState(const QString &runDir)
{
    QFile f(runDir + QStringLiteral("/run.json"));
    if (!f.open(QIODevice::ReadOnly))
        return std::nullopt;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject())
        return std::nullopt;
    return RunState::fromJson(doc.object());
}

void RunStore::appendEvent(const QString &type, const QString &stream, const QJsonObject &payload)
{
    QJsonObject o;
    o.insert("seq", double(m_nextSeq++));
    o.insert("id", QUuid::createUuid().toString(QUuid::WithoutBraces));
    o.insert("type", type);
    o.insert("stream", stream);
    o.insert("version", 1);
    o.insert("at_ms", double(QDateTime::currentMSecsSinceEpoch()));
    o.insert("payload", payload);
    m_healthy = m_healthy && runs::append(path("journal.jsonl"),
        QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n');
}

void RunStore::appendResult(const HistoryEntry &e)
{
    const QString p = path(QStringLiteral("results.tsv"));
    const bool fresh = QFileInfo(p).size() == 0;
    QByteArray header;
    if (fresh)
        header = "iteration\tlane\tagents\tcommit\tmetric\tstatus\treason\tsummary\n";
    auto clean = [](QString s) {
        s.replace('\t', ' ').replace('\n', ' ').replace('\r', ' ');
        return s.left(300);
    };
    const QString line = QStringLiteral("%1\t%2\t%3\t%4\t%5\t%6\t%7\t%8\n")
            .arg(e.iteration)
            .arg(e.lane < 0 ? QStringLiteral("-") : QString::number(e.lane + 1))
            .arg(clean(e.agents), e.commit.left(12),
                 e.metric ? QString::number(*e.metric, 'g', 10) : QStringLiteral("-"),
                 e.status, clean(e.reason), clean(e.summary));
    m_healthy = m_healthy && runs::append(path("results.tsv"), header + runs::redact(line).toUtf8());
}

} // namespace zabot::goals
