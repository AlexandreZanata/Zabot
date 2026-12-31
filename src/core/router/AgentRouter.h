#pragma once

#include "../goals/GoalSpec.h"
#include "ModelScoringEngine.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

namespace zabot::router {

// Selection strategies from docs/architecture/native-agents-and-rotation.md §7 + ADR-0017 Auto.
enum class Strategy { Rotate, LeastLoaded, Fastest, Quota, Cost, Spread, Failover, Auto };

QString strategyName(Strategy s);
Strategy parseStrategy(const QString &text, Strategy fallback = Strategy::Rotate);

struct ProfileEntry {
    goals::AgentProfile profile;
    QString account;             // account label (defaults to profile.id or basename of accountDir)
    QStringList roles;           // allowed roles (empty = all roles)
    bool enabled = true;
    int maxConcurrent = 2;
    QStringList capabilities;    // e.g. "loadSession", "mcp_acp", "mcp_http"
};

struct AgentStats {
    int turnsOk = 0;
    int turnsFailed = 0;
    int consecutiveFailures = 0;
    qint64 circuitOpenUntilMs = 0;
    double quotaHeadroom = 1.0;  // 0.0 = exhausted, 1.0 = full headroom
    qint64 quotaCooldownUntilMs = 0;
    double ttftMsAvg = 0.0;
    double durationMsAvg = 0.0;
    qint64 costMicrosTotal = 0;
    int busySessions = 0;
    bool warm = false;
    qint64 lastUsedMs = 0;
    QString lastError;
};

struct CandidateInfo {
    QString profileId;
    QString agent;
    QString model;
    QString account;
    bool warm = false;
    double quotaHeadroom = 1.0;
    double ttftMsAvg = 0.0;
    int busySessions = 0;
    qint64 cooldownUntilMs = 0;
    QJsonObject toJson() const;
};

struct SelectionRequest {
    QString role;
    int slotIndex = 0;                  // used by Rotate / Spread
    QString preferredProfile;           // affinity (live session on the same task)
    QSet<QString> excludeProfiles;      // profiles already tried or failed on this task
    QSet<QString> excludeProviders;     // diversity (e.g. reviewer != implementer vendor)
    QStringList requiredCapabilities;
    Strategy strategy = Strategy::Rotate;
    double quotaLimit = 0.95;           // reject when (1 - quotaHeadroom) >= quotaLimit
};

// Deterministic policy-driven router across native ACP agent profiles (ADR-0005).
class AgentRouter
{
public:
    AgentRouter() = default;

    void setCircuitThreshold(int failures) { m_circuitThreshold = qMax(1, failures); }
    void setCircuitOpenMs(qint64 ms) { m_circuitOpenMs = qMax<qint64>(0, ms); }
    void setQuotaCooldownMs(qint64 ms) { m_quotaCooldownMs = qMax<qint64>(0, ms); }
    void setFailureCooldownMs(qint64 ms) { m_failureCooldownMs = qMax<qint64>(0, ms); }

    // Benchmark-driven Auto routing (ADR-0017).
    void setAutoConfig(const AutoConfig &cfg) { m_autoConfig = cfg; }
    AutoConfig autoConfig() const { return m_autoConfig; }
    ModelScoringEngine &scoringEngine() { return m_scoring; }
    const ModelScoringEngine &scoringEngine() const { return m_scoring; }

    void setProfiles(const QList<ProfileEntry> &entries);
    void upsertProfile(const ProfileEntry &entry);
    void setRoleOrder(const QString &role, const QStringList &profileIds, Strategy strategy = Strategy::Rotate);
    Strategy roleStrategy(const QString &role, Strategy fallback = Strategy::Rotate) const;

    bool hasProfile(const QString &profileId) const { return m_profiles.contains(profileId); }
    const ProfileEntry *profile(const QString &profileId) const;
    QList<ProfileEntry> allProfiles() const;
    QStringList roleOrder(const QString &role) const;

    // Candidate inspection (backs agents_available hub tool).
    QList<CandidateInfo> candidates(const QString &role,
                                    const QSet<QString> &excludeProviders = {},
                                    const QSet<QString> &excludeProfiles = {},
                                    const QStringList &requiredCapabilities = {},
                                    double quotaLimit = 0.95,
                                    qint64 nowMs = 0) const;

    // Picks the best available profile id, or empty string if all candidates are cooling down / excluded.
    QString select(const SelectionRequest &req, qint64 nowMs = 0) const;
    // Detailed selection with full score/prior/local/cost/savings receipt (ADR-0017).
    RoutingDecision selectDetailed(const SelectionRequest &req, qint64 nowMs = 0) const;
    // Picks the next strictly stronger model within the allowlist for economic cascade escalation.
    RoutingDecision selectEscalation(const QString &role, const QString &currentProfileId,
                                     const QSet<QString> &excludeProfiles = {},
                                     qint64 nowMs = 0,
                                     const QString &currentEffort = QString()) const;
    qint64 earliestAvailabilityMs(const QString &role, qint64 nowMs = 0) const;
    // True if at least one non-excluded, non-cooling-down profile exists for role that is only blocked by maxConcurrent.
    bool hasBusyEnabledProfile(const QString &role,
                               const QSet<QString> &excludeProviders = {},
                               const QSet<QString> &excludeProfiles = {},
                               qint64 nowMs = 0) const;

    // Health, quota, latency, warm state and concurrency updates.
    void setWarm(const QString &profileId, bool warm);
    void setBusyDelta(const QString &profileId, int delta);
    void setQuotaHeadroom(const QString &profileId, double headroom);
    void recordSuccess(const QString &profileId, qint64 ttftMs, qint64 durationMs, qint64 costMicros = 0, qint64 nowMs = 0);
    void recordFailure(const QString &profileId, bool isQuota, const QString &error, qint64 nowMs = 0);
    void clearCooldown(const QString &profileId);
    AgentStats stats(const QString &profileId) const { return m_stats.value(profileId); }

    QJsonObject healthSnapshot() const;
    void restoreHealthSnapshot(const QJsonObject &o);

private:
    bool eligible(const ProfileEntry &entry, const SelectionRequest &req, qint64 nowMs) const;
    QStringList orderedForRole(const QString &role) const;
    double score(const ProfileEntry &entry, const AgentStats &st, int rank, Strategy strat) const;

    QList<ProfileEntry> m_order;
    QHash<QString, ProfileEntry> m_profiles;
    QHash<QString, QStringList> m_roleOrder;
    QHash<QString, Strategy> m_roleStrategy;
    QHash<QString, AgentStats> m_stats;
    int m_circuitThreshold = 3;
    qint64 m_circuitOpenMs = 60000;
    qint64 m_quotaCooldownMs = 1800000;
    qint64 m_failureCooldownMs = 120000;
    AutoConfig m_autoConfig;
    ModelScoringEngine m_scoring;
};

} // namespace zabot::router
