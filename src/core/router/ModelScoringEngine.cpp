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
        return { 1.0, 6.0, 0.25, 0.45, 0.08, 0.15, 2.5 };
    case AutoProfile::Value:
        return { 2.6, 2.0, 0.40, 0.50, 0.08, 0.15, 0.20 };
    case AutoProfile::Balanced:
        return { 2.0, 1.0, 0.80, 0.50, 0.10, 0.15, 0.0 };
    case AutoProfile::Performance:
        return { 5.0, 0.15, 0.20, 0.60, 0.05, 0.20, 0.0 };
    case AutoProfile::Fastest:
        return { 1.2, 0.50, 3.00, 0.45, 0.25, 0.10, 0.0 };
    case AutoProfile::BudgetGuard:
        if (r == QLatin1String("orchestrator") || r == QLatin1String("plan") || r == QLatin1String("review"))
            return { 4.2, 0.35, 0.25, 0.62, 0.05, 0.25, 0.0 };
        return { 2.2, 3.50, 0.40, 0.45, 0.08, 0.15, 1.0 };
    }
    return { 2.0, 1.0, 0.80, 0.50, 0.08, 0.15, 0.0 };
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
    if (!catalogId.isEmpty()) o.insert(QStringLiteral("catalog_id"), catalogId);
    o.insert(QStringLiteral("billing_mode"), billingMode);
    o.insert(QStringLiteral("score"), score);
    o.insert(QStringLiteral("q_prior"), qPrior);
    o.insert(QStringLiteral("q_local"), qLocal);
    o.insert(QStringLiteral("q_eff"), qEff);
    o.insert(QStringLiteral("local_samples"), localSamples);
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
    if (!catalogId.isEmpty()) o.insert(QStringLiteral("catalog_id"), catalogId);
    o.insert(QStringLiteral("billing_mode"), billingMode);
    o.insert(QStringLiteral("auto_profile"), autoProfileName(autoProfile));
    o.insert(QStringLiteral("role"), role);
    o.insert(QStringLiteral("score"), score);
    o.insert(QStringLiteral("q_prior"), qPrior);
    o.insert(QStringLiteral("q_local"), qLocal);
    o.insert(QStringLiteral("q_eff"), qEff);
    o.insert(QStringLiteral("local_samples"), localSamples);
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

void ModelScoringEngine::setBillingOverride(const QString &profileId, const BillingInfo &billing)
{
    m_billingOverrides.insert(profileId, billing);
}

