#include "CatalogSync.h"

#include <QDateTime>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>

#include <algorithm>

namespace zabot::router {

namespace {

double normalizeUnitScore(double v)
{
    if (v > 1.0 && v <= 100.0)
        return v / 100.0;
    return std::clamp(v, 0.0, 1.0);
}

QString sourceTitleFor(CatalogSync::Connector c)
{
    switch (c) {
    case CatalogSync::Connector::SweBench: return QStringLiteral("SWE-bench Verified");
    case CatalogSync::Connector::LiveCodeBench: return QStringLiteral("LiveCodeBench");
    case CatalogSync::Connector::TerminalBench: return QStringLiteral("Terminal-Bench");
    case CatalogSync::Connector::AiderPolyglot: return QStringLiteral("Aider Polyglot");
    case CatalogSync::Connector::Bfcl: return QStringLiteral("BFCL (Function Calling)");
    case CatalogSync::Connector::Generic: return QStringLiteral("External Benchmark Snapshot");
    }
    return QStringLiteral("External Benchmark Snapshot");
}

} // namespace

CatalogSync::Connector CatalogSync::parseConnector(const QString &name)
{
    const QString s = name.trimmed().toLower();
    if (s == QLatin1String("swebench") || s == QLatin1String("swe-bench") || s == QLatin1String("swe_bench"))
        return Connector::SweBench;
    if (s == QLatin1String("livecodebench") || s == QLatin1String("live-code-bench") || s == QLatin1String("lcb"))
        return Connector::LiveCodeBench;
    if (s == QLatin1String("terminalbench") || s == QLatin1String("terminal-bench") || s == QLatin1String("tb"))
        return Connector::TerminalBench;
    if (s == QLatin1String("aider") || s == QLatin1String("aider-polyglot") || s == QLatin1String("aider_polyglot"))
        return Connector::AiderPolyglot;
    if (s == QLatin1String("bfcl"))
        return Connector::Bfcl;
    return Connector::Generic;
}

QString CatalogSync::connectorName(Connector c)
{
    switch (c) {
    case Connector::SweBench: return QStringLiteral("swebench");
    case Connector::LiveCodeBench: return QStringLiteral("livecodebench");
    case Connector::TerminalBench: return QStringLiteral("terminalbench");
    case Connector::AiderPolyglot: return QStringLiteral("aider");
    case Connector::Bfcl: return QStringLiteral("bfcl");
    case Connector::Generic: return QStringLiteral("generic");
    }
    return QStringLiteral("generic");
}

QString CatalogSync::defaultMetricKey(Connector c)
{
    switch (c) {
    case Connector::SweBench: return QStringLiteral("swe_bench_verified");
    case Connector::LiveCodeBench: return QStringLiteral("live_code_bench");
    case Connector::TerminalBench: return QStringLiteral("terminal_bench");
    case Connector::AiderPolyglot: return QStringLiteral("aider_polyglot");
    case Connector::Bfcl: return QStringLiteral("bfcl");
    case Connector::Generic: return QString();
    }
    return QString();
}

bool CatalogSync::isCacheFresh(const QString &catalogPath, qint64 ttlSeconds, qint64 nowMs)
{
    if (ttlSeconds <= 0 || catalogPath.isEmpty())
        return false;
    const QFileInfo fi(catalogPath);
    if (!fi.exists() || fi.size() <= 0)
        return false;
    const qint64 refNow = nowMs > 0 ? nowMs : QDateTime::currentMSecsSinceEpoch();
    const qint64 ageMs = refNow - fi.lastModified().toMSecsSinceEpoch();
    return ageMs >= 0 && ageMs <= ttlSeconds * 1000;
}

int CatalogSync::mergeConnectorFeed(ModelCatalog &catalog, Connector connector, const QJsonDocument &doc,
                                    const QString &sourceUrl, const QString &fetchedDate, QString *error)
{
    if (connector == Connector::Generic) {
        if (!doc.isObject()) {
            if (error) *error = QStringLiteral("Generic benchmark snapshot must be a JSON object.");
            return -1;
        }
        return catalog.mergeExternalBenchmarks(doc.object(), QStringLiteral("external_snapshot"),
                                               sourceTitleFor(connector),
                                               QStringLiteral("External snapshot"), error);
    }

    const QString metricKey = defaultMetricKey(connector);
    const QString srcId = connectorName(connector) + QStringLiteral("_snapshot");
    const QString dateStr = fetchedDate.isEmpty()
        ? QDate::currentDate().toString(Qt::ISODate)
        : fetchedDate;

    QJsonArray items;
    if (doc.isArray()) {
        items = doc.array();
    } else if (doc.isObject()) {
        const QJsonObject root = doc.object();
        if (root.contains(QStringLiteral("results")) && root.value(QStringLiteral("results")).isArray())
            items = root.value(QStringLiteral("results")).toArray();
        else if (root.contains(QStringLiteral("models")) && root.value(QStringLiteral("models")).isArray())
            items = root.value(QStringLiteral("models")).toArray();
        else if (root.contains(QStringLiteral("leaderboard")) && root.value(QStringLiteral("leaderboard")).isArray())
            items = root.value(QStringLiteral("leaderboard")).toArray();
        else if (root.contains(QStringLiteral("models")) && root.value(QStringLiteral("models")).isObject()) {
            return catalog.mergeExternalBenchmarks(root, srcId, sourceTitleFor(connector),
                                                   QStringLiteral("Snapshot: %1 (%2)").arg(sourceTitleFor(connector), dateStr),
                                                   error);
        } else {
            // Flat map: {"model_id": 72.5, ...}
            QJsonObject normModels;
            for (auto it = root.constBegin(); it != root.constEnd(); ++it) {
                if (!it.value().isDouble())
                    continue;
                normModels.insert(it.key(), QJsonObject{
                    { metricKey, normalizeUnitScore(it.value().toDouble()) }
                });
            }
            if (normModels.isEmpty()) {
                if (error) *error = QStringLiteral("No recognized benchmark entries in feed.");
                return -1;
            }
            return catalog.mergeExternalBenchmarks(QJsonObject{ { QStringLiteral("models"), normModels } },
                                                   srcId, sourceTitleFor(connector),
                                                   QStringLiteral("Snapshot: %1 (%2)").arg(sourceTitleFor(connector), dateStr),
                                                   error);
        }
    } else {
        if (error) *error = QStringLiteral("Invalid JSON document for benchmark connector.");
        return -1;
    }

    QJsonObject normModels;
    for (const QJsonValue &iv : items) {
        if (!iv.isObject())
            continue;
        const QJsonObject row = iv.toObject();
        QString id = row.value(QStringLiteral("model_id")).toString();
        if (id.isEmpty()) id = row.value(QStringLiteral("model")).toString();
        if (id.isEmpty()) id = row.value(QStringLiteral("name")).toString();
        if (id.isEmpty()) id = row.value(QStringLiteral("id")).toString();
        id = id.trimmed();
        if (id.isEmpty())
            continue;

        double rawVal = -1.0;
        static const char *const kScoreKeys[] = {
            "score", "resolved", "resolved_pct", "pass_rate", "pass_at_1", "accuracy", "overall", "pct_correct", "value"
        };
        for (const char *k : kScoreKeys) {
            if (row.contains(QLatin1String(k)) && row.value(QLatin1String(k)).isDouble()) {
                rawVal = row.value(QLatin1String(k)).toDouble(-1.0);
                break;
            }
        }
        if (rawVal < 0.0)
            continue;

        normModels.insert(id, QJsonObject{ { metricKey, normalizeUnitScore(rawVal) } });
    }

    if (normModels.isEmpty()) {
        if (error) *error = QStringLiteral("No valid entries extracted from %1 feed.").arg(connectorName(connector));
        return -1;
    }

    CatalogSource src;
    src.id = srcId;
    src.name = sourceTitleFor(connector);
    src.kind = QStringLiteral("external_snapshot");
    src.url = sourceUrl;
    src.fetchedAt = dateStr;
    src.attribution = QStringLiteral("Snapshot: %1 (%2)").arg(sourceTitleFor(connector), dateStr);
    catalog.upsertSource(src);

    return catalog.mergeExternalBenchmarks(QJsonObject{ { QStringLiteral("models"), normModels } },
                                           srcId, src.name, src.attribution, error);
}

QStringList CatalogSync::detectMissingModels(const ModelCatalog &catalog,
                                             const QStringList &availableCliModels,
                                             const QString &providerPrefix)
{
    QSet<QString> avail;
    for (const QString &m : availableCliModels)
        avail.insert(m.trimmed().toLower());

    const QString pfx = providerPrefix.trimmed().toLower();
    QStringList missing;
    for (const ModelEntry &me : catalog.models()) {
        bool hasAliasInScope = false;
        bool foundInCli = false;
        QString representative;
        for (const QString &al : me.aliases) {
            const QString low = al.trimmed().toLower();
            if (!pfx.isEmpty() && !low.startsWith(pfx))
                continue;
            hasAliasInScope = true;
            if (representative.isEmpty())
                representative = al;
            if (avail.contains(low)) {
                foundInCli = true;
                break;
            }
        }
        if (hasAliasInScope && !foundInCli && !representative.isEmpty())
            missing << representative;
    }
    missing.sort();
    return missing;
}

} // namespace zabot::router
