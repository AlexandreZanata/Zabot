#pragma once

#include "../goals/GoalSpec.h"

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace zabot::research {

struct CandidateEntry {
    QString candidateId;
    QString parentId;
    int island = 0;
    int epoch = 0;
    int wave = 0;
    QString rev;
    QString profile;
    QString effort;
    QString paperTactic;
    QString complexityBucket; // "compact" | "medium" | "large"
    std::optional<double> metric;
    bool verified = false;
    bool counterproofPassed = false;
    QString counterproofReason;
    QString summary;
    QString diffStat;
    qint64 tokens = 0;
    qint64 wallMs = 0;
    qint64 recordedAtMs = 0;

    QJsonObject toJson() const;
    static CandidateEntry fromJson(const QJsonObject &o);
};

struct IslandStats {
    int island = 0;
    int candidates = 0;
    int elites = 0;
    int resets = 0;
    std::optional<double> bestMetric;
    QString bestRev;
    QString bestCandidateId;
    int epochsWithoutImprovement = 0;

    QJsonObject toJson() const;
    static IslandStats fromJson(const QJsonObject &o);
};

struct FailureLesson {
    int island = 0;
    int epoch = 0;
    QString candidateId;
    QString paperTactic;
    QString stage;   // "verify" | "counterproof" | "metric"
    QString reason;
    qint64 recordedAtMs = 0;

    QJsonObject toJson() const;
    static FailureLesson fromJson(const QJsonObject &o);
};

struct InspirationPack {
    int island = 0;
    QList<CandidateEntry> elites;       // FunSearch temperature-sampled elites from this island
    QList<CandidateEntry> skestShared;  // AlphaGeometry 2 SKEST top proven entries from OTHER islands
    QList<FailureLesson> failures;      // AlphaEvolve failure-aware counterproof lessons
};

// Multi-island MAP-Elites program database with FunSearch softmax sampling,
// AlphaGeometry 2 SKEST cross-island sharing, and AlphaEvolve failure memory (ADR-0028).
class ProgramArchive
{
public:
    explicit ProgramArchive(int numIslands = 3, goals::Direction direction = goals::Direction::Minimize);

    int numIslands() const { return m_islands.size(); }
    goals::Direction direction() const { return m_direction; }
    bool isBetter(double candidate, double incumbent) const;

    void setBaseline(const QString &rev, double metric);
    QString baselineRev() const { return m_baselineRev; }
    std::optional<double> baselineMetric() const { return m_baselineMetric; }

    // Records an evaluated candidate. Updates island best, global proven best
    // (only when verified && counterproofPassed), MAP-Elites cell, and failure memory.
    // Returns true if this candidate set a new global proven best.
    bool recordCandidate(const CandidateEntry &entry);

    // Records a non-candidate failure lesson (e.g. worker timeout or runtime failure) so future epochs avoid repeating it.
    void recordFailure(const FailureLesson &lesson);

    // Advances epoch stagnation counters for `activeIsland` after an epoch completes.
    void markEpochComplete(int activeIsland, bool improvedIsland);

    // Resets the weakest stagnated island from the global proven elite when `epoch > 0`
    // and `epoch % resetEveryEpochs == 0`. Returns the reset island index, or -1 if none reset.
    int maybeResetWeakestIsland(int epoch, int resetEveryEpochs, const QString &nextTactic = QString());

    // Samples inspirations for the next prompt of `islandId`.
    InspirationPack sampleInspirations(int islandId, int maxElites, int maxFailures, quint64 seed) const;

    // Best proven entry across all islands (verified && counterproofPassed), if any.
    std::optional<double> globalBestMetric() const { return m_globalBestMetric; }
    QString globalBestRev() const { return m_globalBestRev; }
    QString globalBestCandidateId() const { return m_globalBestCandidateId; }

    // Base commit to start an island's next epoch from (island proven best -> global best -> baseline).
    QString baseRevForIsland(int islandId) const;
    IslandStats islandStats(int islandId) const;
    QList<IslandStats> allIslandStats() const { return m_islands; }
    QList<CandidateEntry> allCandidates() const { return m_candidates; }
    QList<FailureLesson> failures() const { return m_failures; }
    int cellCount() const { return int(m_cells.size()); }

    static QString complexityBucketForBytes(qint64 bytes);

    QJsonObject toJson() const;
    bool save(const QString &path, QString *error = nullptr) const;
    static std::optional<ProgramArchive> load(const QString &path, QString *error = nullptr);

private:
    QString cellKey(const CandidateEntry &e) const;

    goals::Direction m_direction = goals::Direction::Minimize;
    QString m_baselineRev;
    std::optional<double> m_baselineMetric;
    std::optional<double> m_globalBestMetric;
    QString m_globalBestRev;
    QString m_globalBestCandidateId;
    QList<IslandStats> m_islands;
    QList<CandidateEntry> m_candidates;
    QHash<QString, CandidateEntry> m_cells;
    QList<FailureLesson> m_failures;
};

} // namespace zabot::research
