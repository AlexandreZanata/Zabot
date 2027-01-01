#pragma once

#include "AgentSlot.h"
#include "ProcessTask.h"
#include "GoalSpec.h"
#include "RunStore.h"

#include <QFileSystemWatcher>
#include <QHash>
#include <QLockFile>
#include <QObject>
#include <QPointer>
#include <QProcessEnvironment>
#include <QSet>
#include <QTimer>
#include <QVector>

#include <functional>
#include <memory>
#include <optional>

namespace zabot::goals {

class ProcessTask;

// Continuous-goal engine (ADR-0010). Runs iterations until the goal is met, the owner asks it to
// stop or a limit declared in the spec is reached. Errors never end the loop.
class GoalEngine : public QObject
{
    Q_OBJECT
public:
    enum ExitCode { ExitGoalMet = 0, ExitSetupFailed = 2, ExitStopped = 3, ExitLimit = 4 };

    struct Options {
        QString runId;      // empty = generate
        bool resume = false;
    };

    // Optional real-time sinks into zabotcore StoreWriter (ADR-0020, INV-05).
    using EventSink = std::function<void(const QString &type, const QString &stream, const QJsonObject &payload)>;
    using OutcomeSink = std::function<void(const QString &profileId, const QString &agentId, const QString &model,
                                           const QString &role, const QString &effort,
                                           bool turnOk, bool hasVerify, bool verifyOk,
                                           int repairTurns, qint64 durationMs)>;

    GoalEngine(GoalSpec spec, Options opts, QObject *parent = nullptr);
    ~GoalEngine() override;

    void setEventSink(EventSink sink) { m_eventSink = std::move(sink); }
    void setOutcomeSink(OutcomeSink sink) { m_outcomeSink = std::move(sink); }
    void setProxyUrl(const QString &url) { m_proxyUrl = url; }

    // Synchronous checks (directories, lock, state). The rest is asynchronous.
    bool start(QString *error);
    void requestStop(const QString &reason, const QString &status = QStringLiteral("stopped"));

    QString runId() const { return m_state.runId; }
    QString runDir() const { return m_runDir; }

    static QString newRunId(const QString &name);
    static std::optional<QJsonObject> extractJsonObject(const QString &text);

signals:
    void log(const QString &line);
    void finished(int exitCode);

private:
    using Alive = std::function<bool()>;
    using MetricDone = std::function<void(std::optional<double>, QString)>;

    struct NodeRun {
        enum class St { Pending, Running, Done, Failed } st = St::Pending;
        QString output;
        QString profile;
        QString slotKey;
        int attempts = 0;
        bool timedOut = false;  // a writing turn of this node hit its time limit (partial work may be salvaged)
        bool salvaged = false;  // the node ended with profile's partial work after a timeout (salvageNode)
        QSet<QString> tried;
    };
    // A lane is an independent loop of attempts (ADR-0012): reset to best → graph → commit → measure → propose.
    struct Lane {
        int index = 0;
        QString dir;     // worktree root
        QString cwd;     // project directory inside the worktree
        // loop state (kept across attempts)
        int iteration = 0;            // attempts started by this lane; (iteration, lane) identifies an attempt
        int consecutiveFailures = 0;  // attempts in a row without a valid candidate (backoff)
        quint64 gen = 0;              // attempt generation: callbacks of an older attempt are ignored
        bool active = false;          // an attempt is in progress (graph, measurement or proposal)
        bool capped = false;          // loop.max_iterations reached
        // current attempt
        QString base;                       // best commit the attempt started from
        std::optional<double> baseMetric;   // best metric when the attempt started
        QVector<NodeRun> nodes;
        int teamSize = 0;
        bool integrationSkipped = false;
        QString nextHypothesis;
        QJsonObject contributions;
        bool failed = false;
        QString failReason;
        QString failKind;  // stable reason code (see events.yaml: goals.lane_failed.kind)
        bool settled = false;  // laneDone already ran for this attempt
        int running = 0;
        QString commit;
        std::optional<double> metric;
        bool verified = false;
        bool verifyFailed = false;  // goal.verify ran on the candidate's own tree (built on an older best) and failed
        QString summary;
        QStringList agentsUsed;
        QString measureTag;  // suffix of the measurement logs ("" or "-rebase<n>")
        // the candidate replayed onto a newer best (three-way merge), measured again
        QString rebasedCommit;
        QString rebasedBase;
        std::optional<double> rebasedMetric;
        bool rebasedVerified = false;
        bool rebasedVerifyFailed = false;
        int rebases = 0;
        bool rebaseConflict = false;
        // goal.metric.confirm_samples: candidates of this attempt already measured again, and whether a confirmation
        // took back an improvement (the candidate is then discarded as "unconfirmed")
        QSet<QString> confirmed;
        bool unconfirmed = false;
        // goal.metric.paired (ADR-0013): the seeds the candidate and the combination were measured on, the commit each
        // was built on measured again on the same seeds, and the current best measured on an option's seeds at the
        // proposal when best is no longer that option's base (keyed by the option's commit)
        QVector<quint64> seeds;
        std::optional<double> baseRef;
        QVector<quint64> rebasedSeeds;
        std::optional<double> rebasedBaseRef;
        struct BestRef {
            QString best;                  // the best commit that was measured
            std::optional<double> value;   // its value on the option's seeds (empty: the measurement failed)
            QString error;
        };
        QHash<QString, BestRef> bestRefs;
        QHash<QString, double> confirmedValues;  // paired: the goal confirmation's fresh value, stored when kept
        int bestReferences = 0;                  // proposal-time references of this attempt (log names)
        // goal.verify.repair_turns (ADR-0014): repair turns used by this attempt, the output of the last
        // verification and the candidate commit the current repair started from
        int repairs = 0;
        QString verifyOutput;
        QString repairedFrom;
    };
    enum class Outcome { Kept, Discarded, Failed };

