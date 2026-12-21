#pragma once

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>

namespace zabot::router {

class AgentRouter;

struct QuotaWindow {
    QString provider;        // e.g. "opencode-go", "claude-code", "codex", "cursor"
    QString profileId;       // optional exact profile id match
    double used5hPct = -1.0; // 0..100, negative = unavailable
    double usedWeeklyPct = -1.0;
    double explicitHeadroom = -1.0; // 0..1, negative = compute from windows
    qint64 resetAtMs = 0;

    double effectiveHeadroom() const;
    QJsonObject toJson() const;
    static QuotaWindow fromJson(const QJsonObject &o);
};

// Parses real provider quota window snapshots (UsageViewModel / CLI probes) and feeds
// AgentRouter::setQuotaHeadroom() at runtime for economic backpressure (ADR-0017, ADR-0020).
class QuotaFeed
{
public:
    static QList<QuotaWindow> parseJson(const QJsonObject &root);
    static QList<QuotaWindow> loadFromFile(const QString &path, QString *error = nullptr);
    static bool saveToFile(const QString &path, const QList<QuotaWindow> &windows, QString *error = nullptr);
    static QJsonObject toJson(const QList<QuotaWindow> &windows);

    // Default snapshot path: <dataDir>/quotas.json.
    static QString defaultPath(const QString &dataDir);

    // Applies windows to matching router profiles (exact profileId or agent/provider prefix).
    // Returns number of profile headroom values updated.
    static int applyToRouter(AgentRouter &router, const QList<QuotaWindow> &windows, qint64 nowMs = 0);
};

} // namespace zabot::router
