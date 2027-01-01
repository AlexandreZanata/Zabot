#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace zabot::goals {

// Data directory of the new product (ADR-0002): ZABOT_DATA_DIR, else $XDG_DATA_HOME/zabot-orq,
// else ~/.local/share/zabot-orq. Never the zabot 0.6.x directory (INV-12).
QString dataRoot(QString *error = nullptr);
QString goalsRoot();

struct HistoryEntry {
    int iteration = 0;
    int lane = -1;
    QString agents;          // profiles used, comma-separated
    QString commit;
    std::optional<double> metric;
    QString status;          // baseline | kept | discarded | failed
    QString reason;
    QString summary;
    qint64 atMs = 0;
    QJsonObject toJson() const;
    static HistoryEntry fromJson(const QJsonObject &o);
};

struct AgentHealth {
    int turns = 0;
    int failures = 0;
    int consecutiveFailures = 0;
    qint64 cooldownUntilMs = 0;
    QString lastError;
    // Totals for benchmarking and cost (tokens reported by the agent; 0 if it does not report them).
    qint64 busyMs = 0;
    qint64 inputTokens = 0;
    qint64 outputTokens = 0;
    qint64 thoughtTokens = 0;
    qint64 cachedReadTokens = 0;
    int toolCalls = 0;
};

// Loop state of one lane (ADR-0012): lanes run their attempts independently and resume from their own counter.
struct LaneState {
    qint64 startedMs = 0;
    QJsonObject usage;
    int iteration = 0;            // attempts started by the lane
    int consecutiveFailures = 0;  // attempts in a row without a valid candidate (backoff)
};

struct RunState {
    QString runId;
    QString name;
    QString specPath;
    QString specHash;
    QString status = QStringLiteral("running");  // running | goal_met | stopped | limit_reached | setup_failed
    QString stopReason;

    QString repoRoot;
    QString projectRel;       // project path relative to the repository root ("" = root)
    QString baseCommit;
    QString bestRef;
    QString bestCommit;
    std::optional<double> bestMetric;
    bool bestVerified = false;
    int bestIteration = 0;
    int bestLane = -1;
    QString bestSummary;
    bool baselineDone = false;

    int iteration = 0;        // highest iteration started by any lane
    QList<LaneState> lanes;   // per-lane counters; empty in a run.json written before ADR-0012
    int attempts = 0;         // finished attempts, all lanes
    int kept = 0;
    int discarded = 0;
    int failedLanes = 0;
    int consecutiveFailedIterations = 0;
    int iterationsSinceImprovement = 0;   // attemptsSinceImprovement / lanes
    int attemptsSinceImprovement = 0;     // -1 after loading a run.json written before ADR-0012

    qint64 deadlineMs = 0;
    QJsonObject usage;
    QJsonObject pendingRef;
    QJsonArray cooperation;  // bounded adaptive attempt memory
    qint64 createdAtMs = 0;
    qint64 updatedAtMs = 0;

    QString monitorNotes;
    QStringList laneHints;
    int monitorReviews = 0;

    QList<HistoryEntry> history;   // last 200 entries (the journal has all of them)
    QHash<QString, AgentHealth> health;

    QJsonObject toJson() const;
    static RunState fromJson(const QJsonObject &o);
};

// Run persistence: run.json (atomic snapshot), journal.jsonl (goals.* events) and results.tsv.
class RunStore
{
public:
    explicit RunStore(const QString &runDir);

    QString runDir() const { return m_dir; }
    QString path(const QString &rel) const;

    bool recover();
    bool saveState(const RunState &state);
    static std::optional<RunState> loadState(const QString &runDir);

    // Durable event in the journal. stream has the form "run:<id>".
    void appendEvent(const QString &type, const QString &stream, const QJsonObject &payload);
    void appendResult(const HistoryEntry &e);

private:
    QString m_dir;
    bool m_healthy = true;
    qint64 m_nextSeq = 1;
};

} // namespace zabot::goals
