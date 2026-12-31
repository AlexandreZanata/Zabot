#include "ModelScoringEngine.h"

#include "AgentRouter.h"
#include "../i18n/Translator.h"

#include <QRegularExpression>

#include <algorithm>
#include <cmath>

namespace zabot::router {

namespace {

struct ProfileWeights {
    double wQuality = 2.0;
    double wCost = 1.0;
    double wTime = 0.5;
    double minQuality = 0.50;
    double warmBonus = 0.08;
    double divBonus = 0.15;
    double freeBonus = 0.0;
};

ProfileWeights weightsFor(AutoProfile p, const QString &role)
{
    const QString r = role.trimmed().toLower();
    switch (p) {
    case AutoProfile::FreeFirst:
        return { 1.0, 6.0, 0.25, 0.30, 0.08, 0.15, 2.5 };
    case AutoProfile::Value:
        return { 2.6, 2.0, 0.40, 0.32, 0.08, 0.15, 0.20 };
    case AutoProfile::Balanced:
        return { 2.0, 1.0, 0.80, 0.32, 0.10, 0.15, 0.0 };
    case AutoProfile::Performance:
        return { 5.0, 0.15, 0.20, 0.40, 0.05, 0.20, 0.0 };
    case AutoProfile::Fastest:
        return { 1.2, 0.50, 3.00, 0.28, 0.25, 0.10, 0.0 };
    case AutoProfile::BudgetGuard:
        if (r == QLatin1String("orchestrator") || r == QLatin1String("plan") || r == QLatin1String("review"))
            return { 4.2, 0.35, 0.25, 0.45, 0.05, 0.25, 0.0 };
        return { 2.2, 3.50, 0.40, 0.30, 0.08, 0.15, 1.0 };
    }
    return { 2.0, 1.0, 0.80, 0.32, 0.08, 0.15, 0.0 };
}

EffortMultipliers baseCurve(const QString &effort)
{
    if (effort == QLatin1String("none"))    return { 0.72, 0.25, 0.25 };
    if (effort == QLatin1String("minimal")) return { 0.78, 0.35, 0.35 };
    if (effort == QLatin1String("low"))     return { 0.87, 0.55, 0.55 };
    if (effort == QLatin1String("high"))    return { 1.08, 1.85, 1.80 };
    if (effort == QLatin1String("xhigh"))   return { 1.14, 3.20, 3.10 };
    if (effort == QLatin1String("max"))     return { 1.18, 5.00, 4.60 };
    return { 1.00, 1.00, 1.00 }; // medium / default
}

BenchmarkScale defaultScaleFor(const QString &metric)
{
    if (metric == QLatin1String("aa_intelligence"))    return { 0.08, 0.60 };
    if (metric == QLatin1String("aa_coding_agent"))    return { 0.15, 0.85 };
    if (metric == QLatin1String("terminal_bench"))     return { 0.25, 0.85 };
    if (metric == QLatin1String("swe_bench_verified")) return { 0.35, 0.92 };
    if (metric == QLatin1String("swe_bench_pro"))      return { 0.30, 0.95 };
    if (metric == QLatin1String("live_code_bench"))    return { 0.20, 0.90 };
    if (metric == QLatin1String("aider_polyglot"))     return { 0.20, 0.90 };
    if (metric == QLatin1String("bfcl"))               return { 0.30, 0.95 };
    if (metric == QLatin1String("reasoning"))          return { 0.20, 0.90 };
    return { 0.0, 1.0 };
}

} // namespace

QString autoProfileName(AutoProfile p)
{
    switch (p) {
    case AutoProfile::FreeFirst: return QStringLiteral("free_first");
    case AutoProfile::Value: return QStringLiteral("value");
    case AutoProfile::Balanced: return QStringLiteral("balanced");
    case AutoProfile::Performance: return QStringLiteral("performance");
    case AutoProfile::Fastest: return QStringLiteral("fastest");
    case AutoProfile::BudgetGuard: return QStringLiteral("budget_guard");
    }
    return QStringLiteral("value");
}

AutoProfile parseAutoProfile(const QString &text, AutoProfile fallback)
{
    const QString t = text.trimmed().toLower();
    if (t == QLatin1String("free_first") || t == QLatin1String("free")) return AutoProfile::FreeFirst;
    if (t == QLatin1String("value") || t == QLatin1String("cost_benefit")) return AutoProfile::Value;
    if (t == QLatin1String("balanced")) return AutoProfile::Balanced;
    if (t == QLatin1String("performance") || t == QLatin1String("best")) return AutoProfile::Performance;
    if (t == QLatin1String("fastest") || t == QLatin1String("speed")) return AutoProfile::Fastest;
    if (t == QLatin1String("budget_guard") || t == QLatin1String("budget")) return AutoProfile::BudgetGuard;
    return fallback;
}

QJsonObject CandidateScore::toJson() const
{
    QJsonObject o;
    o.insert(QStringLiteral("profile"), profileId);
    o.insert(QStringLiteral("agent"), agent);
    if (!model.isEmpty()) o.insert(QStringLiteral("model"), model);
    o.insert(QStringLiteral("effort"), effort);
    if (!catalogId.isEmpty()) o.insert(QStringLiteral("catalog_id"), catalogId);
    o.insert(QStringLiteral("billing_mode"), billingMode);
    o.insert(QStringLiteral("score"), score);
    o.insert(QStringLiteral("raw_prior"), rawPrior);
    o.insert(QStringLiteral("trust_weight"), trustWeight);
    o.insert(QStringLiteral("q_prior"), qPrior);
    o.insert(QStringLiteral("q_local"), qLocal);
    o.insert(QStringLiteral("q_eff"), qEff);
    o.insert(QStringLiteral("local_samples"), localSamples);
    o.insert(QStringLiteral("quality_effort_factor"), qualityEffortFactor);
    o.insert(QStringLiteral("cost_multiplier"), costMultiplier);
    o.insert(QStringLiteral("time_multiplier"), timeMultiplier);
    o.insert(QStringLiteral("effective_cost"), effectiveCost);
    o.insert(QStringLiteral("effective_time_s"), effectiveTimeS);
    o.insert(QStringLiteral("quota_headroom"), quotaHeadroom);
    o.insert(QStringLiteral("warm"), warm);
    o.insert(QStringLiteral("passed_min_quality"), passedMinQuality);
    return o;
}

QJsonObject RoutingDecision::toJson() const
{
    QJsonObject o;
    o.insert(QStringLiteral("found"), found);
    o.insert(QStringLiteral("selected_profile"), selectedProfile);
    o.insert(QStringLiteral("selected_agent"), selectedAgent);
    if (!selectedModel.isEmpty()) o.insert(QStringLiteral("selected_model"), selectedModel);
    o.insert(QStringLiteral("selected_effort"), selectedEffort);
    if (!catalogId.isEmpty()) o.insert(QStringLiteral("catalog_id"), catalogId);
    o.insert(QStringLiteral("billing_mode"), billingMode);
    o.insert(QStringLiteral("auto_profile"), autoProfileName(autoProfile));
    o.insert(QStringLiteral("role"), role);
    o.insert(QStringLiteral("score"), score);
    o.insert(QStringLiteral("raw_prior"), rawPrior);
    o.insert(QStringLiteral("trust_weight"), trustWeight);
    o.insert(QStringLiteral("q_prior"), qPrior);
    o.insert(QStringLiteral("q_local"), qLocal);
    o.insert(QStringLiteral("q_eff"), qEff);
    o.insert(QStringLiteral("local_samples"), localSamples);
    o.insert(QStringLiteral("quality_effort_factor"), qualityEffortFactor);
    o.insert(QStringLiteral("cost_multiplier"), costMultiplier);
    o.insert(QStringLiteral("time_multiplier"), timeMultiplier);
    o.insert(QStringLiteral("effective_cost"), effectiveCost);
    o.insert(QStringLiteral("effective_time_s"), effectiveTimeS);
    o.insert(QStringLiteral("quota_headroom"), quotaHeadroom);
    o.insert(QStringLiteral("estimated_savings_pct"), estimatedSavingsPct);
    o.insert(QStringLiteral("warm"), warm);
    o.insert(QStringLiteral("reason"), reason);
    o.insert(QStringLiteral("attributions"), QJsonArray::fromStringList(attributions));
    QJsonArray rk;
    for (const CandidateScore &cs : ranking)
        rk.append(cs.toJson());
    o.insert(QStringLiteral("ranking"), rk);
    return o;
}

QHash<QString, double> ModelScoringEngine::roleWeights(const QString &role)
{
    const QString r = role.trimmed().toLower();
    if (r == QLatin1String("orchestrator") || r == QLatin1String("plan")) {
        return { { QStringLiteral("aa_intelligence"), 0.30 },
                 { QStringLiteral("bfcl"), 0.35 },
                 { QStringLiteral("reasoning"), 0.25 },
                 { QStringLiteral("aa_coding_agent"), 0.10 } };
    }
    if (r == QLatin1String("algorithm") || r == QLatin1String("hard_logic")) {
        return { { QStringLiteral("live_code_bench"), 0.45 },
                 { QStringLiteral("reasoning"), 0.30 },
                 { QStringLiteral("aa_intelligence"), 0.15 },
                 { QStringLiteral("swe_bench_verified"), 0.10 } };
    }
    if (r == QLatin1String("terminal") || r == QLatin1String("test")) {
        return { { QStringLiteral("terminal_bench"), 0.40 },
                 { QStringLiteral("bfcl"), 0.25 },
                 { QStringLiteral("swe_bench_verified"), 0.20 },
                 { QStringLiteral("aa_coding_agent"), 0.15 } };
    }
    if (r == QLatin1String("review")) {
        return { { QStringLiteral("reasoning"), 0.30 },
                 { QStringLiteral("aa_intelligence"), 0.25 },
                 { QStringLiteral("swe_bench_verified"), 0.20 },
                 { QStringLiteral("aider_polyglot"), 0.15 },
                 { QStringLiteral("bfcl"), 0.10 } };
    }
    if (r == QLatin1String("repair") || r == QLatin1String("fast_edit")) {
        return { { QStringLiteral("aider_polyglot"), 0.30 },
                 { QStringLiteral("swe_bench_verified"), 0.25 },
                 { QStringLiteral("terminal_bench"), 0.25 },
                 { QStringLiteral("bfcl"), 0.20 } };
    }
    if (r == QLatin1String("research")) {
        return { { QStringLiteral("aa_intelligence"), 0.40 },
                 { QStringLiteral("reasoning"), 0.35 },
                 { QStringLiteral("bfcl"), 0.25 } };
    }
    if (r == QLatin1String("integrate")) {
        return { { QStringLiteral("terminal_bench"), 0.35 },
                 { QStringLiteral("aider_polyglot"), 0.25 },
                 { QStringLiteral("bfcl"), 0.25 },
                 { QStringLiteral("swe_bench_verified"), 0.15 } };
    }
    // Default: implement (repository-scale software engineering).
    return { { QStringLiteral("swe_bench_verified"), 0.30 },
             { QStringLiteral("aa_coding_agent"), 0.25 },
             { QStringLiteral("aider_polyglot"), 0.25 },
             { QStringLiteral("terminal_bench"), 0.10 },
             { QStringLiteral("live_code_bench"), 0.10 } };
}

QString ModelScoringEngine::outcomeKey(const QString &profileId, const QString &role)
{
    return profileId + QLatin1Char('|') + role.trimmed().toLower();
}

QString ModelScoringEngine::effortOutcomeKey(const QString &profileId, const QString &role, const QString &effort)
{
    const QString ef = effort.trimmed().isEmpty() ? QStringLiteral("default") : normalizeEffort(effort);
    return profileId + QLatin1Char('|') + role.trimmed().toLower() + QLatin1Char('|') + ef;
}

void ModelScoringEngine::setBillingOverride(const QString &profileId, const BillingInfo &billing)
{
    m_billingOverrides.insert(profileId, billing);
}

void ModelScoringEngine::setLocalStats(const QString &profileId, const QString &role, const LocalModelStats &stats)
{
    m_outcomes.insert(outcomeKey(profileId, role), stats);
}

void ModelScoringEngine::setLocalEffortStats(const QString &profileId, const QString &role,
                                             const QString &effort, const LocalModelStats &stats)
{
    m_effortOutcomes.insert(effortOutcomeKey(profileId, role, effort), stats);
}

void ModelScoringEngine::recordLocalOutcome(const QString &profileId, const QString &role,
                                            bool turnOk, bool hasVerify, bool verifyOk,
                                            int repairTurns, qint64 durationMs, qint64 costMicros)
{
    LocalModelStats &st = m_outcomes[outcomeKey(profileId, role)];
    if (turnOk) ++st.turnsOk; else ++st.turnsFailed;
    if (hasVerify) {
        if (verifyOk) ++st.verifyPass; else ++st.verifyFail;
    }
    if (repairTurns > 0) st.repairTurns += repairTurns;
    if (durationMs > 0) st.totalDurationMs += durationMs;
    if (costMicros > 0) st.totalCostMicros += costMicros;
}

void ModelScoringEngine::recordLocalEffortOutcome(const QString &profileId, const QString &role,
                                                  const QString &effort, bool turnOk, bool hasVerify,
                                                  bool verifyOk, int repairTurns, qint64 durationMs,
                                                  qint64 costMicros)
{
    recordLocalOutcome(profileId, role, turnOk, hasVerify, verifyOk, repairTurns, durationMs, costMicros);
    LocalModelStats &st = m_effortOutcomes[effortOutcomeKey(profileId, role, effort)];
    if (turnOk) ++st.turnsOk; else ++st.turnsFailed;
    if (hasVerify) {
        if (verifyOk) ++st.verifyPass; else ++st.verifyFail;
    }
    if (repairTurns > 0) st.repairTurns += repairTurns;
    if (durationMs > 0) st.totalDurationMs += durationMs;
    if (costMicros > 0) st.totalCostMicros += costMicros;
}

LocalModelStats ModelScoringEngine::localStats(const QString &profileId, const QString &role) const
{
    return m_outcomes.value(outcomeKey(profileId, role));
}

LocalModelStats ModelScoringEngine::localEffortStats(const QString &profileId, const QString &role,
                                                     const QString &effort) const
{
    const QString key = effortOutcomeKey(profileId, role, effort);
    if (m_effortOutcomes.contains(key)) {
        const LocalModelStats st = m_effortOutcomes.value(key);
        if (st.totalSamples() > 0 || st.totalSamplesF() > 0.0)
            return st;
    }
    return localStats(profileId, role);
}

bool ModelScoringEngine::matchAllowPattern(const QString &pattern, const QString &candidate)
{
    const QString pat = pattern.trimmed().toLower();
    const QString cand = candidate.trimmed().toLower();
    if (pat.isEmpty() || pat == QLatin1String("*"))
        return true;
    const QString rx = QStringLiteral("^") + QRegularExpression::escape(pat)
                                                 .replace(QStringLiteral("\\*"), QStringLiteral(".*"))
                                                 .replace(QStringLiteral("\\?"), QStringLiteral(".")) +
                       QStringLiteral("$");
    return QRegularExpression(rx).match(cand).hasMatch();
}

bool ModelScoringEngine::isModelAllowed(const QStringList &allowlist, const ProfileEntry &entry) const
{
    if (allowlist.isEmpty())
        return true;
    const ModelEntry *m = m_catalog.resolve(entry.profile.agent, entry.profile.model);
    QStringList names{ entry.profile.id, entry.profile.model,
                       entry.profile.agent + QLatin1Char('/') + entry.profile.model };
    if (m) {
        names << m->id;
        names << m->aliases;
    }
    for (const QString &pat : allowlist) {
        for (const QString &name : names) {
            if (!name.isEmpty() && matchAllowPattern(pat, name))
                return true;
        }
    }
    return false;
}

QString ModelScoringEngine::normalizeEffort(const QString &effort)
{
    const QString e = effort.trimmed().toLower();
    if (e == QLatin1String("none") || e == QLatin1String("off")) return QStringLiteral("none");
    if (e == QLatin1String("minimal")) return QStringLiteral("minimal");
    if (e == QLatin1String("low")) return QStringLiteral("low");
    if (e == QLatin1String("high")) return QStringLiteral("high");
    if (e == QLatin1String("xhigh") || e == QLatin1String("extra_high") || e == QLatin1String("extra-high"))
        return QStringLiteral("xhigh");
    if (e == QLatin1String("max")) return QStringLiteral("max");
    if (e == QLatin1String("default")) return QStringLiteral("default");
    return QStringLiteral("medium");
}

double ModelScoringEngine::harmonizeBenchmarkScore(const QString &metric, double rawScore,
                                                   const QHash<QString, BenchmarkScale> &catalogScales)
{
    const BenchmarkScale sc = catalogScales.contains(metric)
        ? catalogScales.value(metric)
        : defaultScaleFor(metric);
    const double span = sc.frontier - sc.floor;
    if (span <= 1e-6)
        return std::clamp(rawScore, 0.05, 1.0);
    const double t = (rawScore - sc.floor) / span;
    return std::clamp(0.10 + t * 0.88, 0.05, 1.0);
}

QStringList ModelScoringEngine::defaultEffortLevels()
{
    return { QStringLiteral("minimal"), QStringLiteral("low"), QStringLiteral("medium"),
             QStringLiteral("high"), QStringLiteral("xhigh"), QStringLiteral("max") };
}

EffortMultipliers ModelScoringEngine::effortMultipliers(const ModelEntry *model, const QString &effort)
{
    const QString reqEf = normalizeEffort(effort.isEmpty() && model ? model->defaultEffort : effort);
    const QString baseEf = normalizeEffort(model ? model->defaultEffort : QStringLiteral("medium"));
    const EffortMultipliers reqC = baseCurve(reqEf);
    const EffortMultipliers baseC = baseCurve(baseEf);

    EffortMultipliers out;
    out.qualityFactor = reqC.qualityFactor / qMax(0.1, baseC.qualityFactor);
    out.costMultiplier = reqC.costMultiplier / qMax(0.05, baseC.costMultiplier);
    out.timeMultiplier = reqC.timeMultiplier / qMax(0.05, baseC.timeMultiplier);

    if (model && model->effortOverrides.contains(reqEf)) {
        const EffortOverride &ov = model->effortOverrides.value(reqEf);
        if (ov.qualityFactor >= 0.0) out.qualityFactor = ov.qualityFactor;
        if (ov.costMultiplier >= 0.0) out.costMultiplier = ov.costMultiplier;
        if (ov.timeMultiplier >= 0.0) out.timeMultiplier = ov.timeMultiplier;
    }
    return out;
}

QStringList ModelScoringEngine::candidateEfforts(const ProfileEntry &entry, const ModelEntry *model,
                                                 const AutoConfig &cfg) const
{
    // Models probed with no configurable effort (["default"]) stay a single candidate (ADR-0019).
    if (model && model->supportedEfforts.size() == 1
        && normalizeEffort(model->supportedEfforts.first()) == QLatin1String("default")) {
        return { QStringLiteral("default") };
    }
    const QString fixed = entry.profile.effort.trimmed().toLower();
    if (!fixed.isEmpty() && fixed != QLatin1String("auto") && fixed != QLatin1String("default"))
        return { normalizeEffort(fixed) };
    if (!cfg.considerEffort)
        return { normalizeEffort(model ? model->defaultEffort : QStringLiteral("medium")) };

    QStringList pool = !cfg.allowedEfforts.isEmpty()
        ? cfg.allowedEfforts
        : (model && !model->supportedEfforts.isEmpty() ? model->supportedEfforts : defaultEffortLevels());
    QStringList clean;
    for (const QString &ef : pool) {
        const QString n = normalizeEffort(ef);
        if (n == QLatin1String("default") && pool.size() > 1)
            continue;
        if (model && !model->supportedEfforts.isEmpty() && !model->supportedEfforts.contains(n))
            continue;
        if (!clean.contains(n))
            clean << n;
    }
    if (clean.isEmpty())
        clean << (model && !model->supportedEfforts.isEmpty() ? normalizeEffort(model->supportedEfforts.first()) : QStringLiteral("medium"));
    return clean;
}

double ModelScoringEngine::rolePriorQuality(const ModelEntry *model, const QString &role,
                                            const QString &effort, bool harmonize,
                                            double *outRaw, double *outTrust) const
{
    const double trust = m_catalog.sourceTrustFor(model);
    if (outTrust) *outTrust = trust;
    if (!model || model->benchmarks.isEmpty()) {
        const EffortMultipliers mult = effortMultipliers(model, effort);
        const double raw = std::clamp(0.45 * mult.qualityFactor, 0.05, 1.0);
        if (outRaw) *outRaw = raw;
        return harmonize ? std::clamp(trust * raw + (1.0 - trust) * 0.50, 0.05, 1.0) : raw;
    }
    const QString effInput = (effort.isEmpty() || effort == QLatin1String("default"))
        ? (model->defaultEffort.isEmpty() ? QStringLiteral("medium") : model->defaultEffort)
        : effort;
    const QString normEf = normalizeEffort(effInput);
    const auto ovIt = model->effortOverrides.constFind(normEf);
    const EffortOverride *ov = (ovIt != model->effortOverrides.constEnd()) ? &ovIt.value() : nullptr;
    const EffortMultipliers mult = effortMultipliers(model, normEf);

    auto scoreFor = [&](const QString &key, bool *found, bool useHarmonize) -> double {
        double base = 0.0;
        if (ov && ov->benchmarks.contains(key)) {
            *found = true;
            base = ov->benchmarks.value(key);
        } else if (model->benchmarks.contains(key)) {
            *found = true;
            base = model->benchmarks.value(key);
            if (!useHarmonize)
                return std::clamp(base * mult.qualityFactor, 0.05, 1.0);
        } else {
            *found = false;
            return 0.0;
        }
        if (useHarmonize) {
            const double scaled = harmonizeBenchmarkScore(key, base, m_catalog.benchmarkScales());
            const bool isOverride = (ov && ov->benchmarks.contains(key));
            return std::clamp(isOverride ? scaled : (scaled * mult.qualityFactor), 0.05, 1.0);
        }
        return std::clamp(base, 0.05, 1.0);
    };

    const QHash<QString, double> weights = roleWeights(role);
    double sumW = 0.0;
    double sumRaw = 0.0;
    double sumHarm = 0.0;
    for (auto it = weights.constBegin(); it != weights.constEnd(); ++it) {
        bool ok = false;
        const double sr = scoreFor(it.key(), &ok, false);
        if (ok) {
            sumW += it.value();
            sumRaw += it.value() * sr;
            sumHarm += it.value() * scoreFor(it.key(), &ok, true);
        }
    }
    if (sumW <= 0.0) {
        double totalRaw = 0.0;
        double totalHarm = 0.0;
        int cnt = 0;
        for (auto it = model->benchmarks.constBegin(); it != model->benchmarks.constEnd(); ++it) {
            bool ok = false;
            totalRaw += scoreFor(it.key(), &ok, false);
            if (ok) {
                totalHarm += scoreFor(it.key(), &ok, true);
                ++cnt;
            }
        }
        const double rawAvg = cnt > 0 ? std::clamp(totalRaw / double(cnt), 0.05, 1.0) : 0.45;
        const double harmAvg = cnt > 0 ? std::clamp(totalHarm / double(cnt), 0.05, 1.0) : 0.45;
        if (outRaw) *outRaw = rawAvg;
        return harmonize ? std::clamp(trust * harmAvg + (1.0 - trust) * 0.50, 0.05, 1.0) : rawAvg;
    }
    const double rawRes = std::clamp(sumRaw / sumW, 0.05, 1.0);
    const double harmRes = std::clamp(sumHarm / sumW, 0.05, 1.0);
    if (outRaw) *outRaw = rawRes;
    return harmonize ? std::clamp(trust * harmRes + (1.0 - trust) * 0.50, 0.05, 1.0) : rawRes;
}

double ModelScoringEngine::localPosteriorQuality(const LocalModelStats &st)
{
    const double tOk = st.effTurnsOk >= 0.0 ? st.effTurnsOk : double(st.turnsOk);
    const double tFail = st.effTurnsFailed >= 0.0 ? st.effTurnsFailed : double(st.turnsFailed);
    const double vPass = st.effVerifyPass >= 0.0 ? st.effVerifyPass : double(st.verifyPass);
    const double vFail = st.effVerifyFail >= 0.0 ? st.effVerifyFail : double(st.verifyFail);
    const double rep = st.effRepairTurns >= 0.0 ? st.effRepairTurns : double(st.repairTurns);
    const double turnRate = (tOk + 1.0) / (tOk + tFail + 2.0);
    const double verTotal = vPass + vFail;
    const double verifyRate = verTotal > 0.0 ? ((vPass + 1.0) / (verTotal + 2.0)) : turnRate;
    const double repairRatio = verTotal > 0.0 ? (rep / verTotal) : 0.0;
    const double repairFactor = 1.0 / (1.0 + 0.4 * repairRatio);
    return std::clamp(0.35 * turnRate + 0.65 * verifyRate * repairFactor, 0.05, 1.0);
}

double ModelScoringEngine::effectiveCost(const ModelEntry *model, const QString &profileId,
                                         double quotaHeadroom, const QString &effort) const
{
    const double headroom = std::clamp(quotaHeadroom, 0.0, 1.0);
    const BillingInfo billing = m_billingOverrides.contains(profileId)
        ? m_billingOverrides.value(profileId)
        : (model ? model->billing : BillingInfo());
    const double verbosity = model ? qMax(0.5, model->speed.verbosityFactor) : 1.0;
    const EffortMultipliers mult = effortMultipliers(model, effort);

    if (billing.mode == QLatin1String("free"))
        return 0.0;

    if (billing.mode == QLatin1String("subscription")) {
        const double base = billing.relativeWeight >= 0.0
            ? billing.relativeWeight
            : (billing.monthlyCostUsd / qMax(1.0, billing.estTurnsPerWindow / 10.0));
        // Quota backpressure + effort thinking-token multiplier (ADR-0018).
        return (base * mult.costMultiplier) / qMax(0.05, headroom);
    }

    // Pay-as-you-go: blended input/output USD per 1M tokens adjusted by verbosity, effort & headroom.
    const double blended = (billing.inputPer1mUsd * 0.75 + billing.outputPer1mUsd * 0.25) * verbosity;
    return (blended * mult.costMultiplier / 5.0) * (1.0 + (1.0 - headroom) * 0.5);
}

double ModelScoringEngine::effectiveTimeSeconds(const ModelEntry *model, double liveTtftMsAvg,
                                                const QString &effort)
{
    const QString normEf = normalizeEffort(effort.isEmpty() && model ? model->defaultEffort : effort);
    const auto ovIt = model ? model->effortOverrides.constFind(normEf) : QHash<QString, EffortOverride>::const_iterator();
    const EffortOverride *ov = (model && ovIt != model->effortOverrides.constEnd()) ? &ovIt.value() : nullptr;
    const EffortMultipliers mult = effortMultipliers(model, normEf);

    const double baseTtft = liveTtftMsAvg > 0.0
        ? liveTtftMsAvg
        : (ov && ov->ttftMs > 0.0 ? ov->ttftMs
           : (model && model->speed.ttftMs > 0.0 ? model->speed.ttftMs : 1200.0));
    const double baseTps = (ov && ov->outputTps > 1.0)
        ? ov->outputTps
        : ((model && model->speed.outputTps > 1.0) ? model->speed.outputTps : 60.0);
    // Assume ~800 output tokens for a typical coding turn, scaled by reasoning effort time multiplier.
    return qMax(0.1, ((baseTtft / 1000.0) + (800.0 / baseTps)) * mult.timeMultiplier);
}

CandidateScore ModelScoringEngine::evaluateEntry(const ProfileEntry &entry, const AgentStats &rt,
                                                 const QString &role, const AutoConfig &cfg,
                                                 bool diverseFromPreferred,
                                                 const QString &effortOverride) const
{
    const ModelEntry *model = m_catalog.resolve(entry.profile.agent, entry.profile.model);
    const QString chosenEffort = normalizeEffort(
        !effortOverride.isEmpty() ? effortOverride
        : (!entry.profile.effort.isEmpty() && entry.profile.effort != QLatin1String("auto")
           ? entry.profile.effort
           : (model ? model->defaultEffort : QStringLiteral("medium"))));
    const EffortMultipliers mult = effortMultipliers(model, chosenEffort);

    const BillingInfo billing = m_billingOverrides.contains(entry.profile.id)
        ? m_billingOverrides.value(entry.profile.id)
        : (model ? model->billing : BillingInfo());
    const LocalModelStats loc = localEffortStats(entry.profile.id, role, chosenEffort);
    const ProfileWeights w = weightsFor(cfg.profile, role);
    const double minQ = cfg.minQuality >= 0.0 ? cfg.minQuality : w.minQuality;

    CandidateScore cs;
    cs.profileId = entry.profile.id;
    cs.agent = entry.profile.agent;
    cs.model = entry.profile.model;
    cs.effort = chosenEffort;
    cs.catalogId = model ? model->id : QString();
    cs.billingMode = billing.mode.isEmpty() ? QStringLiteral("payg") : billing.mode;
    cs.qualityEffortFactor = mult.qualityFactor;
    cs.costMultiplier = mult.costMultiplier;
    cs.timeMultiplier = mult.timeMultiplier;
    cs.qPrior = rolePriorQuality(model, role, chosenEffort, cfg.harmonizeBenchmarks,
                                 &cs.rawPrior, &cs.trustWeight);
    const double nEff = loc.totalSamplesF();
    cs.localSamples = loc.totalSamples();
    cs.qLocal = nEff > 0.0 ? localPosteriorQuality(loc) : cs.qPrior;
    const double k = qMax(1.0, cfg.bayesianPriorStrength);
    const double alpha = nEff / (nEff + k);
    cs.qEff = (1.0 - alpha) * cs.qPrior + alpha * cs.qLocal;
    cs.quotaHeadroom = rt.quotaHeadroom;
    cs.warm = rt.warm;
    cs.effectiveCost = effectiveCost(model, entry.profile.id, rt.quotaHeadroom, chosenEffort);
    cs.effectiveTimeS = effectiveTimeSeconds(model, rt.ttftMsAvg, chosenEffort);
    cs.passedMinQuality = (cs.qEff >= minQ);

    double s = w.wQuality * std::log(qMax(0.05, cs.qEff))
               - w.wCost * std::log(1.0 + qMax(0.0, cs.effectiveCost))
               - w.wTime * std::log(1.0 + qMax(0.0, cs.effectiveTimeS));
    if (cs.warm)
        s += w.warmBonus;
    if (diverseFromPreferred)
        s += w.divBonus;
    if (cs.billingMode == QLatin1String("free") && cs.passedMinQuality && cs.quotaHeadroom >= 0.10)
        s += w.freeBonus;
    if (cfg.spreadBusyLoad && rt.busySessions > 0)
        s -= 0.45 * double(rt.busySessions);
    if (!cs.passedMinQuality)
        s -= 10.0;
    cs.score = s;
    return cs;
}

RoutingDecision ModelScoringEngine::rankAndSelect(const QList<const ProfileEntry *> &eligibleEntries,
                                                  const QHash<QString, AgentStats> &runtimeStats,
                                                  const QString &role,
                                                  const AutoConfig &cfg,
                                                  const QStringList &preferredProvidersForDiversity) const
{
    RoutingDecision dec;
    dec.autoProfile = cfg.profile;
    dec.role = role;

    double maxCost = 0.0;
    QStringList usedSourceIds;
    for (const ProfileEntry *entry : eligibleEntries) {
        if (!entry || !isModelAllowed(cfg.allowedModels, *entry))
            continue;
        const AgentStats rt = runtimeStats.value(entry->profile.id);
        const bool diverse = !preferredProvidersForDiversity.isEmpty()
            && !preferredProvidersForDiversity.contains(entry->profile.agent);
        const ModelEntry *m = m_catalog.resolve(entry->profile.agent, entry->profile.model);
        if (m) {
            for (const QString &sid : m->sourceIds) {
                if (!usedSourceIds.contains(sid))
                    usedSourceIds << sid;
            }
        }
        const QStringList efforts = candidateEfforts(*entry, m, cfg);
        for (const QString &ef : efforts) {
            CandidateScore cs = evaluateEntry(*entry, rt, role, cfg, diverse, ef);
            maxCost = qMax(maxCost, cs.effectiveCost);
            dec.ranking.append(std::move(cs));
        }
    }

    if (dec.ranking.isEmpty()) {
        dec.reason = i18n::tr("router.no_candidate", { role });
        return dec;
    }

    std::sort(dec.ranking.begin(), dec.ranking.end(), [](const CandidateScore &a, const CandidateScore &b) {
        if (a.passedMinQuality != b.passedMinQuality)
            return a.passedMinQuality;
        if (std::abs(a.score - b.score) > 1e-9)
            return a.score > b.score;
        if (a.profileId != b.profileId)
            return a.profileId < b.profileId;
        return a.effort < b.effort;
    });

    const CandidateScore &best = dec.ranking.first();
    dec.found = true;
    dec.selectedProfile = best.profileId;
    dec.selectedAgent = best.agent;
    dec.selectedModel = best.model;
    dec.selectedEffort = best.effort;
    dec.catalogId = best.catalogId;
    dec.billingMode = best.billingMode;
    dec.score = best.score;
    dec.rawPrior = best.rawPrior;
    dec.trustWeight = best.trustWeight;
    dec.qPrior = best.qPrior;
    dec.qLocal = best.qLocal;
    dec.qEff = best.qEff;
    dec.localSamples = best.localSamples;
    dec.qualityEffortFactor = best.qualityEffortFactor;
    dec.costMultiplier = best.costMultiplier;
    dec.timeMultiplier = best.timeMultiplier;
    dec.effectiveCost = best.effectiveCost;
    dec.effectiveTimeS = best.effectiveTimeS;
    dec.quotaHeadroom = best.quotaHeadroom;
    dec.warm = best.warm;
    dec.estimatedSavingsPct = maxCost > 0.0
        ? std::clamp(((maxCost - best.effectiveCost) / maxCost) * 100.0, 0.0, 100.0)
        : 0.0;
    dec.attributions = m_catalog.attributionsFor(usedSourceIds);
    dec.reason = i18n::tr("router.selected_reason",
                          { best.profileId + QLatin1Char('@') + best.effort,
                            autoProfileName(cfg.profile),
                            role,
                            QString::number(best.qEff, 'f', 2),
                            QString::number(best.effectiveCost, 'f', 2),
                            QString::number(dec.estimatedSavingsPct, 'f', 0) });
    return dec;
}

RoutingDecision ModelScoringEngine::selectEscalation(const QList<const ProfileEntry *> &eligibleEntries,
                                                     const QHash<QString, AgentStats> &runtimeStats,
                                                     const QString &role,
                                                     const QString &currentProfileId,
                                                     const AutoConfig &cfg,
                                                     const ProfileEntry *currentEntry,
                                                     const QString &currentEffort) const
{
    double currentQ = -1.0;
    if (currentEntry) {
        currentQ = evaluateEntry(*currentEntry, runtimeStats.value(currentProfileId), role, cfg, false, currentEffort).qEff;
    } else {
        for (const ProfileEntry *entry : eligibleEntries) {
            if (entry && entry->profile.id == currentProfileId) {
                currentQ = evaluateEntry(*entry, runtimeStats.value(currentProfileId), role, cfg, false, currentEffort).qEff;
                break;
            }
        }
    }
    if (currentQ < 0.0)
        currentQ = 0.45;

    QList<CandidateScore> stronger;
    QStringList usedSourceIds;
    QList<const ProfileEntry *> searchPool = eligibleEntries;
    if (currentEntry && cfg.considerEffort && !searchPool.contains(currentEntry))
        searchPool.prepend(currentEntry);

    for (const ProfileEntry *entry : searchPool) {
        if (!entry || !isModelAllowed(cfg.allowedModels, *entry))
            continue;
        const ModelEntry *m = m_catalog.resolve(entry->profile.agent, entry->profile.model);
        const QStringList efforts = candidateEfforts(*entry, m, cfg);
        for (const QString &ef : efforts) {
            if (entry->profile.id == currentProfileId && !currentEffort.isEmpty() && ef == normalizeEffort(currentEffort))
                continue;
            if (entry->profile.id == currentProfileId && !cfg.considerEffort)
                continue;
            CandidateScore cs = evaluateEntry(*entry, runtimeStats.value(entry->profile.id), role, cfg, false, ef);
            if (cs.qEff > currentQ + 0.01) {
                if (m) {
                    for (const QString &sid : m->sourceIds) {
                        if (!usedSourceIds.contains(sid))
                            usedSourceIds << sid;
                    }
                }
                stronger.append(std::move(cs));
            }
        }
    }

    RoutingDecision dec;
    dec.autoProfile = cfg.profile;
    dec.role = role;
    if (stronger.isEmpty()) {
        dec.reason = i18n::tr("router.no_escalation", { currentProfileId, role });
        return dec;
    }

    // Climb economically: lowest effective cost first, then higher qEff.
    std::sort(stronger.begin(), stronger.end(), [](const CandidateScore &a, const CandidateScore &b) {
        if (std::abs(a.effectiveCost - b.effectiveCost) > 1e-6)
            return a.effectiveCost < b.effectiveCost;
        return a.qEff > b.qEff;
    });

    const CandidateScore &next = stronger.first();
    dec.found = true;
    dec.selectedProfile = next.profileId;
    dec.selectedAgent = next.agent;
    dec.selectedModel = next.model;
    dec.selectedEffort = next.effort;
    dec.catalogId = next.catalogId;
    dec.billingMode = next.billingMode;
    dec.score = next.score;
    dec.rawPrior = next.rawPrior;
    dec.trustWeight = next.trustWeight;
    dec.qPrior = next.qPrior;
    dec.qLocal = next.qLocal;
    dec.qEff = next.qEff;
    dec.localSamples = next.localSamples;
    dec.qualityEffortFactor = next.qualityEffortFactor;
    dec.costMultiplier = next.costMultiplier;
    dec.timeMultiplier = next.timeMultiplier;
    dec.effectiveCost = next.effectiveCost;
    dec.effectiveTimeS = next.effectiveTimeS;
    dec.quotaHeadroom = next.quotaHeadroom;
    dec.warm = next.warm;
    dec.attributions = m_catalog.attributionsFor(usedSourceIds);
    dec.ranking = stronger;
    dec.reason = i18n::tr("router.escalated_reason",
                          { currentProfileId + (currentEffort.isEmpty() ? QString() : (QLatin1Char('@') + currentEffort)),
                            next.profileId + QLatin1Char('@') + next.effort,
                            QString::number(currentQ, 'f', 2), QString::number(next.qEff, 'f', 2) });
    return dec;
}

} // namespace zabot::router
