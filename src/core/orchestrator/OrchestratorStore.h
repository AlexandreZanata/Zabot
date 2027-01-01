#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace zabot::orchestrator {

QString runsRoot();

struct BoardEntry {
    QString key;
    QString text;
    int version = 1;
    QString author;
    qint64 updatedAtMs = 0;
    QJsonObject toJson() const;
    static BoardEntry fromJson(const QJsonObject &o);
};

struct ArtifactRecord {
    QString artifactId;
    QString sha256;
    QString description;
    QString author;
    qint64 sizeBytes = 0;
    qint64 createdAtMs = 0;
    QJsonObject toJson() const;
    static ArtifactRecord fromJson(const QJsonObject &o);
};

struct RsiRecord {
    int wave = 0;
    QString taskId;
    QString rev;
    QString profile;
    QString effort;
    std::optional<double> metric;
    std::optional<double> bestAfter;
    QString outcome; // baseline | kept | discarded | metric_failed | binary_rejected | no_changes | unconfirmed
    QString via;     // direct | rebased | replaced | wave
    QString reason;
    qint64 timestampMs = 0;
    QJsonObject toJson() const;
    static RsiRecord fromJson(const QJsonObject &o);
};

struct OrchestratorState {
    QString runId;
    QString configPath;
    QString goal;
    QString repoRoot;
    QString projectRel;
    QString baseRef;
    QString targetRef;        // refs/heads/zabot/run/<run_id>/head
    QString targetRev;
    QString status = QStringLiteral("running");  // running | completed | goal_met | stopped | failed | limit_reached
    QString stopReason;
    QString finalSummary;
    qint64 bootEpoch = 1;
    int orchestratorTurns = 0;
    int handoffs = 0;
    int warmHandoffs = 0;
    std::optional<double> bestMetric;
    std::optional<double> baselineMetric;
    QString bestRev;
    int rsiWave = 0;
    int wavesWithoutImprovement = 0;
    int rsiKept = 0;
    int rsiDiscarded = 0;
    QList<RsiRecord> rsiHistory;
    qint64 deadlineMs = 0;
    QJsonObject usage;
    QJsonObject pendingRef;
    qint64 createdAtMs = 0;
    qint64 updatedAtMs = 0;

    QJsonObject graph;
    QJsonObject health;
    QHash<QString, BoardEntry> board;
    QList<ArtifactRecord> artifacts;

    QJsonObject toJson() const;
    static OrchestratorState fromJson(const QJsonObject &o);
};

// Persistent JSON/JSONL run store in <data>/runs/<run_id>/ until F0 StoreWriter imports it into ev_events (ADR-0015).
class OrchestratorStore
{
public:
    explicit OrchestratorStore(const QString &runDir);

    QString runDir() const { return m_dir; }
    QString path(const QString &rel) const;

    bool recover();
    bool saveState(const OrchestratorState &state);
    static std::optional<OrchestratorState> loadState(const QString &runDir);

    void appendEvent(const QString &type, const QString &stream, const QJsonObject &payload);
    void appendResultTsv(const RsiRecord &rec);

    // Content-addressed blob storage (blobs/<aa>/<sha256>, ADR-0007).
    ArtifactRecord putArtifact(OrchestratorState &state, const QByteArray &data,
                               const QString &description, const QString &author);
    bool getArtifact(const OrchestratorState &state, const QString &artifactId, const QString &sha256,
                     int maxBytes, ArtifactRecord *meta, QByteArray *data, bool *truncated) const;

    // Shared board with CAS on expected_version (me_board semantics).
    bool writeBoard(OrchestratorState &state, const QString &key, const QString &text,
                    const QString &author, std::optional<int> expectedVersion, int *newVersion, QString *error);
    QList<BoardEntry> readBoard(const OrchestratorState &state, const QStringList &keys, const QString &prefix) const;

private:
    QString m_dir;
    bool m_healthy = true;
    qint64 m_nextSeq = 1;
};

} // namespace zabot::orchestrator
