#include "AgentRouter.h"

#include <QDateTime>
#include <QFileInfo>

#include <algorithm>
#include <limits>

namespace zabot::router {

namespace {

qint64 currentMs(qint64 provided)
{
    return provided > 0 ? provided : QDateTime::currentMSecsSinceEpoch();
}

double ema(double prev, double sample)
{
    if (sample < 0.0)
        return prev;
    return prev <= 0.0 ? sample : (0.7 * prev + 0.3 * sample);
}

} // namespace

QString strategyName(Strategy s)
{
    switch (s) {
    case Strategy::Rotate: return QStringLiteral("rotate");
    case Strategy::LeastLoaded: return QStringLiteral("least_loaded");
    case Strategy::Fastest: return QStringLiteral("fastest");
    case Strategy::Quota: return QStringLiteral("quota");
    case Strategy::Cost: return QStringLiteral("cost");
    case Strategy::Spread: return QStringLiteral("spread");
    case Strategy::Failover: return QStringLiteral("failover");
    case Strategy::Auto: return QStringLiteral("auto");
    }
    return QStringLiteral("rotate");
}

Strategy parseStrategy(const QString &text, Strategy fallback)
{
    const QString t = text.trimmed().toLower();
    if (t == QLatin1String("rotate")) return Strategy::Rotate;
    if (t == QLatin1String("least_loaded")) return Strategy::LeastLoaded;
    if (t == QLatin1String("fastest")) return Strategy::Fastest;
    if (t == QLatin1String("quota")) return Strategy::Quota;
    if (t == QLatin1String("cost")) return Strategy::Cost;
    if (t == QLatin1String("spread")) return Strategy::Spread;
    if (t == QLatin1String("failover")) return Strategy::Failover;
    if (t == QLatin1String("auto")) return Strategy::Auto;
    return fallback;
}

QJsonObject CandidateInfo::toJson() const
{
    QJsonObject o;
    o.insert("profile", profileId);
    o.insert("agent", agent);
    if (!model.isEmpty())
        o.insert("model", model);
    o.insert("account", account);
    o.insert("warm", warm);
    o.insert("quota_headroom", quotaHeadroom);
    o.insert("ttft_ms_avg", ttftMsAvg);
    o.insert("busy_sessions", busySessions);
    if (cooldownUntilMs > 0)
        o.insert("cooldown_until_ms", double(cooldownUntilMs));
    return o;
}

void AgentRouter::setProfiles(const QList<ProfileEntry> &entries)
{
    m_order.clear();
    m_profiles.clear();
    for (const ProfileEntry &e : entries)
        upsertProfile(e);
}

void AgentRouter::upsertProfile(const ProfileEntry &entry)
{
    if (entry.profile.id.isEmpty())
        return;
    ProfileEntry copy = entry;
    if (copy.account.isEmpty()) {
        copy.account = copy.profile.accountDir.isEmpty()
                ? copy.profile.id
                : QFileInfo(copy.profile.accountDir).fileName();
    }
    const bool existed = m_profiles.contains(copy.profile.id);
    m_profiles.insert(copy.profile.id, copy);
    if (!existed) {
        m_order.append(copy);
    } else {
        for (ProfileEntry &it : m_order) {
            if (it.profile.id == copy.profile.id) {
                it = copy;
                break;
            }
        }
    }
}

void AgentRouter::setRoleOrder(const QString &role, const QStringList &profileIds, Strategy strategy)
{
    m_roleOrder.insert(role, profileIds);
    m_roleStrategy.insert(role, strategy);
}

Strategy AgentRouter::roleStrategy(const QString &role, Strategy fallback) const
{
    return m_roleStrategy.value(role, fallback);
}

const ProfileEntry *AgentRouter::profile(const QString &profileId) const
{
    const auto it = m_profiles.constFind(profileId);
    return it == m_profiles.constEnd() ? nullptr : &it.value();
}

QList<ProfileEntry> AgentRouter::allProfiles() const
{
    return m_order;
}

QStringList AgentRouter::roleOrder(const QString &role) const
{
    return orderedForRole(role);
}

QStringList AgentRouter::orderedForRole(const QString &role) const
{
    if (m_roleOrder.contains(role))
        return m_roleOrder.value(role);
    QStringList out;
    for (const ProfileEntry &e : m_order) {
        if (e.roles.isEmpty() || e.roles.contains(role))
            out << e.profile.id;
    }
    return out;
}

bool AgentRouter::eligible(const ProfileEntry &entry, const SelectionRequest &req, qint64 nowMs) const
{
    if (!entry.enabled)
        return false;
    if (!req.role.isEmpty() && !entry.roles.isEmpty() && !entry.roles.contains(req.role))
        return false;
    if (req.excludeProfiles.contains(entry.profile.id))
        return false;
    if (req.excludeProviders.contains(entry.profile.agent))
        return false;
    for (const QString &cap : req.requiredCapabilities) {
        if (!entry.capabilities.contains(cap))
            return false;
    }
    const AgentStats st = m_stats.value(entry.profile.id);
    if (st.circuitOpenUntilMs > nowMs || st.quotaCooldownUntilMs > nowMs)
        return false;
    if (entry.maxConcurrent > 0 && st.busySessions >= entry.maxConcurrent)
        return false;
    if ((1.0 - st.quotaHeadroom) >= req.quotaLimit)
        return false;
    return true;
}

QList<CandidateInfo> AgentRouter::candidates(const QString &role,
                                             const QSet<QString> &excludeProviders,
                                             const QSet<QString> &excludeProfiles,
                                             const QStringList &requiredCapabilities,
                                             double quotaLimit,
                                             qint64 nowMs) const
{
    const qint64 t = currentMs(nowMs);
    SelectionRequest req;
    req.role = role;
    req.excludeProviders = excludeProviders;
    req.excludeProfiles = excludeProfiles;
    req.requiredCapabilities = requiredCapabilities;
    req.quotaLimit = quotaLimit;

    QList<CandidateInfo> out;
    for (const QString &id : orderedForRole(role)) {
        const ProfileEntry *entry = profile(id);
        if (!entry || !eligible(*entry, req, t))
            continue;
        const AgentStats st = m_stats.value(id);
        CandidateInfo ci;
        ci.profileId = id;
        ci.agent = entry->profile.agent;
        ci.model = entry->profile.model;
        ci.account = entry->account;
        ci.warm = st.warm;
        ci.quotaHeadroom = st.quotaHeadroom;
        ci.ttftMsAvg = st.ttftMsAvg;
        ci.busySessions = st.busySessions;
        ci.cooldownUntilMs = qMax(st.circuitOpenUntilMs, st.quotaCooldownUntilMs);
        out.append(ci);
    }
    return out;
}

double AgentRouter::score(const ProfileEntry &entry, const AgentStats &st, int rank, Strategy strat) const
{
    Q_UNUSED(entry);
    // Warm tie-break (native-agents-and-rotation.md §7.5): beats cold when the primary metric ties.
    const double warmPenalty = st.warm ? 0.0 : 1.0;
    const double rankTie = double(rank) * 0.01;
    switch (strat) {
    case Strategy::LeastLoaded:
        return double(st.busySessions) * 100.0 + warmPenalty + rankTie;
    case Strategy::Fastest:
        return (st.ttftMsAvg > 0.0 ? st.ttftMsAvg : 5000.0) + warmPenalty * 0.5 + rankTie;
    case Strategy::Quota:
        return (1.0 - st.quotaHeadroom) * 1000.0 + warmPenalty * 0.5 + rankTie;
    case Strategy::Cost:
        return double(st.costMicrosTotal) + warmPenalty * 0.5 + rankTie;
    case Strategy::Rotate:
    case Strategy::Spread:
    case Strategy::Failover:
    case Strategy::Auto:
        return double(rank) - (st.warm ? 0.01 : 0.0);
    }
    return double(rank);
}

RoutingDecision AgentRouter::selectDetailed(const SelectionRequest &req, qint64 nowMs) const
{
    const qint64 t = currentMs(nowMs);
    QList<const ProfileEntry *> eligibleEntries;
    for (const QString &id : orderedForRole(req.role)) {
        const ProfileEntry *entry = profile(id);
        if (entry && eligible(*entry, req, t))
            eligibleEntries.append(entry);
    }
    return m_scoring.rankAndSelect(eligibleEntries, m_stats, req.role, m_autoConfig);
}

RoutingDecision AgentRouter::selectEscalation(const QString &role, const QString &currentProfileId,
                                              const QSet<QString> &excludeProfiles, qint64 nowMs,
                                              const QString &currentEffort) const
{
    const qint64 t = currentMs(nowMs);
    SelectionRequest req;
    req.role = role;
    req.excludeProfiles = excludeProfiles;
    req.strategy = Strategy::Auto;

    QList<const ProfileEntry *> eligibleEntries;
    for (const QString &id : orderedForRole(role)) {
        const ProfileEntry *entry = profile(id);
        if (entry && eligible(*entry, req, t))
            eligibleEntries.append(entry);
    }
    return m_scoring.selectEscalation(eligibleEntries, m_stats, role, currentProfileId,
                                      m_autoConfig, profile(currentProfileId), currentEffort);
}

QString AgentRouter::select(const SelectionRequest &req, qint64 nowMs) const
{
    const qint64 t = currentMs(nowMs);
    const QStringList order = orderedForRole(req.role);
    if (order.isEmpty())
        return QString();

    // Affinity: keep the existing live profile on the same task unless excluded or unhealthy.
    if (!req.preferredProfile.isEmpty() && order.contains(req.preferredProfile)) {
        if (const ProfileEntry *pref = profile(req.preferredProfile)) {
            if (eligible(*pref, req, t))
                return pref->profile.id;
        }
    }

    if (req.strategy == Strategy::Auto) {
        const RoutingDecision dec = selectDetailed(req, t);
        return dec.found ? dec.selectedProfile : QString();
    }

    const Strategy strat = req.strategy;
    const int n = order.size();
    const int start = (strat == Strategy::Rotate || strat == Strategy::Spread)
            ? ((req.slotIndex % n) + n) % n
            : 0;

    QString bestId;
    double bestScore = std::numeric_limits<double>::max();
    for (int offset = 0; offset < n; ++offset) {
        const int idx = (start + offset) % n;
        const QString &id = order.at(idx);
        const ProfileEntry *entry = profile(id);
        if (!entry || !eligible(*entry, req, t))
            continue;
        const AgentStats st = m_stats.value(id);
        const double sc = score(*entry, st, offset, strat);
        if (bestId.isEmpty() || sc < bestScore) {
            bestId = id;
            bestScore = sc;
        }
    }
    return bestId;
}

qint64 AgentRouter::earliestAvailabilityMs(const QString &role, qint64 nowMs) const
{
    const qint64 t = currentMs(nowMs);
    qint64 best = 0;
    for (const QString &id : orderedForRole(role)) {
        const ProfileEntry *entry = profile(id);
        if (!entry || !entry->enabled)
            continue;
        const AgentStats st = m_stats.value(id);
        const qint64 until = qMax(st.circuitOpenUntilMs, st.quotaCooldownUntilMs);
        if (until <= t)
            return t;
        if (best == 0 || until < best)
            best = until;
    }
    return best;
}

bool AgentRouter::hasBusyEnabledProfile(const QString &role,
                                        const QSet<QString> &excludeProviders,
                                        const QSet<QString> &excludeProfiles,
                                        qint64 nowMs) const
{
    const qint64 t = currentMs(nowMs);
    for (const QString &id : orderedForRole(role)) {
        const ProfileEntry *entry = profile(id);
        if (!entry || !entry->enabled)
            continue;
        if (!role.isEmpty() && !entry->roles.isEmpty() && !entry->roles.contains(role))
            continue;
        if (excludeProfiles.contains(entry->profile.id) || excludeProviders.contains(entry->profile.agent))
            continue;
        const AgentStats st = m_stats.value(id);
        if (st.circuitOpenUntilMs > t || st.quotaCooldownUntilMs > t)
            continue;
        if (entry->maxConcurrent > 0 && st.busySessions >= entry->maxConcurrent)
            return true;
    }
    return false;
}

void AgentRouter::setWarm(const QString &profileId, bool warm)
{
    m_stats[profileId].warm = warm;
}

void AgentRouter::setBusyDelta(const QString &profileId, int delta)
{
    AgentStats &st = m_stats[profileId];
    st.busySessions = qMax(0, st.busySessions + delta);
}

void AgentRouter::setQuotaHeadroom(const QString &profileId, double headroom)
{
    m_stats[profileId].quotaHeadroom = std::clamp(headroom, 0.0, 1.0);
}

void AgentRouter::recordSuccess(const QString &profileId, qint64 ttftMs, qint64 durationMs, qint64 costMicros, qint64 nowMs)
{
    AgentStats &st = m_stats[profileId];
    ++st.turnsOk;
    st.consecutiveFailures = 0;
    st.circuitOpenUntilMs = 0;
    st.lastUsedMs = currentMs(nowMs);
    st.ttftMsAvg = ema(st.ttftMsAvg, double(ttftMs));
    st.durationMsAvg = ema(st.durationMsAvg, double(durationMs));
    if (costMicros > 0)
        st.costMicrosTotal += costMicros;
}

void AgentRouter::recordFailure(const QString &profileId, bool isQuota, const QString &error, qint64 nowMs)
{
    const qint64 t = currentMs(nowMs);
    AgentStats &st = m_stats[profileId];
    ++st.turnsFailed;
    ++st.consecutiveFailures;
    st.lastError = error.left(400);
    st.lastUsedMs = t;
    if (isQuota) {
        st.quotaCooldownUntilMs = t + m_quotaCooldownMs;
    } else if (st.consecutiveFailures >= m_circuitThreshold) {
        st.circuitOpenUntilMs = t + qMax(m_circuitOpenMs, m_failureCooldownMs);
    } else {
        st.circuitOpenUntilMs = t + m_failureCooldownMs;
    }
}

void AgentRouter::clearCooldown(const QString &profileId)
{
    AgentStats &st = m_stats[profileId];
    st.circuitOpenUntilMs = 0;
    st.quotaCooldownUntilMs = 0;
    st.consecutiveFailures = 0;
}

QJsonObject AgentRouter::healthSnapshot() const
{
    QJsonObject out;
    for (auto it = m_stats.begin(); it != m_stats.end(); ++it) {
        const AgentStats &st = it.value();
        QJsonObject o;
        o.insert("turns_ok", st.turnsOk);
        o.insert("turns_failed", st.turnsFailed);
        o.insert("consecutive_failures", st.consecutiveFailures);
        o.insert("circuit_open_until_ms", double(st.circuitOpenUntilMs));
        o.insert("quota_headroom", st.quotaHeadroom);
        o.insert("quota_cooldown_until_ms", double(st.quotaCooldownUntilMs));
        o.insert("ttft_ms_avg", st.ttftMsAvg);
        o.insert("duration_ms_avg", st.durationMsAvg);
        o.insert("cost_micros_total", double(st.costMicrosTotal));
        o.insert("last_used_ms", double(st.lastUsedMs));
        if (!st.lastError.isEmpty())
            o.insert("last_error", st.lastError);
        out.insert(it.key(), o);
    }
    return out;
}

void AgentRouter::restoreHealthSnapshot(const QJsonObject &o)
{
    for (auto it = o.begin(); it != o.end(); ++it) {
        if (!it.value().isObject())
            continue;
        const QJsonObject h = it.value().toObject();
        AgentStats &st = m_stats[it.key()];
        st.turnsOk = h.value("turns_ok").toInt();
        st.turnsFailed = h.value("turns_failed").toInt();
        st.consecutiveFailures = h.value("consecutive_failures").toInt();
        st.circuitOpenUntilMs = qint64(h.value("circuit_open_until_ms").toDouble());
        st.quotaHeadroom = h.value("quota_headroom").toDouble(1.0);
        st.quotaCooldownUntilMs = qint64(h.value("quota_cooldown_until_ms").toDouble());
        st.ttftMsAvg = h.value("ttft_ms_avg").toDouble();
        st.durationMsAvg = h.value("duration_ms_avg").toDouble();
        st.costMicrosTotal = qint64(h.value("cost_micros_total").toDouble());
        st.lastUsedMs = qint64(h.value("last_used_ms").toDouble());
        st.lastError = h.value("last_error").toString();
        st.busySessions = 0;
        st.warm = false;
    }
}

} // namespace zabot::router
