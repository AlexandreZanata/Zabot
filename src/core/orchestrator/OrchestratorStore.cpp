#include "../goals/RunSupport.h"
#include "OrchestratorStore.h"

#include "../goals/RunStore.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QTimeZone>
#include <QUuid>

#include <algorithm>

namespace zabot::orchestrator {

namespace {

qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

} // namespace

QString runsRoot()
{
    const QString root = goals::dataRoot();
    return root.isEmpty() ? QString() : (root + QStringLiteral("/runs"));
}

QJsonObject BoardEntry::toJson() const
{
    return QJsonObject{
        { "key", key },
        { "text", text },
        { "version", version },
        { "author", author },
        { "updated_at_ms", double(updatedAtMs) }
    };
}

BoardEntry BoardEntry::fromJson(const QJsonObject &o)
{
    BoardEntry e;
    e.key = o.value("key").toString();
    e.text = o.value("text").toString();
    e.version = o.value("version").toInt(1);
    e.author = o.value("author").toString();
    e.updatedAtMs = qint64(o.value("updated_at_ms").toDouble());
    return e;
}

QJsonObject ArtifactRecord::toJson() const
{
    return QJsonObject{
        { "artifact_id", artifactId },
        { "sha256", sha256 },
        { "description", description },
        { "author", author },
        { "size_bytes", double(sizeBytes) },
        { "created_at_ms", double(createdAtMs) }
    };
}

ArtifactRecord ArtifactRecord::fromJson(const QJsonObject &o)
{
    ArtifactRecord a;
    a.artifactId = o.value("artifact_id").toString();
    a.sha256 = o.value("sha256").toString();
    a.description = o.value("description").toString();
    a.author = o.value("author").toString();
    a.sizeBytes = qint64(o.value("size_bytes").toDouble());
    a.createdAtMs = qint64(o.value("created_at_ms").toDouble());
    return a;
}

QJsonObject RsiRecord::toJson() const
{
    QJsonObject o;
    o.insert("wave", wave);
    if (!taskId.isEmpty()) o.insert("task_id", taskId);
    if (!rev.isEmpty()) o.insert("rev", rev);
    if (!profile.isEmpty()) o.insert("profile", profile);
    if (!effort.isEmpty()) o.insert("effort", effort);
    if (metric) o.insert("metric", *metric);
    if (bestAfter) o.insert("best_after", *bestAfter);
    o.insert("outcome", outcome);
    if (!via.isEmpty()) o.insert("via", via);
    if (!reason.isEmpty()) o.insert("reason", reason);
    o.insert("timestamp_ms", double(timestampMs));
    return o;
}

RsiRecord RsiRecord::fromJson(const QJsonObject &o)
{
    RsiRecord r;
    r.wave = o.value("wave").toInt();
    r.taskId = o.value("task_id").toString();
    r.rev = o.value("rev").toString();
    r.profile = o.value("profile").toString();
    r.effort = o.value("effort").toString();
    if (o.contains("metric") && o.value("metric").isDouble())
        r.metric = o.value("metric").toDouble();
    if (o.contains("best_after") && o.value("best_after").isDouble())
        r.bestAfter = o.value("best_after").toDouble();
    r.outcome = o.value("outcome").toString();
    r.via = o.value("via").toString();
    r.reason = o.value("reason").toString();
    r.timestampMs = qint64(o.value("timestamp_ms").toDouble());
    return r;
}

QJsonObject OrchestratorState::toJson() const
{
    QJsonObject o;
    o.insert("run_id", runId);
    if (!configPath.isEmpty()) o.insert("config_path", configPath);
    o.insert("goal", goal);
    o.insert("repo_root", repoRoot);
    if (!projectRel.isEmpty()) o.insert("project_rel", projectRel);
    o.insert("base_ref", baseRef);
    o.insert("target_ref", targetRef);
    o.insert("target_rev", targetRev);
    o.insert("status", status);
    if (!stopReason.isEmpty()) o.insert("stop_reason", stopReason);
    if (!finalSummary.isEmpty()) o.insert("final_summary", finalSummary);
    o.insert("boot_epoch", double(bootEpoch));
    o.insert("orchestrator_turns", orchestratorTurns);
    o.insert("handoffs", handoffs);
    o.insert("warm_handoffs", warmHandoffs);
    if (bestMetric) o.insert("best_metric", *bestMetric);
    if (baselineMetric) o.insert("baseline_metric", *baselineMetric);
    if (!bestRev.isEmpty()) o.insert("best_rev", bestRev);
    if (rsiWave > 0) o.insert("rsi_wave", rsiWave);
    if (wavesWithoutImprovement > 0) o.insert("waves_without_improvement", wavesWithoutImprovement);
    if (rsiKept > 0) o.insert("rsi_kept", rsiKept);
    if (rsiDiscarded > 0) o.insert("rsi_discarded", rsiDiscarded);
    if (!rsiHistory.isEmpty()) {
        QJsonArray hArr;
        const int start = qMax(0, int(rsiHistory.size()) - 50);
        for (int i = start; i < rsiHistory.size(); ++i)
            hArr.append(rsiHistory.at(i).toJson());
        o.insert("rsi_history", hArr);
    }
    o.insert("created_at_ms", double(createdAtMs));
    o.insert("updated_at_ms", double(updatedAtMs));
    o.insert("graph", graph);
    o.insert("health", health);
    QJsonObject boardObj;
    for (auto it = board.constBegin(); it != board.constEnd(); ++it)
        boardObj.insert(it.key(), it.value().toJson());
    o.insert("board", boardObj);
    QJsonArray artArr;
    for (const ArtifactRecord &a : artifacts)
        artArr.append(a.toJson());
    o.insert("artifacts", artArr);
    o.insert("deadline_ms", deadlineMs);
    o.insert("usage", usage);
    if (!pendingRef.isEmpty())
        o.insert("pending_ref", pendingRef);
    return o;
}

OrchestratorState OrchestratorState::fromJson(const QJsonObject &o)
{
    OrchestratorState s;
    s.runId = o.value("run_id").toString();
    s.configPath = o.value("config_path").toString();
    s.goal = o.value("goal").toString();
    s.repoRoot = o.value("repo_root").toString();
    s.projectRel = o.value("project_rel").toString();
    s.baseRef = o.value("base_ref").toString();
    s.targetRef = o.value("target_ref").toString();
    s.targetRev = o.value("target_rev").toString();
    s.status = o.value("status").toString(QStringLiteral("running"));
    s.stopReason = o.value("stop_reason").toString();
    s.finalSummary = o.value("final_summary").toString();
    s.bootEpoch = qMax<qint64>(1, qint64(o.value("boot_epoch").toDouble(1)));
    s.orchestratorTurns = o.value("orchestrator_turns").toInt();
    s.handoffs = o.value("handoffs").toInt();
    s.warmHandoffs = o.value("warm_handoffs").toInt();
    if (o.contains("best_metric") && o.value("best_metric").isDouble())
        s.bestMetric = o.value("best_metric").toDouble();
    if (o.contains("baseline_metric") && o.value("baseline_metric").isDouble())
        s.baselineMetric = o.value("baseline_metric").toDouble();
    s.bestRev = o.value("best_rev").toString();
    s.rsiWave = o.value("rsi_wave").toInt();
    s.wavesWithoutImprovement = o.value("waves_without_improvement").toInt();
    s.rsiKept = o.value("rsi_kept").toInt();
    s.rsiDiscarded = o.value("rsi_discarded").toInt();
    for (const QJsonValue &rv : o.value("rsi_history").toArray())
        s.rsiHistory.append(RsiRecord::fromJson(rv.toObject()));
    s.createdAtMs = qint64(o.value("created_at_ms").toDouble());
    s.updatedAtMs = qint64(o.value("updated_at_ms").toDouble());
    s.graph = o.value("graph").toObject();
    s.health = o.value("health").toObject();
    const QJsonObject boardObj = o.value("board").toObject();
    for (auto it = boardObj.begin(); it != boardObj.end(); ++it) {
        BoardEntry e = BoardEntry::fromJson(it.value().toObject());
        if (!e.key.isEmpty())
            s.board.insert(e.key, e);
    }
    for (const QJsonValue &v : o.value("artifacts").toArray())
        s.artifacts.append(ArtifactRecord::fromJson(v.toObject()));
    s.deadlineMs = o.value("deadline_ms").toInteger();
    s.usage = o.value("usage").toObject();
    s.pendingRef = o.value("pending_ref").toObject();
    return s;
}

OrchestratorStore::OrchestratorStore(const QString &runDir) : m_dir(runDir)
{
    QDir().mkpath(m_dir);
    m_nextSeq = runs::readJson(path("run.json")).value("checkpoint").toObject().value("next_seq").toInteger(1);
}

bool OrchestratorStore::recover()
{
    const auto cp = runs::readJson(path("run.json")).value("checkpoint").toObject();
    return runs::recover(m_dir, "/journal.jsonl", cp, &m_nextSeq);
}

QString OrchestratorStore::path(const QString &rel) const
{
    return m_dir + QLatin1Char('/') + rel;
}

bool OrchestratorStore::saveState(const OrchestratorState &state)
{
    QDir().mkpath(m_dir);
    if (!m_healthy)
        return false;
    auto object = state.toJson();
    object.insert("checkpoint", runs::offsets(m_dir, "/journal.jsonl", m_nextSeq));
    m_healthy = runs::writeJson(path("run.json"), object);
    if (m_healthy && state.status != "running")
        m_healthy = runs::writeJson(path("report.json"), runs::report(object, state.rsiWave));
    return m_healthy;
}

std::optional<OrchestratorState> OrchestratorStore::loadState(const QString &runDir)
{
    QFile f(runDir + QStringLiteral("/run.json"));
    if (!f.open(QIODevice::ReadOnly))
        return std::nullopt;
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return std::nullopt;
    return OrchestratorState::fromJson(doc.object());
}

void OrchestratorStore::appendEvent(const QString &type, const QString &stream, const QJsonObject &payload)
{
    QJsonObject ev;
    ev.insert("seq", double(m_nextSeq++));
    ev.insert("event_id", QUuid::createUuid().toString(QUuid::WithoutBraces));
    ev.insert("type", type);
    ev.insert("version", 1);
    ev.insert("stream_id", stream);
    ev.insert("recorded_at_ms", double(nowMs()));
    ev.insert("payload", payload);
    QDir().mkpath(m_dir);
    m_healthy = m_healthy && runs::append(path("journal.jsonl"),
        QJsonDocument(ev).toJson(QJsonDocument::Compact) + '\n');
}

void OrchestratorStore::appendResultTsv(const RsiRecord &rec)
{
    QDir().mkpath(m_dir);
    const QString tsvPath = path(QStringLiteral("results.tsv"));
    const bool writeHeader = !QFileInfo::exists(tsvPath) || QFileInfo(tsvPath).size() == 0;
    QByteArray header;
    if (writeHeader)
        header = "timestamp\twave\ttask_id\trev\tprofile\teffort\tmetric\tbest_after\toutcome\tvia\treason\n";
    auto clean = [](QString s) {
        return s.replace(QLatin1Char('\t'), QLatin1Char(' '))
                .replace(QLatin1Char('\n'), QLatin1Char(' '))
                .replace(QLatin1Char('\r'), QLatin1Char(' '));
    };
    const qint64 ts = rec.timestampMs > 0 ? rec.timestampMs : nowMs();
    const QString iso = QDateTime::fromMSecsSinceEpoch(ts, QTimeZone::utc()).toString(Qt::ISODate);
    const QString line = QStringLiteral("%1\t%2\t%3\t%4\t%5\t%6\t%7\t%8\t%9\t%10\t%11\n")
            .arg(iso)
            .arg(rec.wave)
            .arg(clean(rec.taskId),
                 clean(rec.rev.left(12)),
                 clean(rec.profile),
                 clean(rec.effort),
                 rec.metric ? QString::number(*rec.metric, 'g', 12) : QString(),
                 rec.bestAfter ? QString::number(*rec.bestAfter, 'g', 12) : QString(),
                 clean(rec.outcome),
                 clean(rec.via),
                 clean(rec.reason.left(200)));
    m_healthy = m_healthy && runs::append(path("results.tsv"), header + runs::redact(line).toUtf8());
}

ArtifactRecord OrchestratorStore::putArtifact(OrchestratorState &state, const QByteArray &data,
                                              const QString &description, const QString &author)
{
    const QString sha = QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
    const QString shard = m_dir + QStringLiteral("/blobs/") + sha.left(2);
    QDir().mkpath(shard);
    const QString blobPath = shard + QLatin1Char('/') + sha;
    if (!QFileInfo::exists(blobPath)) {
        QSaveFile f(blobPath);
        if (f.open(QIODevice::WriteOnly)) {
            f.write(data);
            f.commit();
        }
    }
    ArtifactRecord rec;
    rec.artifactId = QStringLiteral("art_%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces).left(12));
    rec.sha256 = sha;
    rec.description = description.left(500);
    rec.author = author;
    rec.sizeBytes = data.size();
    rec.createdAtMs = nowMs();
    state.artifacts.append(rec);
    return rec;
}

bool OrchestratorStore::getArtifact(const OrchestratorState &state, const QString &artifactId, const QString &sha256,
                                    int maxBytes, ArtifactRecord *meta, QByteArray *data, bool *truncated) const
{
    const ArtifactRecord *found = nullptr;
    for (const ArtifactRecord &a : state.artifacts) {
        if ((!artifactId.isEmpty() && a.artifactId == artifactId)
            || (!sha256.isEmpty() && a.sha256 == sha256)) {
            found = &a;
            break;
        }
    }
    QString hash = found ? found->sha256 : sha256;
    if (hash.size() != 64)
        return false;
    const QString blobPath = m_dir + QStringLiteral("/blobs/") + hash.left(2) + QLatin1Char('/') + hash;
    QFile f(blobPath);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QByteArray all = f.readAll();
    const int limit = maxBytes > 0 ? maxBytes : 65536;
    if (truncated)
        *truncated = all.size() > limit;
    if (data)
        *data = all.left(limit);
    if (meta) {
        if (found) {
            *meta = *found;
        } else {
            meta->sha256 = hash;
            meta->sizeBytes = all.size();
        }
    }
    return true;
}

bool OrchestratorStore::writeBoard(OrchestratorState &state, const QString &key, const QString &text,
                                   const QString &author, std::optional<int> expectedVersion,
                                   int *newVersion, QString *error)
{
    const QString k = key.trimmed();
    if (k.isEmpty() || k.size() > 128) {
        if (error) *error = QStringLiteral("Chave do quadro inválida.");
        return false;
    }
    if (text.size() > 4096) {
        if (error) *error = QStringLiteral("Texto do quadro excede 4096 caracteres.");
        return false;
    }
    const bool exists = state.board.contains(k);
    const int current = exists ? state.board.value(k).version : 0;
    if (expectedVersion && *expectedVersion != current) {
        if (error)
            *error = QStringLiteral("Conflito de versão no quadro \"%1\": esperada %2, atual %3.")
                             .arg(k).arg(*expectedVersion).arg(current);
        return false;
    }
    BoardEntry e;
    e.key = k;
    e.text = text;
    e.version = current + 1;
    e.author = author;
    e.updatedAtMs = nowMs();
    state.board.insert(k, e);
    if (newVersion)
        *newVersion = e.version;
    return true;
}

QList<BoardEntry> OrchestratorStore::readBoard(const OrchestratorState &state, const QStringList &keys,
                                               const QString &prefix) const
{
    QList<BoardEntry> out;
    if (!keys.isEmpty()) {
        for (const QString &k : keys) {
            if (state.board.contains(k))
                out.append(state.board.value(k));
        }
        return out;
    }
    for (auto it = state.board.constBegin(); it != state.board.constEnd(); ++it) {
        if (prefix.isEmpty() || it.key().startsWith(prefix))
            out.append(it.value());
    }
    std::sort(out.begin(), out.end(), [](const BoardEntry &a, const BoardEntry &b) { return a.key < b.key; });
    return out;
}

} // namespace zabot::orchestrator
