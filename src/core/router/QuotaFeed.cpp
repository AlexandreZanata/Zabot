#include "QuotaFeed.h"

#include "AgentRouter.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

#include <algorithm>

namespace zabot::router {

double QuotaWindow::effectiveHeadroom() const
{
    if (explicitHeadroom >= 0.0)
        return std::clamp(explicitHeadroom, 0.0, 1.0);
    double h = 1.0;
    bool hasAny = false;
    if (used5hPct >= 0.0) {
        h = qMin(h, 1.0 - std::clamp(used5hPct, 0.0, 100.0) / 100.0);
        hasAny = true;
    }
    if (usedWeeklyPct >= 0.0) {
        h = qMin(h, 1.0 - std::clamp(usedWeeklyPct, 0.0, 100.0) / 100.0);
        hasAny = true;
    }
    return hasAny ? std::clamp(h, 0.0, 1.0) : 1.0;
}

QJsonObject QuotaWindow::toJson() const
{
    QJsonObject o;
    if (!provider.isEmpty()) o.insert(QStringLiteral("provider"), provider);
    if (!profileId.isEmpty()) o.insert(QStringLiteral("profile_id"), profileId);
    if (used5hPct >= 0.0) o.insert(QStringLiteral("used_5h_pct"), used5hPct);
    if (usedWeeklyPct >= 0.0) o.insert(QStringLiteral("used_weekly_pct"), usedWeeklyPct);
    if (explicitHeadroom >= 0.0) o.insert(QStringLiteral("headroom"), explicitHeadroom);
    if (resetAtMs > 0) o.insert(QStringLiteral("reset_at_ms"), double(resetAtMs));
    return o;
}

QuotaWindow QuotaWindow::fromJson(const QJsonObject &o)
{
    QuotaWindow w;
    w.provider = o.value(QStringLiteral("provider")).toString().trimmed().toLower();
    w.profileId = o.value(QStringLiteral("profile_id")).toString().trimmed();
    if (o.contains(QStringLiteral("used_5h_pct")))
        w.used5hPct = o.value(QStringLiteral("used_5h_pct")).toDouble(-1.0);
    else if (o.contains(QStringLiteral("window_5h_used_pct")))
        w.used5hPct = o.value(QStringLiteral("window_5h_used_pct")).toDouble(-1.0);
    if (o.contains(QStringLiteral("used_weekly_pct")))
        w.usedWeeklyPct = o.value(QStringLiteral("used_weekly_pct")).toDouble(-1.0);
    else if (o.contains(QStringLiteral("weekly_used_pct")))
        w.usedWeeklyPct = o.value(QStringLiteral("weekly_used_pct")).toDouble(-1.0);
    if (o.contains(QStringLiteral("headroom")))
        w.explicitHeadroom = o.value(QStringLiteral("headroom")).toDouble(-1.0);
    w.resetAtMs = qint64(o.value(QStringLiteral("reset_at_ms")).toDouble(0));
    return w;
}

QList<QuotaWindow> QuotaFeed::parseJson(const QJsonObject &root)
{
    QList<QuotaWindow> out;
    const QJsonArray arr = root.value(QStringLiteral("windows")).toArray();
    for (const QJsonValue &v : arr) {
        if (v.isObject())
            out.append(QuotaWindow::fromJson(v.toObject()));
    }
    if (out.isEmpty() && root.contains(QStringLiteral("providers")) && root.value(QStringLiteral("providers")).isObject()) {
        const QJsonObject provs = root.value(QStringLiteral("providers")).toObject();
        for (auto it = provs.constBegin(); it != provs.constEnd(); ++it) {
            if (!it.value().isObject())
                continue;
            QuotaWindow w = QuotaWindow::fromJson(it.value().toObject());
            if (w.provider.isEmpty())
                w.provider = it.key().trimmed().toLower();
            out.append(std::move(w));
        }
    }
    return out;
}

QList<QuotaWindow> QuotaFeed::loadFromFile(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = f.errorString();
        return {};
    }
    QJsonParseError pe {};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) *error = pe.errorString();
        return {};
    }
    return parseJson(doc.object());
}

QJsonObject QuotaFeed::toJson(const QList<QuotaWindow> &windows)
{
    QJsonArray arr;
    for (const QuotaWindow &w : windows)
        arr.append(w.toJson());
    return QJsonObject{
        { QStringLiteral("updated_at_ms"), double(QDateTime::currentMSecsSinceEpoch()) },
        { QStringLiteral("windows"), arr }
    };
}

bool QuotaFeed::saveToFile(const QString &path, const QList<QuotaWindow> &windows, QString *error)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    f.write(QJsonDocument(toJson(windows)).toJson(QJsonDocument::Indented));
    if (!f.commit()) {
        if (error) *error = f.errorString();
        return false;
    }
    return true;
}

QString QuotaFeed::defaultPath(const QString &dataDir)
{
    return dataDir.isEmpty() ? QString() : (QDir::cleanPath(dataDir) + QStringLiteral("/quotas.json"));
}

int QuotaFeed::applyToRouter(AgentRouter &router, const QList<QuotaWindow> &windows, qint64 nowMs)
{
    const qint64 refNow = nowMs > 0 ? nowMs : QDateTime::currentMSecsSinceEpoch();
    int updated = 0;
    const QList<ProfileEntry> profiles = router.allProfiles();
    for (const QuotaWindow &w : windows) {
        const bool expired = (w.resetAtMs > 0 && w.resetAtMs <= refNow);
        const double h = expired ? 1.0 : w.effectiveHeadroom();
        for (const ProfileEntry &pe : profiles) {
            bool match = false;
            if (!w.profileId.isEmpty() && pe.profile.id == w.profileId) {
                match = true;
            } else if (!w.provider.isEmpty()) {
                const QString ag = pe.profile.agent.trimmed().toLower();
                const QString mod = pe.profile.model.trimmed().toLower();
                if (ag == w.provider || mod.startsWith(w.provider + QLatin1Char('/')))
                    match = true;
            }
            if (match) {
                router.setQuotaHeadroom(pe.profile.id, h);
                ++updated;
            }
        }
    }
    return updated;
}

} // namespace zabot::router
