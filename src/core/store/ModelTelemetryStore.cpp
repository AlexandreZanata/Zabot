#include "ModelTelemetryStore.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>
#include <sqlite3.h>

namespace zabot::store {

bool ModelTelemetryStore::recordOutcome(Database &db, const QString &profileId, const QString &agentId,
                                        const QString &model, const QString &role,
                                        bool turnOk, bool hasVerify, bool verifyOk,
                                        int repairTurns, qint64 durationMs, qint64 costMicros,
                                        QString *error, const QString &effort)
{
    Statement st(db,
                 "INSERT INTO te_model_outcomes("
                 "  profile_id, agent_id, model, role, successes, failures, "
                 "  verify_pass, verify_fail, repair_turns, total_duration_ms, total_cost_micros, updated_at_ms, last_effort"
                 ") VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13) "
                 "ON CONFLICT(profile_id, role) DO UPDATE SET "
                 "  agent_id = excluded.agent_id, "
                 "  model = excluded.model, "
                 "  successes = te_model_outcomes.successes + excluded.successes, "
                 "  failures = te_model_outcomes.failures + excluded.failures, "
                 "  verify_pass = te_model_outcomes.verify_pass + excluded.verify_pass, "
                 "  verify_fail = te_model_outcomes.verify_fail + excluded.verify_fail, "
                 "  repair_turns = te_model_outcomes.repair_turns + excluded.repair_turns, "
                 "  total_duration_ms = te_model_outcomes.total_duration_ms + excluded.total_duration_ms, "
                 "  total_cost_micros = te_model_outcomes.total_cost_micros + excluded.total_cost_micros, "
                 "  updated_at_ms = excluded.updated_at_ms, "
                 "  last_effort = CASE WHEN excluded.last_effort != '' THEN excluded.last_effort ELSE te_model_outcomes.last_effort END;",
                 error);
    if (!st.valid())
        return false;
    st.bindText(1, profileId);
    st.bindText(2, agentId);
    st.bindText(3, model);
    st.bindText(4, role.trimmed().toLower());
    st.bindInt64(5, turnOk ? 1 : 0);
    st.bindInt64(6, turnOk ? 0 : 1);
    st.bindInt64(7, (hasVerify && verifyOk) ? 1 : 0);
    st.bindInt64(8, (hasVerify && !verifyOk) ? 1 : 0);
    st.bindInt64(9, qMax(0, repairTurns));
    st.bindInt64(10, qMax<qint64>(0, durationMs));
    st.bindInt64(11, qMax<qint64>(0, costMicros));
    st.bindInt64(12, QDateTime::currentMSecsSinceEpoch());
    st.bindText(13, effort);
    if (st.step() != SQLITE_DONE) {
        if (error) *error = db.lastError();
        return false;
    }
    return true;
}

bool ModelTelemetryStore::recordEffortOutcome(Database &db, const QString &profileId, const QString &agentId,
                                              const QString &model, const QString &role, const QString &effort,
                                              bool turnOk, bool hasVerify, bool verifyOk,
                                              int repairTurns, qint64 durationMs, qint64 costMicros,
                                              QString *error, qint64 recordedAtMs)
{
    const QString normRole = role.trimmed().toLower();
    const QString normEffort = effort.trimmed().isEmpty() ? QStringLiteral("default") : effort.trimmed().toLower();
    const qint64 ts = recordedAtMs > 0 ? recordedAtMs : QDateTime::currentMSecsSinceEpoch();

    // Expand-only N-1 compatibility (INV-11): keep te_model_outcomes updated alongside v4 table.
    if (!recordOutcome(db, profileId, agentId, model, normRole, turnOk, hasVerify, verifyOk,
                       repairTurns, durationMs, costMicros, error, normEffort)) {
        return false;
    }

    Statement st(db,
                 "INSERT INTO te_model_effort_outcomes("
                 "  profile_id, role, effort, agent_id, model, successes, failures, "
                 "  verify_pass, verify_fail, repair_turns, total_duration_ms, total_cost_micros, updated_at_ms"
                 ") VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13) "
                 "ON CONFLICT(profile_id, role, effort) DO UPDATE SET "
                 "  agent_id = excluded.agent_id, "
                 "  model = excluded.model, "
                 "  successes = te_model_effort_outcomes.successes + excluded.successes, "
                 "  failures = te_model_effort_outcomes.failures + excluded.failures, "
                 "  verify_pass = te_model_effort_outcomes.verify_pass + excluded.verify_pass, "
                 "  verify_fail = te_model_effort_outcomes.verify_fail + excluded.verify_fail, "
                 "  repair_turns = te_model_effort_outcomes.repair_turns + excluded.repair_turns, "
                 "  total_duration_ms = te_model_effort_outcomes.total_duration_ms + excluded.total_duration_ms, "
                 "  total_cost_micros = te_model_effort_outcomes.total_cost_micros + excluded.total_cost_micros, "
                 "  updated_at_ms = excluded.updated_at_ms;",
                 error);
    if (!st.valid())
        return false;
    st.bindText(1, profileId);
    st.bindText(2, normRole);
    st.bindText(3, normEffort);
    st.bindText(4, agentId);
    st.bindText(5, model);
    st.bindInt64(6, turnOk ? 1 : 0);
    st.bindInt64(7, turnOk ? 0 : 1);
    st.bindInt64(8, (hasVerify && verifyOk) ? 1 : 0);
    st.bindInt64(9, (hasVerify && !verifyOk) ? 1 : 0);
    st.bindInt64(10, qMax(0, repairTurns));
    st.bindInt64(11, qMax<qint64>(0, durationMs));
    st.bindInt64(12, qMax<qint64>(0, costMicros));
    st.bindInt64(13, ts);
    if (st.step() != SQLITE_DONE) {
        if (error) *error = db.lastError();
        return false;
    }
    return true;
}

QList<StoredModelOutcome> ModelTelemetryStore::loadOutcomes(const Database &db)
{
    QList<StoredModelOutcome> out;
    Statement st(db,
                 "SELECT profile_id, agent_id, model, role, successes, failures, "
                 "verify_pass, verify_fail, repair_turns, total_duration_ms, total_cost_micros, "
                 "COALESCE(last_effort, ''), updated_at_ms "
                 "FROM te_model_outcomes;");
    if (!st.valid())
        return out;
    while (st.step() == SQLITE_ROW) {
        StoredModelOutcome o;
        o.profileId = st.colText(0);
        o.agentId = st.colText(1);
        o.model = st.colText(2);
        o.role = st.colText(3);
        o.successes = int(st.colInt64(4));
        o.failures = int(st.colInt64(5));
        o.verifyPass = int(st.colInt64(6));
        o.verifyFail = int(st.colInt64(7));
        o.repairTurns = int(st.colInt64(8));
        o.totalDurationMs = st.colInt64(9);
        o.totalCostMicros = st.colInt64(10);
        o.lastEffort = st.colText(11);
        o.updatedAtMs = st.colInt64(12);
        out.append(std::move(o));
    }
    return out;
}

QList<StoredEffortOutcome> ModelTelemetryStore::loadEffortOutcomes(const Database &db, double halfLifeDays,
                                                                   qint64 nowMs)
{
    QList<StoredEffortOutcome> out;
    Statement st(db,
                 "SELECT profile_id, role, effort, agent_id, model, successes, failures, "
                 "verify_pass, verify_fail, repair_turns, total_duration_ms, total_cost_micros, updated_at_ms "
                 "FROM te_model_effort_outcomes;");
    if (!st.valid())
        return out;
    const qint64 refNow = nowMs > 0 ? nowMs : QDateTime::currentMSecsSinceEpoch();
    const double halfLifeMs = halfLifeDays > 0.0 ? (halfLifeDays * 86400000.0) : 0.0;
    while (st.step() == SQLITE_ROW) {
        StoredEffortOutcome o;
        o.profileId = st.colText(0);
        o.role = st.colText(1);
        o.effort = st.colText(2);
        o.agentId = st.colText(3);
        o.model = st.colText(4);
        o.successes = int(st.colInt64(5));
        o.failures = int(st.colInt64(6));
        o.verifyPass = int(st.colInt64(7));
        o.verifyFail = int(st.colInt64(8));
        o.repairTurns = int(st.colInt64(9));
        o.totalDurationMs = st.colInt64(10);
        o.totalCostMicros = st.colInt64(11);
        o.updatedAtMs = st.colInt64(12);
        const qint64 ageMs = qMax<qint64>(0, refNow - o.updatedAtMs);
        o.decayWeight = (halfLifeMs > 0.0 && ageMs > 0) ? std::pow(0.5, double(ageMs) / halfLifeMs) : 1.0;
        o.decayedSuccesses = double(o.successes) * o.decayWeight;
        o.decayedFailures = double(o.failures) * o.decayWeight;
        o.decayedVerifyPass = double(o.verifyPass) * o.decayWeight;
        o.decayedVerifyFail = double(o.verifyFail) * o.decayWeight;
        o.decayedRepairTurns = double(o.repairTurns) * o.decayWeight;
        out.append(std::move(o));
    }
    return out;
}

SavingsSummary ModelTelemetryStore::summarizeSavings(const Database &db, qint64 sinceMs)
{
    SavingsSummary sum;
    double savingsAccum = 0.0;
    Statement st(db,
                 "SELECT type, payload_json FROM ev_events "
                 "WHERE type IN ('router.decision_recorded', 'router.escalated') "
                 "AND recorded_at_ms >= ?1;");
    if (!st.valid())
        return sum;
    st.bindInt64(1, sinceMs);
    while (st.step() == SQLITE_ROW) {
        const QString type = st.colText(0);
        if (type == QLatin1String("router.escalated")) {
            ++sum.escalations;
            continue;
        }
        const QJsonDocument pd = QJsonDocument::fromJson(st.colText(1).toUtf8());
        if (pd.isObject()) {
            savingsAccum += pd.object().value(QStringLiteral("estimated_savings_pct")).toDouble(0.0);
            ++sum.decisions;
        }
    }
    if (sum.decisions > 0)
        sum.avgSavingsPct = savingsAccum / double(sum.decisions);
    return sum;
}

} // namespace zabot::store
