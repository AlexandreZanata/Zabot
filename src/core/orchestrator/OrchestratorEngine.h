#pragma once

#include "../bus/AgentBus.h"
#include "../hub/HubServer.h"
#include "../pool/AgentPool.h"
#include "../router/AgentRouter.h"
#include "../workspace/Slots.h"
#include "OrchestratorConfig.h"
#include "OrchestratorStore.h"
#include "TaskGraph.h"

#include <QFileSystemWatcher>
#include <QHash>
#include <QLockFile>
#include <QMap>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantMap>

#include <functional>
#include <memory>

namespace zabot::orchestrator {

// Deterministic dynamic-graph multi-agent orchestrator (ADR-0015).
// Coordinates native ACP agents (INV-01) via AgentRouter, AgentPool, AgentBus, HubServer,
// WorktreeManager/CheckpointService/MergeService, and TaskGraph.
class OrchestratorEngine : public QObject
{
    Q_OBJECT
public:
    enum ExitCode { ExitCompleted = 0, ExitSetupFailed = 2, ExitStopped = 3, ExitLimit = 4, ExitFailed = 5 };

    struct Options {
        QString runId;
        QJsonObject configSnapshot;
        bool resume = false;
        QString zabotctlPath;
        QString goalOverride;
        QString runsFolder;      // where the run keeps its state; default: runsRoot()
        QString slotsFolder;     // temporary checkouts of the writers; default: <data>/workspaces
        QString refPrefix;       // default: refs/zabot/run/<run id>
        int maxSlots = 2;        // per repository (ADR-0023)
        qint64 minFreeBytes = 5LL * 1024 * 1024 * 1024;

        // Session of dev mode (ADR-0022): a conversation that stays open between requests. The orchestrator is the one
        // writer in `folder`; the other writers work in slots and their result is brought to `folder`.
        bool conversation = false;
        QString folder;
        bool readOnly = false;
        QString instructions;                      // added to the orchestrator's system prompt
        QSet<QString> firstChoiceOnly;             // roles that never move to the next agent of their list by themselves
        QHash<QString, QStringList> extraScopes;   // role, or "*", -> scopes of the hub
        QMap<QString, QString> agentEnv;
        QStringList agentWritable;
        QStringList agentReadable;
        QStringList removedVariables;
        QString toolsFolder;                       // programs that come first in the PATH of the agents
        QHash<QString, QString> resumeSessions;    // profile -> ACP session of an earlier run of this conversation
        std::optional<double> precomputedBaselineMetric; // skip redundant baseline re-measurement when matching targetRev
        QString precomputedBaselineRev;
        // Optional cross-epoch warm worker sharing (F2, ADR-0027/ADR-0028).
        // Caller retains ownership and must outlive the engine.
        pool::AgentPool *sharedPool = nullptr;
        QHash<int, workspace::Slot> *sharedIdleSlots = nullptr;
        QString sharedHubSocketPath;
    };

    // Tools that the owner of the engine adds to the hub. Returns false when it does not know the name.
    using ToolExtension = std::function<bool(const hub::Principal &principal, const QString &name, const QJsonObject &args,
                                             const hub::ToolReply &reply)>;

    // Optional real-time sinks into zabotcore StoreWriter (ADR-0020, INV-05).
    using EventSink = std::function<void(const QString &type, const QString &stream, const QJsonObject &payload)>;
    using OutcomeSink = std::function<void(const QString &profileId, const QString &agentId, const QString &model,
                                           const QString &role, const QString &effort,
                                           bool turnOk, bool hasVerify, bool verifyOk,
                                           int repairTurns, qint64 durationMs)>;

    OrchestratorEngine(OrchestratorConfig cfg, Options opts, QObject *parent = nullptr);
    ~OrchestratorEngine() override;

