#pragma once

#include "ModelCatalog.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace zabot::router {

struct ProfileEntry;
struct AgentStats;

enum class AutoProfile { FreeFirst, Value, Balanced, Performance, Fastest, BudgetGuard };

QString autoProfileName(AutoProfile p);
AutoProfile parseAutoProfile(const QString &text, AutoProfile fallback = AutoProfile::Value);

struct LocalModelStats {
    int turnsOk = 0;
    int turnsFailed = 0;
    int verifyPass = 0;
    int verifyFail = 0;
    int repairTurns = 0;
    qint64 totalDurationMs = 0;
    qint64 totalCostMicros = 0;
    // Optional exponentially decayed counts (ADR-0020). Negative values mean "use raw integer counts".
    double effTurnsOk = -1.0;
    double effTurnsFailed = -1.0;
    double effVerifyPass = -1.0;
    double effVerifyFail = -1.0;
    double effRepairTurns = -1.0;
    double totalSamplesF() const {
        const double ok = effTurnsOk >= 0.0 ? effTurnsOk : double(turnsOk);
        const double fl = effTurnsFailed >= 0.0 ? effTurnsFailed : double(turnsFailed);
        const double vp = effVerifyPass >= 0.0 ? effVerifyPass : double(verifyPass);
        const double vf = effVerifyFail >= 0.0 ? effVerifyFail : double(verifyFail);
        return ok + fl + vp + vf;
    }
    int totalSamples() const { return turnsOk + turnsFailed + verifyPass + verifyFail; }
};

struct EffortMultipliers {
    double qualityFactor = 1.0;
    double costMultiplier = 1.0;
    double timeMultiplier = 1.0;
};

struct AutoConfig {
    AutoProfile profile = AutoProfile::Value;
    QStringList allowedModels;        // Empty = all configured profiles allowed.
    bool considerEffort = true;       // ADR-0018: include effort in Q/cost/time scoring.
    bool harmonizeBenchmarks = true;  // ADR-0019: harmonize heterogeneous scales + apply source trust weights.
    QStringList allowedEfforts;       // Empty = model's supported_efforts (or standard grid).
    bool cascade = true;              // Default true for free_first / value; escalate on verify fail.
    int cascadeMaxSteps = 2;
    double minQuality = -1.0;         // >= 0 overrides profile default Q_min.
    double bayesianPriorStrength = 10.0; // k in alpha = n / (n + k)
    bool spreadBusyLoad = false;      // Soft penalty per busy session to fan out parallel pool tasks (ADR-0027).
};

struct CandidateScore {
    QString profileId;
    QString agent;
    QString model;
    QString effort = QStringLiteral("medium");
    QString catalogId;
    QString billingMode;
    double score = 0.0;
    double rawPrior = 0.5;
    double trustWeight = 0.80;
    double qPrior = 0.5;
    double qLocal = 0.5;
    double qEff = 0.5;
    int localSamples = 0;
    double qualityEffortFactor = 1.0;
    double costMultiplier = 1.0;
    double timeMultiplier = 1.0;
    double effectiveCost = 0.0;
    double effectiveTimeS = 0.0;
    double quotaHeadroom = 1.0;
    bool warm = false;
    bool passedMinQuality = true;
    QJsonObject toJson() const;
};

struct RoutingDecision {
    bool found = false;
    QString selectedProfile;
    QString selectedAgent;
    QString selectedModel;
    QString selectedEffort = QStringLiteral("medium");
    QString catalogId;
    QString billingMode;
    AutoProfile autoProfile = AutoProfile::Value;
    QString role;
    double score = 0.0;
    double rawPrior = 0.5;
    double trustWeight = 0.80;
    double qPrior = 0.5;
    double qLocal = 0.5;
    double qEff = 0.5;
    int localSamples = 0;
    double qualityEffortFactor = 1.0;
    double costMultiplier = 1.0;
    double timeMultiplier = 1.0;
    double effectiveCost = 0.0;
    double effectiveTimeS = 0.0;
    double quotaHeadroom = 1.0;
    double estimatedSavingsPct = 0.0;
    bool warm = false;
    QString reason;
    QStringList attributions;
    QList<CandidateScore> ranking;
    QJsonObject toJson() const;
};

