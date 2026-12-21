#pragma once

#include "Database.h"

#include <QHash>
#include <QString>

namespace zabot::store {

struct StoredModelOutcome {
    QString profileId;
    QString agentId;
    QString model;
    QString role;
    int successes = 0;
    int failures = 0;
    int verifyPass = 0;
    int verifyFail = 0;
    int repairTurns = 0;
    qint64 totalDurationMs = 0;
    qint64 totalCostMicros = 0;
    qint64 updatedAtMs = 0;
    QString lastEffort;
};

struct StoredEffortOutcome {
    QString profileId;
    QString agentId;
    QString model;
    QString role;
    QString effort;
    int successes = 0;
    int failures = 0;
    int verifyPass = 0;
    int verifyFail = 0;
    int repairTurns = 0;
    qint64 totalDurationMs = 0;
    qint64 totalCostMicros = 0;
    qint64 updatedAtMs = 0;
    double decayWeight = 1.0;
    double decayedSuccesses = 0.0;
    double decayedFailures = 0.0;
    double decayedVerifyPass = 0.0;
    double decayedVerifyFail = 0.0;
    double decayedRepairTurns = 0.0;
};

struct SavingsSummary {
    int decisions = 0;
    int escalations = 0;
    double avgSavingsPct = 0.0;
};

// Persists per-(profile, role) and per-(profile, role, effort) local empirical outcomes with exponential time decay
// for Bayesian Auto routing (ADR-0017, ADR-0018, ADR-0020, INV-05, INV-11).
class ModelTelemetryStore
{
public:
    static bool recordOutcome(Database &db, const QString &profileId, const QString &agentId,
                              const QString &model, const QString &role,
                              bool turnOk, bool hasVerify, bool verifyOk,
                              int repairTurns = 0, qint64 durationMs = 0, qint64 costMicros = 0,
                              QString *error = nullptr, const QString &effort = QString());

    static bool recordEffortOutcome(Database &db, const QString &profileId, const QString &agentId,
                                    const QString &model, const QString &role, const QString &effort,
                                    bool turnOk, bool hasVerify, bool verifyOk,
                                    int repairTurns = 0, qint64 durationMs = 0, qint64 costMicros = 0,
                                    QString *error = nullptr, qint64 recordedAtMs = 0);

    static QList<StoredModelOutcome> loadOutcomes(const Database &db);
    // Loads per-(profile, role, effort) rows weighted by pow(0.5, ageDays / halfLifeDays).
    static QList<StoredEffortOutcome> loadEffortOutcomes(const Database &db, double halfLifeDays = 30.0,
                                                         qint64 nowMs = 0);
    static SavingsSummary summarizeSavings(const Database &db, qint64 sinceMs = 0);
};

} // namespace zabot::store