    void setEventSink(EventSink sink) { m_eventSink = std::move(sink); }
    void setOutcomeSink(OutcomeSink sink) { m_outcomeSink = std::move(sink); }
    void setPolicyHook(hub::PolicyHook hook) { m_hub.setPolicyHook(std::move(hook)); }
    void setApprovalHook(hub::ApprovalHook hook) { m_hub.setApprovalHook(std::move(hook)); }
    void setToolPinHook(hub::ToolPinHook hook) { m_hub.setToolPinHook(std::move(hook)); }
    void setToolExtension(ToolExtension extension) { m_toolExtension = std::move(extension); }
    // Summary of the conversation, for an agent that starts without it (new process that cannot load the old session).
    void setRecap(std::function<QString()> recap) { m_recap = std::move(recap); }
    void setProxyUrl(const QString &url) { m_proxyUrl = url; }
    router::AgentRouter &router() { return m_router; }
    const OrchestratorConfig &config() const { return m_cfg; }

    bool start(QString *error);
    void requestStop(const QString &reason, const QString &status = QStringLiteral("stopped"));
    // Sends a follow-up goal prompt (used by `zabotctl acp` for multi-turn sessions).
    void sendUserPrompt(const QString &prompt);

    // Conversation only.
    bool isWorking() const;
    // Stops the turn and the tasks. The conversation goes on with the next prompt.
    void interrupt();
    // One read-only turn of the first agent of a role, outside the conversation and without tools.
    void runRoleTurn(const QString &role, const QString &prompt, std::function<void(bool ok, const QString &text)> done);
    QHash<QString, QString> agentSessions() const { return m_agentSessions; }

    QString runId() const { return m_state.runId; }
    QString runDir() const { return m_runDir; }
    QString status() const { return m_state.status; }
    QString finalSummary() const { return m_state.finalSummary; }
    QList<TaskRecord> tasks() const { return m_graph.allTasks(); }
    static QString newRunId(const QString &name);

signals:
    void log(const QString &line);
    void textDelta(const QString &text);
    void thoughtDelta(const QString &text);
    void planChanged(const QVariantList &entries);
    void toolActivity(const QString &taskId, const QString &title, const QString &status);
    void toolDetails(const QString &taskId, const QVariantMap &tool);
    void ready();
    void turnStarted();
    void turnMeasured(const QString &agent, const QString &account, const QJsonObject &metrics); // the orchestrator's turns and the tasks'
    void turnFinished(bool ok, const QString &text, const QString &error);
    void idle();              // nothing is running and nothing is waiting: the owner's turn
    void finished(int exitCode);

private:
    struct Waiter {
        quint64 id = 0;
        QStringList taskIds;
        bool waitAll = false;
        QHash<QString, QString> initialStatuses;
        QTimer *timer = nullptr;
        hub::ToolReply reply;
    };

    struct MetricJob {
        QString cwd;
        int samples = 1;
        QString logTag;
        std::function<void(bool ok, std::optional<double> val, const QList<double> &raw, const QString &err)> done;
    };

    struct RsiProposal {
        QString taskId;
        QString candidateRev;
        QString baseRev;
        double candidateMetric = 0.0;
    };

