#pragma once

#include "../goals/GoalSpec.h"

#include <QJsonObject>
#include <QList>
#include <QString>

namespace zabot::research {

struct SeriesStats {
    int n = 0;
    double mean = 0.0;
    double median = 0.0;
    double stdDev = 0.0;
    double minVal = 0.0;
    double maxVal = 0.0;
    double iqr = 0.0;

    QJsonObject toJson() const;
};

struct ProofReport {
    goals::Direction direction = goals::Direction::Minimize;
    SeriesStats baseline;
    SeriesStats candidate;
    double deltaMean = 0.0;              // candidate - baseline
    double deltaMedian = 0.0;            // candidate - baseline
    double relativeImprovementPct = 0.0; // positive = better along direction
    double cliffsDelta = 0.0;            // [-1, 1], positive = candidate better along direction
    double cohensD = 0.0;                // positive = candidate better along direction
    double pValuePermutation = 1.0;      // one-sided permutation/sign test p-value
    double ci95Low = 0.0;                // 95% bootstrap CI of improvement (positive = better)
    double ci95High = 0.0;
    double counterproofPassRateBaseline = 1.0;
    double counterproofPassRateCandidate = 1.0;
    QString verdict;                     // proven_improvement | no_significant_change | regression | counterproof_falsified
    QString summaryPtBr;

    QJsonObject toJson() const;
};

// Deterministic statistical proof & counterproof engine comparing baseline vs candidate series (ADR-0028).
class ProofEngine
{
public:
    static SeriesStats summarize(const QList<double> &values);

    // Compares `baseline` and `candidate` using:
    //   - permutation test (unpaired pooled shuffle by default; paired sign-flip only when paired=true and sizes match)
    //   - bootstrap 95% CI on mean directional improvement
    //   - Cliff's delta and Cohen's d
    //   - counterproof gate (if candidate pass rate < 1.0 or drops below baseline, verdict = "counterproof_falsified")
    static ProofReport compareSeries(const QList<double> &baseline,
                                     const QList<double> &candidate,
                                     goals::Direction direction,
                                     double counterproofPassBaseline = 1.0,
                                     double counterproofPassCandidate = 1.0,
                                     double alpha = 0.05,
                                     int permutations = 10000,
                                     quint64 seed = 20261231ULL,
                                     bool paired = false);
};

} // namespace zabot::research
