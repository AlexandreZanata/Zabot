#pragma once

#include "ModelCatalog.h"

#include <QJsonDocument>
#include <QString>
#include <QStringList>

namespace zabot::router {

// Normalized benchmark feed connectors, TTL cache checks, and CLI drift alerts (ADR-0020).
// Pure QtCore with zero network or LLM calls.
class CatalogSync
{
public:
    enum class Connector { Generic, SweBench, LiveCodeBench, TerminalBench, AiderPolyglot, Bfcl };

    static Connector parseConnector(const QString &name);
    static QString connectorName(Connector c);
    static QString defaultMetricKey(Connector c);

    // Checks whether a cached catalog file exists and is younger than ttlSeconds.
    static bool isCacheFresh(const QString &catalogPath, qint64 ttlSeconds, qint64 nowMs = 0);

    // Merges a connector-specific JSON feed (array or object) into catalog using canonical metric names.
    // Returns number of updated/added models, or -1 on parse/validation error.
    static int mergeConnectorFeed(ModelCatalog &catalog, Connector connector, const QJsonDocument &doc,
                                  const QString &sourceUrl = QString(), const QString &fetchedDate = QString(),
                                  QString *error = nullptr);

    // Returns catalog model IDs / aliases (filtered by providerPrefix if non-empty) absent from availableCliModels.
    static QStringList detectMissingModels(const ModelCatalog &catalog,
                                           const QStringList &availableCliModels,
                                           const QString &providerPrefix = QString());
};

} // namespace zabot::router