    void prepare();
    void ensureIntegrationCheckout(std::function<void(bool ok, const QString &err)> done);
    void updateIntegrationCheckout(const QString &rev, std::function<void(bool ok, const QString &err)> done);
    void startOrchestratorTurn(const QString &prompt);
    void onOrchestratorTurn(const pool::TurnResult &r);
    void maybeWakeOrchestrator();
    void revertWave(const QString &rollback, std::function<void()> done);
    void finishRsiWaveAndContinue();
    void scheduleCooldownRetry(const QString &role, qint64 untilMs, const QString &taskId);
    void scheduleReadyTasks();
    void startTask(const QString &taskId);
    void prepareTaskFolder(const QString &taskId);
    void takeTaskSlot(const QString &taskId);
    void retrySlotWaiters();
    void closeTask(const QString &taskId);
    void reserveTaskProfile(const QString &taskId, const QString &profileId);
    void releaseTaskProfile(const QString &taskId);
    void bringToFolder(const QString &taskId);
    QString pickProfile(router::SelectionRequest req) const;
    void addSessionEnvironment(pool::SessionConfig &sc, const hub::Principal &p) const;
    QStringList scopesFor(const QString &role) const;
    void afterFolderWork(std::function<void(std::function<void()> next)> work);
    void nextFolderWork();
    void settleConversation();
    void runTaskAgent(const QString &taskId, const QString &prompt);
    void onTaskTurn(const QString &taskId, const pool::TurnResult &r);
    void finalizeWriteTask(const QString &taskId);
    void scrubProtectedPaths(const QString &worktreePath, const QString &baseRev,
                             std::function<void(bool ok, const QStringList &reverted, const QString &err)> done);
    void hasBinaryChanges(const QString &worktreePath, const QString &baseRev,
                          std::function<void(bool hasBinary, const QStringList &files)> done);
    bool isProtectedPath(const QString &relPath) const;
    void runVerify(const QString &taskId, const QString &cwd, std::function<void(bool ok, const QString &out)> done);
    void integrateTask(const QString &taskId, int casAttempt);
    void completeTask(const QString &taskId, const QString &summary);
    void failTask(const QString &taskId, const QString &error);
    void runMetricCheck(std::function<void(bool ok, std::optional<double> val, const QString &err)> done);
    void runMetricSamples(const QString &cwd, int samples, const QString &logTag,
                          std::function<void(bool ok, std::optional<double> val, const QList<double> &raw, const QString &err)> done);
    void drainMetricQueue();
    void runMetricSampleStep(const QString &cwd, int remaining, const QString &logTag, QList<double> acc,
                             std::function<void(bool ok, std::optional<double> val, const QList<double> &raw, const QString &err)> done);
    bool isBetterMetric(double candidate, std::optional<double> best) const;
    void recordRsiEvent(RsiRecord rec);
    void drainRsiProposalQueue();
    void finalizeRsiAccept(const RsiProposal &prop, const QString &finalRev, double finalMetric,
                           const QString &via, bool confirmed);

    // Hub tool execution (scoped by Principal).
    void handleHubTool(const hub::Principal &p, const QString &name, const QJsonObject &args, hub::ToolReply reply);
    void toolTaskCreate(const hub::Principal &p, const QJsonObject &args, hub::ToolReply reply);
    void toolTaskStatus(const QJsonObject &args, hub::ToolReply reply);
    void toolTaskWait(const QJsonObject &args, hub::ToolReply reply);
    void toolTaskResult(const QJsonObject &args, hub::ToolReply reply);
    void toolTaskCancel(const QJsonObject &args, hub::ToolReply reply);
    void toolHandoff(const hub::Principal &p, const QJsonObject &args, hub::ToolReply reply);
    void toolBoardRead(const QJsonObject &args, hub::ToolReply reply);
    void toolBoardWrite(const hub::Principal &p, const QJsonObject &args, hub::ToolReply reply);
    void toolArtifactPut(const hub::Principal &p, const QJsonObject &args, hub::ToolReply reply);
    void toolArtifactGet(const QJsonObject &args, hub::ToolReply reply);
    void toolAgentsAvailable(const QJsonObject &args, hub::ToolReply reply);
    void toolMessageAgent(const hub::Principal &p, const QJsonObject &args, hub::ToolReply reply);
    void toolGoalStatus(const QJsonObject &args, hub::ToolReply reply);
    void toolGoalStop(const QJsonObject &args, hub::ToolReply reply);

    void notifyWaiters(const QString &changedTaskId);
    void resolveWaiter(int index, bool timedOut);
    void emitPlan();
    void persist();
    void event(const QString &type, const QString &stream, const QJsonObject &payload);
    void say(const QString &line);
    void onControlChanged();
    void beginShutdown(const QString &status, const QString &reason);
    void finishRun(const QString &status, const QString &reason, int exitCode);