// Deterministic benchmark + cost + latency + Bayesian local calibration engine (ADR-0017, INV-01).
class ModelScoringEngine
{
public:
    ModelScoringEngine() = default;

    void setCatalog(const ModelCatalog &catalog) { m_catalog = catalog; }
    const ModelCatalog &catalog() const { return m_catalog; }
    ModelCatalog &catalog() { return m_catalog; }

    void setBillingOverride(const QString &profileId, const BillingInfo &billing);
    void setLocalStats(const QString &profileId, const QString &role, const LocalModelStats &stats);
    void setLocalEffortStats(const QString &profileId, const QString &role, const QString &effort,
                             const LocalModelStats &stats);
    void recordLocalOutcome(const QString &profileId, const QString &role,
                            bool turnOk, bool hasVerify, bool verifyOk, int repairTurns = 0,
                            qint64 durationMs = 0, qint64 costMicros = 0);
    void recordLocalEffortOutcome(const QString &profileId, const QString &role, const QString &effort,
                                  bool turnOk, bool hasVerify, bool verifyOk, int repairTurns = 0,
                                  qint64 durationMs = 0, qint64 costMicros = 0);
    LocalModelStats localStats(const QString &profileId, const QString &role) const;
    LocalModelStats localEffortStats(const QString &profileId, const QString &role, const QString &effort) const;

    bool isModelAllowed(const QStringList &allowlist, const ProfileEntry &entry) const;
    static QString normalizeEffort(const QString &effort);
    static QStringList defaultEffortLevels();
    static EffortMultipliers effortMultipliers(const ModelEntry *model, const QString &effort);
    static double harmonizeBenchmarkScore(const QString &metric, double rawScore,
                                          const QHash<QString, BenchmarkScale> &catalogScales);
    double rolePriorQuality(const ModelEntry *model, const QString &role, const QString &effort = QString(),
                            bool harmonize = false, double *outRaw = nullptr, double *outTrust = nullptr) const;
    static double localPosteriorQuality(const LocalModelStats &st);
    double effectiveCost(const ModelEntry *model, const QString &profileId, double quotaHeadroom,
                         const QString &effort = QString()) const;
    static double effectiveTimeSeconds(const ModelEntry *model, double liveTtftMsAvg,
                                       const QString &effort = QString());

    RoutingDecision rankAndSelect(const QList<const ProfileEntry *> &eligibleEntries,
                                  const QHash<QString, AgentStats> &runtimeStats,
                                  const QString &role,
                                  const AutoConfig &cfg,
                                  const QStringList &preferredProvidersForDiversity = {}) const;

    // Selects the next strictly stronger eligible (profile, effort) pair for economic cascade.
    RoutingDecision selectEscalation(const QList<const ProfileEntry *> &eligibleEntries,
                                     const QHash<QString, AgentStats> &runtimeStats,
                                     const QString &role,
                                     const QString &currentProfileId,
                                     const AutoConfig &cfg,
                                     const ProfileEntry *currentEntry = nullptr,
                                     const QString &currentEffort = QString()) const;

    static QHash<QString, double> roleWeights(const QString &role);

private:
    CandidateScore evaluateEntry(const ProfileEntry &entry, const AgentStats &rt,
                                 const QString &role, const AutoConfig &cfg,
                                 bool diverseFromPreferred,
                                 const QString &effortOverride = QString()) const;
    QStringList candidateEfforts(const ProfileEntry &entry, const ModelEntry *model, const AutoConfig &cfg) const;
    static QString outcomeKey(const QString &profileId, const QString &role);
    static QString effortOutcomeKey(const QString &profileId, const QString &role, const QString &effort);
    static bool matchAllowPattern(const QString &pattern, const QString &candidate);

    ModelCatalog m_catalog;
    QHash<QString, BillingInfo> m_billingOverrides;
    QHash<QString, LocalModelStats> m_outcomes;
    QHash<QString, LocalModelStats> m_effortOutcomes;
};

} // namespace zabot::router
