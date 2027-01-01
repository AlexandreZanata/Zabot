#pragma once

#include "../goals/ProcessTask.h"
#include "../orchestrator/OrchestratorConfig.h"
#include "../orchestrator/OrchestratorEngine.h"
#include "../pool/AgentPool.h"
#include "../workspace/Slots.h"
#include "PaperCatalog.h"
#include "ProgramArchive.h"

#include <QFileSystemWatcher>
#include <QLockFile>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <memory>
#include <optional>

namespace zabot::research {

QString researchRunsRoot();

struct ResearchConfig {
    orchestrator::OrchestratorConfig base;
    QJsonObject snapshot;
    QString domain = QStringLiteral("general"); // math | ai | crypto | algorithms | general
    QStringList paperIds;                       // empty = select by domain
    QString customPapersPath;
    int numIslands = 3;
    int wavesPerEpoch = 1;
    int maxEpochs = 0;                          // 0 = continuous until goal_met, maxHours, or stop
    int resetIslandEvery = 4;
    QString counterproofCommand;                // Stage-3 adversarial / out-of-sample verifier
    int counterproofTimeoutS = 120;
    QString smokeCommand;                       // optional fast Stage-1 smoke command note for prompts

    QJsonObject toJson() const;
};

struct ResearchState {
    QString runId;
    QString domain;
    QString repoRoot;
    QString projectRel;
    QString baseRev;
    QString targetRef; // refs/zabot/research/<run_id>/head
    QString status = QStringLiteral("running"); // running | goal_met | limit_reached | stopped | failed
    QString stopReason;
    int epoch = 0;
    int totalWaves = 0;
    int counterproofPassedCount = 0;
    int counterproofFailedCount = 0;
    int islandResets = 0;
    std::optional<double> baselineMetric;
    std::optional<double> bestProvenMetric;
    QString bestProvenRev;
    QStringList activePaperIds;
    qint64 deadlineMs = 0;
    QJsonObject usage;
    qint64 createdAtMs = 0;
    qint64 updatedAtMs = 0;

    QJsonObject toJson() const;
    static ResearchState fromJson(const QJsonObject &o);
};

// Multi-island evolutionary RSI research engine grounded in curated Google DeepMind papers (ADR-0028).
// Delegates all agent work to native ACP agents via OrchestratorEngine (INV-01) and runs Stage-3
// counterproof asynchronously in a network-isolated bubblewrap sandbox (INV-04, INV-07, INV-10).
class ResearchLoop : public QObject
{
    Q_OBJECT
public:
    enum ExitCode { ExitGoalMet = 0, ExitSetupFailed = 2, ExitStopped = 3, ExitLimit = 4, ExitFailed = 5 };

    struct Options {
        QString runId;
        bool resume = false;
        QString zabotctlPath;
        QString runsFolder; // default: researchRunsRoot()
    };

    ResearchLoop(ResearchConfig cfg, Options opts, QObject *parent = nullptr);
    ~ResearchLoop() override;

    bool start(QString *error);
    void requestStop(const QString &reason, const QString &status = QStringLiteral("stopped"));

    QString runId() const { return m_state.runId; }
    QString runDir() const { return m_runDir; }
    const ResearchState &state() const { return m_state; }

    static QString newRunId(const QString &domain);
    static std::optional<ResearchState> loadState(const QString &runDir);

signals:
    void log(const QString &line);
    void finished(int exitCode);

private:
    void say(const QString &line);
    void appendEvent(const QString &type, const QJsonObject &payload);
    bool saveAll();
    bool restore(QString *error);
    bool publishHead(const QString &expected);
    void checkControlFiles();
    bool targetMet(double value) const;

    void startNextEpoch();
    QString writeEpochInstructions(int epoch, int island, const QString &tacticLabel);
    void onEpochFinished(int epoch, int island, const QString &tacticLabel,
                         const QString &epochBaseRev, const QString &epochDir, int exitCode);
    void runCounterproof(int epoch, int island, const CandidateEntry &cand, const QString &epochDir);
    void exportArchiveToDir(const QString &rev, const QString &destDir,
                            std::function<void(bool ok, const QString &err)> done);
    void finish(const QString &status, const QString &reason, int exitCode);
    void recordQuotaCooldownsFromEpoch(const QString &epochDir);
    void applyCooldownFilter(orchestrator::OrchestratorConfig &cfg) const;

    ResearchConfig m_cfg;
    Options m_opts;
    QString m_runDir;
    ResearchState m_state;
    QList<ResearchPaper> m_papers;
    ProgramArchive m_archive;
    QHash<QString, qint64> m_profileCooldownUntilMs;
    std::unique_ptr<QLockFile> m_lock;
    QFileSystemWatcher m_watcher;
    QTimer m_deadlineTimer;
    QTimer m_heartbeat;
    bool m_storageFailed = false;
    pool::AgentPool m_sharedPool;
    QHash<int, workspace::Slot> m_sharedIdleSlots;
    QPointer<orchestrator::OrchestratorEngine> m_activeEngine;
    QPointer<goals::ProcessTask> m_activeCounterproof;
    bool m_finished = false;
    bool m_stopRequested = false;
    bool m_epochInFlight = false;
    bool m_resumeEpoch = false;
    QString m_publishedRev;
    QString m_stopStatus;
    QString m_stopReason;
    QJsonObject m_epochUsage;
    qint64 m_epochStartedMs = 0;
    qint64 m_nextSeq = 1;
};

} // namespace zabot::research