    QString orchestratorSystemPrompt() const;
    QString initialOrchestratorPrompt() const;
    QString wakeupOrchestratorPrompt() const;
    QString taskSystemPrompt(const TaskRecord &t) const;
    QString taskUserPrompt(const TaskRecord &t) const;
    goals::SandboxPolicy buildSandbox(const goals::AgentProfile &profile, const QString &cwd, bool isCommand = false,
                                      bool readOnly = false) const;
    QProcessEnvironment commandEnv() const;
    bool hitsMetricTarget(double value) const;

    OrchestratorConfig m_cfg;
    Options m_opts;
    OrchestratorState m_state;
    QString m_runDir;
    QString m_integrationDir;
    std::unique_ptr<OrchestratorStore> m_store;
    std::unique_ptr<QLockFile> m_lock;
    QFileSystemWatcher m_watcher;
    QTimer m_waveWatchdog;
    qint64 m_waveStartedMs = 0;
    QJsonObject m_waveUsage;
    bool m_retryingOrch = false;
    QTimer m_deadlineTimer;
    QTimer m_heartbeat;
    bool m_storageFailed = false;
    QTimer m_cooldownTimer;
    QTimer m_wavePauseTimer;

    TaskGraph m_graph;
    router::AgentRouter m_router;
    pool::AgentPool m_ownedPool;
    pool::AgentPool &m_pool;
    bus::AgentBus m_bus;
    hub::HubServer m_hub;

    hub::Principal m_orchPrincipal;
    QHash<QString, hub::Principal> m_taskPrincipals;
    QHash<QString, QString> m_taskEfforts;
    QHash<QString, QString> m_taskPoolKeys;     // taskId -> AgentPool key (may be reusable slot-* key)
    QHash<QString, QString> m_reservedProfiles; // taskId -> profileId held for router busySessions accounting
    QString m_orchEffort;
    QHash<QString, QString> m_pendingBusReplies;
    QList<Waiter> m_waiters;
    quint64 m_nextWaiterId = 1;

    bool m_orchBusy = false;
    bool m_orchDoneWave = false;
    bool m_needWakeup = false;
    bool m_metricRunning = false;
    bool m_metricJobActive = false;
    QList<MetricJob> m_metricQueue;
    bool m_rsiBaselineRunning = false;
    bool m_rsiProposalBusy = false;
    bool m_waveImproved = false;
    int m_waveTaskCount = 0;
    bool m_orchForceEscalate = false;
    QString m_pendingOrchPrompt;
    QList<RsiProposal> m_rsiProposalQueue;
    bool m_stopRequested = false;
    bool m_finished = false;
    QString m_stopStatus;
    QString m_stopReason;
    QString m_lastOrchText;
    QString m_lastWaveNote;
    // Slots of the running writers, and the tasks that wait for one.
    QHash<QString, workspace::Slot> m_taskSlots;
    QHash<int, workspace::Slot> m_idleWarmSlots; // locked slots kept for warm ACP worker reuse (ADR-0027)
    QHash<QString, qint64> m_slotWaiters;
    QHash<QString, bool> m_slotAsking;   // request in progress -> something changed since it was made
    QTimer m_slotTimer;
    // Snapshots and merges of the session's folder run one at a time.
    QList<std::function<void(std::function<void()>)>> m_folderWork;
    bool m_folderBusy = false;
    QStringList m_userPrompts;
    QHash<QString, QString> m_agentSessions;
    QString m_orchKey;
    QString m_lastPrompt;
    int m_wakeups = 0;
    bool m_ready = false;
    bool m_interrupted = false;
    ToolExtension m_toolExtension;
    std::function<QString()> m_recap;

    EventSink m_eventSink;
    OutcomeSink m_outcomeSink;
    QString m_proxyUrl;
};

} // namespace zabot::orchestrator