    // setup
    void prepare();
    void ensureWorktrees(int lane, std::function<void(bool, QString)> done);
    void resetLane(int lane, const QString &commit, std::function<void(bool, QString)> done);
    void initLanes();
    void runBaseline();

    // lane loop
    void startLanes();
    void startAttempt(int lane);
    void scheduleLane(int lane, int delayS, const QString &why);
    void scheduleNodes(int lane);
    void planTeam(Lane &lane);
    bool canSkipIntegration(const Lane &lane) const;
    void rememberTeam(const Lane &lane, bool kept);
    void verifyWithAnalysis(int lane, std::function<void(bool, QString)> done);
    void startAgentNode(int lane, int node);
    void onAgentTurn(quint64 gen, int lane, int node, const TurnResult &r);
    bool salvageNode(int lane, int node);
    void retryOrFailNode(int lane, int node, const TurnResult &r);
    void reportStall(int lane);
    void startCommandNode(int lane, int node);
    void finalizeLane(int lane);
    void commitLane(int lane, std::function<void()> next);
    void measureLane(int lane, std::function<void()> next);
    void verifyLane(int lane, std::function<void()> next);
    void failLane(int lane, const QString &kind, const QString &reason);
    void laneDone(int lane);
    void finishAttempt(int lane, Outcome outcome);
    void recordHistory(const Lane &l, const QString &status, const QString &reason, const QString &commit,
                       const std::optional<double> &metric);
    bool anyActive() const;
    void finishIfIdle();

    // proposals (serialized; compare-and-swap on best)
    void queueProposal(int lane);
    void pumpProposals();
    void releaseProposal(int lane);
    void propose(int lane);
    void rebaseCandidate(int lane);
    void confirmCandidate(int lane, const QString &commit, const QString &baseCommit, double measured);
    void measureBestReference(int lane, const QString &commit, const QVector<quint64> &seeds, double candidateMetric);
    void keepCandidate(int lane, const QString &commit, const std::optional<double> &metric, bool verified,
                       const QString &via, const std::optional<double> &reference);
    void discardCandidate(int lane, const QString &kind, const QString &reason,
                          const std::optional<double> &reference = std::nullopt);
    void failProposal(int lane, const QString &kind, const QString &reason);

    // measurement
    void measure(int lane, const QString &laneDir, const QString &cwd, const QString &baseCommit,
                 const QString &candidateCommit, Alive alive, MetricDone done);
    void measureSamples(int lane, const QString &laneDir, const QString &cwd, const QString &baseCommit,
                        const QString &candidateCommit, const QVector<quint64> &seeds, Alive alive, MetricDone done);
    void measureOnce(int lane, const QString &laneDir, const QString &cwd, const QString &baseCommit,
                     const QString &candidateCommit, int sample, quint64 seed, Alive alive, MetricDone done);
    // goal.metric.paired: measures `reference` on the candidate's seeds in the lane's worktree (left at `reference`)
    void measureReference(int lane, const QString &reference, const QString &candidate, double candidateMetric,
                          const QVector<quint64> &seeds, const QString &against, const QString &tag, Alive alive,
                          MetricDone done);
    void judge(int lane, const QString &laneDir, const QString &diff, int attempt, QSet<QString> tried, Alive alive,
               MetricDone done);
    void verifyCandidate(int lane, Alive alive, std::function<void(bool verified, QString error)> done);
    // goal.verify.repair_turns (ADR-0014): gives the candidate's agent one turn to make the verification pass; the
    // repaired tree is then committed, measured and verified again. False when no repair can run.
    bool requestRepair(int lane, const QString &reason);
    // A node that no other agent can retry: salvage its timed-out partial work if the worktree really holds some,
    // otherwise fail the lane with kind and reason.
    void endNodeWithoutRetry(int lane, int node, const QString &kind, const QString &reason);
    bool retryAgentAvailable(int lane, int node) const;
    void onRepairTurn(quint64 gen, int lane, int node, const QString &profile, const QString &reason,
                      const TurnResult &r);
    // Under workspace.protected the lane is made to hold exactly what its HEAD holds: untracked and ignored files
    // are removed and tracked files changed since HEAD are restored (goals.protected_reverted, stage measurement).
    void scrubProtected(int lane, std::function<void(bool ok, QString error)> done);
    // Every metric and verification command: scrubProtected, then the command in the sandbox. A failed scrub is a
    // command that did not start. stdinData goes to the command's standard input (the metric's seed, ADR-0013).
    void runMeasured(int lane, const QString &command, const QString &cwd, int timeoutMs, const QProcessEnvironment &env,
                     const QString &logPath, Alive alive, std::function<void(const ProcessResult &)> done,
                     const QByteArray &stdinData = QByteArray());

