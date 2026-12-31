#include "ProofEngine.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

namespace zabot::research {

namespace {

double quantileSorted(const std::vector<double> &sorted, double q)
{
    if (sorted.empty())
        return 0.0;
    if (sorted.size() == 1)
        return sorted[0];
    const double pos = q * double(sorted.size() - 1);
    const size_t lo = size_t(std::floor(pos));
    const size_t hi = std::min(lo + 1, sorted.size() - 1);
    const double frac = pos - double(lo);
    return sorted[lo] * (1.0 - frac) + sorted[hi] * frac;
}

double meanOf(const std::vector<double> &v)
{
    if (v.empty())
        return 0.0;
    double sum = 0.0;
    for (double x : v)
        sum += x;
    return sum / double(v.size());
}

} // namespace

QJsonObject SeriesStats::toJson() const
{
    return QJsonObject{
        { QStringLiteral("n"), n },
        { QStringLiteral("mean"), mean },
        { QStringLiteral("median"), median },
        { QStringLiteral("std_dev"), stdDev },
        { QStringLiteral("min"), minVal },
        { QStringLiteral("max"), maxVal },
        { QStringLiteral("iqr"), iqr },
    };
}

QJsonObject ProofReport::toJson() const
{
    return QJsonObject{
        { QStringLiteral("direction"), direction == goals::Direction::Maximize ? QStringLiteral("maximize") : QStringLiteral("minimize") },
        { QStringLiteral("baseline"), baseline.toJson() },
        { QStringLiteral("candidate"), candidate.toJson() },
        { QStringLiteral("delta_mean"), deltaMean },
        { QStringLiteral("delta_median"), deltaMedian },
        { QStringLiteral("relative_improvement_pct"), relativeImprovementPct },
        { QStringLiteral("cliffs_delta"), cliffsDelta },
        { QStringLiteral("cohens_d"), cohensD },
        { QStringLiteral("p_value_permutation"), pValuePermutation },
        { QStringLiteral("ci95_low"), ci95Low },
        { QStringLiteral("ci95_high"), ci95High },
        { QStringLiteral("counterproof_pass_rate_baseline"), counterproofPassRateBaseline },
        { QStringLiteral("counterproof_pass_rate_candidate"), counterproofPassRateCandidate },
        { QStringLiteral("verdict"), verdict },
        { QStringLiteral("summary_pt_br"), summaryPtBr },
    };
}

SeriesStats ProofEngine::summarize(const QList<double> &values)
{
    SeriesStats s;
    if (values.isEmpty())
        return s;
    std::vector<double> v;
    v.reserve(size_t(values.size()));
    for (double x : values)
        v.push_back(x);
    std::sort(v.begin(), v.end());
    s.n = int(v.size());
    s.minVal = v.front();
    s.maxVal = v.back();
    s.mean = meanOf(v);
    s.median = quantileSorted(v, 0.5);
    const double q1 = quantileSorted(v, 0.25);
    const double q3 = quantileSorted(v, 0.75);
    s.iqr = q3 - q1;
    if (v.size() > 1) {
        double acc = 0.0;
        for (double x : v) {
            const double d = x - s.mean;
            acc += d * d;
        }
        s.stdDev = std::sqrt(acc / double(v.size() - 1));
    }
    return s;
}

ProofReport ProofEngine::compareSeries(const QList<double> &baseline,
                                       const QList<double> &candidate,
                                       goals::Direction direction,
                                       double counterproofPassBaseline,
                                       double counterproofPassCandidate,
                                       double alpha,
                                       int permutations,
                                       quint64 seed,
                                       bool paired)
{
    ProofReport r;
    r.direction = direction;
    r.baseline = summarize(baseline);
    r.candidate = summarize(candidate);
    r.counterproofPassRateBaseline = counterproofPassBaseline;
    r.counterproofPassRateCandidate = counterproofPassCandidate;

    if (baseline.isEmpty() || candidate.isEmpty()) {
        r.verdict = QStringLiteral("no_significant_change");
        r.summaryPtBr = QStringLiteral("Amostras insuficientes para prova estatistica.");
        return r;
    }

    const double sign = (direction == goals::Direction::Minimize) ? -1.0 : 1.0;
    r.deltaMean = r.candidate.mean - r.baseline.mean;
    r.deltaMedian = r.candidate.median - r.baseline.median;
    const double observedImprovement = sign * r.deltaMean;

    const double denom = std::abs(r.baseline.mean);
    if (denom > 1e-12)
        r.relativeImprovementPct = (observedImprovement / denom) * 100.0;
    else if (std::abs(observedImprovement) > 1e-12)
        r.relativeImprovementPct = (observedImprovement > 0.0) ? 100.0 : -100.0;

    // Cliff's delta (oriented so > 0 means candidate improves along direction).
    qint64 wins = 0;
    qint64 losses = 0;
    for (double b : baseline) {
        for (double c : candidate) {
            const double diff = sign * (c - b);
            if (diff > 1e-12) ++wins;
            else if (diff < -1e-12) ++losses;
        }
    }
    r.cliffsDelta = double(wins - losses) / double(qint64(baseline.size()) * qint64(candidate.size()));

    // Pooled Cohen's d (oriented so > 0 means candidate improves along direction).
    if (r.baseline.n > 1 || r.candidate.n > 1) {
        const double numVar = double(std::max(0, r.baseline.n - 1)) * r.baseline.stdDev * r.baseline.stdDev
                            + double(std::max(0, r.candidate.n - 1)) * r.candidate.stdDev * r.candidate.stdDev;
        const int df = std::max(1, r.baseline.n + r.candidate.n - 2);
        const double pooledSd = std::sqrt(numVar / double(df));
        if (pooledSd > 1e-12)
            r.cohensD = observedImprovement / pooledSd;
        else if (std::abs(observedImprovement) > 1e-12)
            r.cohensD = (observedImprovement > 0.0) ? 10.0 : -10.0;
    }

    // Deterministic seeded PRNG for permutation test & bootstrap 95% CI.
    std::mt19937_64 rng(seed);
    const int nPerm = std::max(200, permutations);

    std::vector<double> bVec(size_t(baseline.size()));
    std::vector<double> cVec(size_t(candidate.size()));
    for (int i = 0; i < baseline.size(); ++i) bVec[size_t(i)] = baseline.at(i);
    for (int i = 0; i < candidate.size(); ++i) cVec[size_t(i)] = candidate.at(i);

    int extreme = 0;
    const bool usePaired = paired && (bVec.size() == cVec.size());
    std::vector<double> bootMeans;
    bootMeans.reserve(size_t(nPerm));

    if (usePaired) {
        const size_t n = bVec.size();
        std::vector<double> diffs(n);
        for (size_t i = 0; i < n; ++i)
            diffs[i] = sign * (cVec[i] - bVec[i]);
        std::uniform_int_distribution<int> coin(0, 1);
        std::uniform_int_distribution<size_t> pick(0, n - 1);
        for (int p = 0; p < nPerm; ++p) {
            double permSum = 0.0;
            double bootSum = 0.0;
            for (size_t i = 0; i < n; ++i) {
                permSum += coin(rng) ? diffs[i] : -diffs[i];
                bootSum += diffs[pick(rng)];
            }
            if ((permSum / double(n)) >= observedImprovement - 1e-12)
                ++extreme;
            bootMeans.push_back(bootSum / double(n));
        }
    } else {
        std::vector<double> pooled;
        pooled.reserve(bVec.size() + cVec.size());
        pooled.insert(pooled.end(), bVec.begin(), bVec.end());
        pooled.insert(pooled.end(), cVec.begin(), cVec.end());
        const size_t nb = bVec.size();
        const size_t nc = cVec.size();
        std::uniform_int_distribution<size_t> pickB(0, nb - 1);
        std::uniform_int_distribution<size_t> pickC(0, nc - 1);
        for (int p = 0; p < nPerm; ++p) {
            std::shuffle(pooled.begin(), pooled.end(), rng);
            double sumB = 0.0;
            double sumC = 0.0;
            for (size_t i = 0; i < nb; ++i) sumB += pooled[i];
            for (size_t i = 0; i < nc; ++i) sumC += pooled[nb + i];
            const double permImp = sign * ((sumC / double(nc)) - (sumB / double(nb)));
            if (permImp >= observedImprovement - 1e-12)
                ++extreme;

            double bBoot = 0.0;
            double cBoot = 0.0;
            for (size_t i = 0; i < nb; ++i) bBoot += bVec[pickB(rng)];
            for (size_t i = 0; i < nc; ++i) cBoot += cVec[pickC(rng)];
            bootMeans.push_back(sign * ((cBoot / double(nc)) - (bBoot / double(nb))));
        }
    }

    r.pValuePermutation = double(extreme + 1) / double(nPerm + 1);
    std::sort(bootMeans.begin(), bootMeans.end());
    r.ci95Low = quantileSorted(bootMeans, 0.025);
    r.ci95High = quantileSorted(bootMeans, 0.975);

    // Stage-3 Counterproof falsification gate takes precedence over raw metric gains.
    if (counterproofPassCandidate < 1.0 - 1e-9 && counterproofPassCandidate < counterproofPassBaseline - 1e-9) {
        r.verdict = QStringLiteral("counterproof_falsified");
        r.summaryPtBr = QStringLiteral("FALSIFICADO pela contraprova: taxa caiu de %1% para %2% (melhoria aparente de %3% descartada).")
                            .arg(counterproofPassBaseline * 100.0, 0, 'f', 1)
                            .arg(counterproofPassCandidate * 100.0, 0, 'f', 1)
                            .arg(r.relativeImprovementPct, 0, 'f', 1);
        return r;
    }
    if (counterproofPassCandidate < 1e-9) {
        r.verdict = QStringLiteral("counterproof_falsified");
        r.summaryPtBr = QStringLiteral("FALSIFICADO pela contraprova: nenhum candidato passou na verificacao independente (0%).");
        return r;
    }

    // Check clear regression first (negative directional improvement beyond noise).
    if (observedImprovement < -1e-12 && r.ci95High < 0.0) {
        r.verdict = QStringLiteral("regression");
        r.summaryPtBr = QStringLiteral("REGRESSAO comprovada: piora de %1% (IC95% [%2, %3], Cliff's d=%4).")
                            .arg(-r.relativeImprovementPct, 0, 'f', 2)
                            .arg(r.ci95Low, 0, 'g', 5)
                            .arg(r.ci95High, 0, 'g', 5)
                            .arg(r.cliffsDelta, 0, 'f', 2);
        return r;
    }

    // Proven improvement: positive improvement AND (significant permutation p-value OR counterproof pass rate strictly higher with non-negative metric).
    const bool statProven = (observedImprovement > 1e-12 && r.pValuePermutation <= alpha);
    const bool counterproofProven = (counterproofPassCandidate > counterproofPassBaseline + 1e-9 && observedImprovement >= -1e-12);
    if (statProven || counterproofProven) {
        r.verdict = QStringLiteral("proven_improvement");
        r.summaryPtBr = QStringLiteral("MELHORIA PROVADA: %1% (p=%2, Cliff's d=%3, Cohen's d=%4, contraprova %5% -> %6%).")
                            .arg(r.relativeImprovementPct, 0, 'f', 2)
                            .arg(r.pValuePermutation, 0, 'f', 4)
                            .arg(r.cliffsDelta, 0, 'f', 2)
                            .arg(r.cohensD, 0, 'f', 2)
                            .arg(counterproofPassBaseline * 100.0, 0, 'f', 1)
                            .arg(counterproofPassCandidate * 100.0, 0, 'f', 1);
    } else {
        r.verdict = QStringLiteral("no_significant_change");
        r.summaryPtBr = QStringLiteral("Sem mudanca estatisticamente significativa: %1% (p=%2, Cliff's d=%3, IC95% [%4, %5]).")
                            .arg(r.relativeImprovementPct, 0, 'f', 2)
                            .arg(r.pValuePermutation, 0, 'f', 4)
                            .arg(r.cliffsDelta, 0, 'f', 2)
                            .arg(r.ci95Low, 0, 'g', 5)
                            .arg(r.ci95High, 0, 'g', 5);
    }
    return r;
}

} // namespace zabot::research