void ModelScoringEngine::setLocalStats(const QString &profileId, const QString &role, const LocalModelStats &stats)
{
    m_outcomes.insert(outcomeKey(profileId, role), stats);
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

LocalModelStats ModelScoringEngine::localStats(const QString &profileId, const QString &role) const
{
    return m_outcomes.value(outcomeKey(profileId, role));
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

double ModelScoringEngine::rolePriorQuality(const ModelEntry *model, const QString &role) const
{
    if (!model || model->benchmarks.isEmpty())
        return 0.50;
    const QHash<QString, double> weights = roleWeights(role);
    double sumW = 0.0;
    double sumScore = 0.0;
    for (auto it = weights.constBegin(); it != weights.constEnd(); ++it) {
        if (model->benchmarks.contains(it.key())) {
            sumW += it.value();
            sumScore += it.value() * model->benchmarks.value(it.key());
        }
    }
    if (sumW <= 0.0) {
        // Fallback: average all available benchmark scores.
        double total = 0.0;
        for (double v : model->benchmarks)
            total += v;
        return std::clamp(total / double(model->benchmarks.size()), 0.05, 1.0);
    }
    return std::clamp(sumScore / sumW, 0.05, 1.0);
}

double ModelScoringEngine::localPosteriorQuality(const LocalModelStats &st)
{
    const double turnRate = double(st.turnsOk + 1) / double(st.turnsOk + st.turnsFailed + 2);
    const int verTotal = st.verifyPass + st.verifyFail;
    const double verifyRate = verTotal > 0
        ? (double(st.verifyPass + 1) / double(verTotal + 2))
        : turnRate;
    const double repairRatio = verTotal > 0 ? (double(st.repairTurns) / double(verTotal)) : 0.0;
    const double repairFactor = 1.0 / (1.0 + 0.4 * repairRatio);
    return std::clamp(0.35 * turnRate + 0.65 * verifyRate * repairFactor, 0.05, 1.0);
}

double ModelScoringEngine::effectiveCost(const ModelEntry *model, const QString &profileId,
                                         double quotaHeadroom) const
{
    const double headroom = std::clamp(quotaHeadroom, 0.0, 1.0);
    const BillingInfo billing = m_billingOverrides.contains(profileId)
        ? m_billingOverrides.value(profileId)
        : (model ? model->billing : BillingInfo());
    const double verbosity = model ? qMax(0.5, model->speed.verbosityFactor) : 1.0;

    if (billing.mode == QLatin1String("free"))
        return 0.0;

    if (billing.mode == QLatin1String("subscription")) {
        const double base = billing.relativeWeight >= 0.0
            ? billing.relativeWeight
            : (billing.monthlyCostUsd / qMax(1.0, billing.estTurnsPerWindow / 10.0));
        // Quota backpressure: as headroom shrinks toward 0, effective cost rises up to ~20x.
        return base / qMax(0.05, headroom);
    }

    // Pay-as-you-go: blended input/output USD per 1M tokens adjusted by verbosity & headroom.
    const double blended = (billing.inputPer1mUsd * 0.75 + billing.outputPer1mUsd * 0.25) * verbosity;
    return (blended / 5.0) * (1.0 + (1.0 - headroom) * 0.5);
}

double ModelScoringEngine::effectiveTimeSeconds(const ModelEntry *model, double liveTtftMsAvg)
{
    const double ttftMs = liveTtftMsAvg > 0.0
        ? liveTtftMsAvg
        : (model && model->speed.ttftMs > 0.0 ? model->speed.ttftMs : 1200.0);
    const double tps = (model && model->speed.outputTps > 1.0) ? model->speed.outputTps : 60.0;
    // Assume ~800 output tokens for a typical coding turn.
    return qMax(0.1, (ttftMs / 1000.0) + (800.0 / tps));
}

CandidateScore ModelScoringEngine::evaluateEntry(const ProfileEntry &entry, const AgentStats &rt,
                                                 const QString &role, const AutoConfig &cfg,
                                                 bool diverseFromPreferred) const
{
    const ModelEntry *model = m_catalog.resolve(entry.profile.agent, entry.profile.model);
    const BillingInfo billing = m_billingOverrides.contains(entry.profile.id)
        ? m_billingOverrides.value(entry.profile.id)
        : (model ? model->billing : BillingInfo());
    const LocalModelStats loc = localStats(entry.profile.id, role);
    const ProfileWeights w = weightsFor(cfg.profile, role);
    const double minQ = cfg.minQuality >= 0.0 ? cfg.minQuality : w.minQuality;

    CandidateScore cs;
    cs.profileId = entry.profile.id;
    cs.agent = entry.profile.agent;
    cs.model = entry.profile.model;
    cs.catalogId = model ? model->id : QString();
    cs.billingMode = billing.mode.isEmpty() ? QStringLiteral("payg") : billing.mode;
    cs.qPrior = rolePriorQuality(model, role);
    cs.localSamples = loc.totalSamples();
    cs.qLocal = cs.localSamples > 0 ? localPosteriorQuality(loc) : cs.qPrior;
    const double k = qMax(1.0, cfg.bayesianPriorStrength);
    const double alpha = double(cs.localSamples) / (double(cs.localSamples) + k);
    cs.qEff = (1.0 - alpha) * cs.qPrior + alpha * cs.qLocal;
    cs.quotaHeadroom = rt.quotaHeadroom;
    cs.warm = rt.warm;
    cs.effectiveCost = effectiveCost(model, entry.profile.id, rt.quotaHeadroom);
    cs.effectiveTimeS = effectiveTimeSeconds(model, rt.ttftMsAvg);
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
        CandidateScore cs = evaluateEntry(*entry, rt, role, cfg, diverse);
        maxCost = qMax(maxCost, cs.effectiveCost);
        if (const ModelEntry *m = m_catalog.resolve(entry->profile.agent, entry->profile.model)) {
            for (const QString &sid : m->sourceIds) {
                if (!usedSourceIds.contains(sid))
                    usedSourceIds << sid;
            }
        }
        dec.ranking.append(std::move(cs));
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
        return a.profileId < b.profileId;
    });

    const CandidateScore &best = dec.ranking.first();
    dec.found = true;
    dec.selectedProfile = best.profileId;
    dec.selectedAgent = best.agent;
    dec.selectedModel = best.model;
    dec.catalogId = best.catalogId;
    dec.billingMode = best.billingMode;
    dec.score = best.score;
    dec.qPrior = best.qPrior;
    dec.qLocal = best.qLocal;
    dec.qEff = best.qEff;
    dec.localSamples = best.localSamples;
    dec.effectiveCost = best.effectiveCost;
    dec.effectiveTimeS = best.effectiveTimeS;
    dec.quotaHeadroom = best.quotaHeadroom;
    dec.warm = best.warm;
    dec.estimatedSavingsPct = maxCost > 0.0
        ? std::clamp(((maxCost - best.effectiveCost) / maxCost) * 100.0, 0.0, 100.0)
        : 0.0;
    dec.attributions = m_catalog.attributionsFor(usedSourceIds);
    dec.reason = i18n::tr("router.selected_reason",
                          { best.profileId,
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
                                                     const ProfileEntry *currentEntry) const
{
    double currentQ = -1.0;
    if (currentEntry) {
        currentQ = evaluateEntry(*currentEntry, runtimeStats.value(currentProfileId), role, cfg, false).qEff;
    } else {
        for (const ProfileEntry *entry : eligibleEntries) {
            if (entry && entry->profile.id == currentProfileId) {
                currentQ = evaluateEntry(*entry, runtimeStats.value(currentProfileId), role, cfg, false).qEff;
                break;
            }
        }
    }
    if (currentQ < 0.0)
        currentQ = 0.50;

    QList<CandidateScore> stronger;
    QStringList usedSourceIds;
    for (const ProfileEntry *entry : eligibleEntries) {
        if (!entry || entry->profile.id == currentProfileId || !isModelAllowed(cfg.allowedModels, *entry))
            continue;
        CandidateScore cs = evaluateEntry(*entry, runtimeStats.value(entry->profile.id), role, cfg, false);
        if (cs.qEff > currentQ + 0.01) {
            if (const ModelEntry *m = m_catalog.resolve(entry->profile.agent, entry->profile.model)) {
                for (const QString &sid : m->sourceIds) {
                    if (!usedSourceIds.contains(sid))
                        usedSourceIds << sid;
                }
            }
            stronger.append(std::move(cs));
        }
    }

    RoutingDecision dec;
    dec.autoProfile = cfg.profile;
    dec.role = role;
    if (stronger.isEmpty()) {
        dec.reason = i18n::tr("router.no_escalation", { currentProfileId, role });
        return dec;
    }

    // Climb economically: pick lowest effective cost among strictly stronger models (tie-break: higher qEff).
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
    dec.catalogId = next.catalogId;
    dec.billingMode = next.billingMode;
    dec.score = next.score;
    dec.qPrior = next.qPrior;
    dec.qLocal = next.qLocal;
    dec.qEff = next.qEff;
    dec.localSamples = next.localSamples;
    dec.effectiveCost = next.effectiveCost;
    dec.effectiveTimeS = next.effectiveTimeS;
    dec.quotaHeadroom = next.quotaHeadroom;
    dec.warm = next.warm;
    dec.attributions = m_catalog.attributionsFor(usedSourceIds);
    dec.ranking = stronger;
    dec.reason = i18n::tr("router.escalated_reason",
                          { currentProfileId, next.profileId,
                            QString::number(currentQ, 'f', 2), QString::number(next.qEff, 'f', 2) });
    return dec;
}

} // namespace zabot::router