    // agents
    QString pickProfile(const QString &role, int lane, const QSet<QString> &exclude) const;
    bool profileAvailable(const QString &profile) const;
    qint64 earliestAvailability(const QStringList &roles) const;
    QStringList rolesInUse() const;
    AgentSlot *obtainSlot(const QString &key, const QString &profile, const QString &cwd, bool readOnly = false);
    void recordTurn(const QString &profile, const TurnResult &r, const QString &context,
                    const QJsonObject &where = QJsonObject());

    // monitor
    void triggerMonitor(const QString &why);
    void onMonitorTurn(const QString &profile, const TurnResult &r);
    void applyGraphPatch(const QString &profile, const QJsonObject &patch);

    // prompts
    QString readInstructions(QByteArray *hash) const;
    QString goalBlock() const;
    QString historyBlock(int maxRows) const;
    QString monitorBlock(int lane) const;
    QString agentPrompt(int lane, int node, AgentSlot *slot, const QString &slotKey);
    QString repairPrompt(int lane, int node, AgentSlot *slot, const QString &slotKey);
    QString instructionsBlock(AgentSlot *slot, const QString &slotKey);
    QString rulesBlock(int lane, const NodeSpec &node) const;
    QString monitorPrompt() const;

    // utilities
    bool beats(double candidate, const std::optional<double> &reference) const;
    bool improves(double candidate) const;
    bool improvesOn(double candidate, const std::optional<double> &pairedRef, const std::optional<double> &stored) const;
    bool goalReached() const;
    bool hitsTarget(double metric) const;
    QString fmtMetric(const std::optional<double> &m) const;
    int laneIteration(int lane) const;
    QString laneLog(int lane, const QString &what) const;
    Alive laneAlive(int lane) const;
    QProcessEnvironment commandEnv(int lane) const;
    SandboxPolicy agentSandbox(const AgentProfile &profile, const QString &cwd) const;
    // stdinData, if any, is written to the command's standard input, which is then closed (otherwise /dev/null).
    ProcessTask *shell(const QString &command, const QString &cwd, int timeoutMs, const QProcessEnvironment &env,
                       const QString &logPath, std::function<void(const ProcessResult &)> done,
                       const QByteArray &stdinData = QByteArray());
    void checkLaneGitLink(int lane);
    ProcessTask *track(ProcessTask *t);
    void persist();
    void event(const QString &type, const QJsonObject &payload);
    void say(const QString &line);
    void beginShutdown(const QString &status, const QString &reason);
    void finishRun(const QString &status, const QString &reason);
    void onControlChanged();

    GoalSpec m_spec;
    Options m_opts;
    RunState m_state;
    QString m_runDir;
    std::unique_ptr<RunStore> m_store;
    std::unique_ptr<QLockFile> m_lock;
    QFileSystemWatcher m_watcher;
    QTimer m_monitorTimer;
    QTimer m_deadlineTimer;
    QTimer m_heartbeat;
    bool m_storageFailed = false;
    QTimer m_forceStopTimer;

    QVector<Lane> m_lanes;              // created once (initLanes); never resized afterwards
    QVector<QTimer *> m_laneTimers;     // per-lane wait before the next attempt (pause, backoff, cooldown)
    QList<int> m_proposals;             // lanes with a measured candidate, in arrival order
    int m_proposing = -1;               // lane whose proposal is being decided (-1 = none)
    bool m_rebaseUnavailable = false;   // git without merge-tree --merge-base (< 2.40)
    quint64 m_gen = 0;                  // baseline generation
    bool m_baselineRunning = false;
    bool m_preparing = false;

    QHash<QString, AgentSlot *> m_slots;
    QHash<QString, QByteArray> m_slotInstrHash;
    QHash<QString, int> m_slotEpoch;
    int m_sessionEpoch = 0;
    QSet<ProcessTask *> m_tasks;

    bool m_monitorBusy = false;
    AgentSlot *m_monitorSlot = nullptr;
    bool m_stopRequested = false;
    QString m_stopStatus;
    QString m_stopReason;
    bool m_finished = false;
    int m_attemptsOnResume = 0;
    EventSink m_eventSink;
    OutcomeSink m_outcomeSink;
    QString m_proxyUrl;
};

} // namespace zabot::goals
