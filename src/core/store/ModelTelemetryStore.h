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
    QString lastEffort;
};

struct SavingsSummary {
    int decisions = 0;
    int escalations = 0;
    double avgSavingsPct = 0.0;
};

// Persists per-(profile, role) local empirical outcomes for Bayesian Auto routing (ADR-0017, ADR-0018, INV-05, INV-11).
class ModelTelemetryStore
{
public:
    static bool recordOutcome(Database &db, const QString &profileId, const QString &agentId,
                              const QString &model, const QString &role,
                              bool turnOk, bool hasVerify, bool verifyOk,
                              int repairTurns = 0, qint64 durationMs = 0, qint64 costMicros = 0,
                              QString *error = nullptr, const QString &effort = QString());

    static QList<StoredModelOutcome> loadOutcomes(const Database &db);
    static SavingsSummary summarizeSavings(const Database &db, qint64 sinceMs = 0);
};

} // namespace zabot::store
