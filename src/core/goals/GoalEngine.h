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

    GoalEngine(GoalSpec spec, Options opts, QObject *parent = nullptr);
    ~GoalEngine() override;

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
    struct NodeRun {
        enum class St { Pending, Running, Done, Failed } st = St::Pending;
        QString output;
        QString profile;
        QString slotKey;
        int attempts = 0;
        bool timedOut = false;  // a writing turn of this node hit its time limit (partial work may be salvaged)
        QSet<QString> tried;
    };
    struct Lane {
        int index = 0;
        QString dir;     // worktree root
        QString cwd;     // project directory inside the worktree
        QVector<NodeRun> nodes;
        bool failed = false;
        QString failReason;
        QString failKind;  // stable reason code (see events.yaml: goals.lane_failed.kind)
        bool finished = false;
        int running = 0;
        bool changed = false;
        QString commit;
        std::optional<double> metric;
        bool verified = false;
        QString summary;
        QStringList agentsUsed;
    };

    // setup
    void prepare();
    void ensureWorktrees(int lane, std::function<void(bool, QString)> done);
    void resetLane(int lane, std::function<void(bool, QString)> done);
    void runBaseline();

    // iteration
    void startIteration();
    void scheduleNodes(int lane);
    void startAgentNode(int lane, int node);
    void onAgentTurn(quint64 gen, int lane, int node, const TurnResult &r);
    bool salvageNode(int lane, int node);
    void retryOrFailNode(int lane, int node, const TurnResult &r);
    void reportStall(int iteration);
    void startCommandNode(int lane, int node);
    void finalizeLane(int lane);
    void commitLane(int lane, std::function<void()> next);
    void measureLane(int lane, std::function<void()> next);
    void verifyLane(int lane, std::function<void()> next);
    void failLane(int lane, const QString &kind, const QString &reason);
    void laneDone(int lane);
    void concludeIteration();
    void scheduleNext(int delayS, const QString &why);

    // measurement
    void measure(int lane, const QString &laneDir, const QString &cwd, const QString &candidateCommit,
                 std::function<void(std::optional<double>, QString)> done);
    void measureOnce(int lane, const QString &laneDir, const QString &cwd, const QString &candidateCommit, int sample,
                 std::function<void(std::optional<double>, QString)> done);
    void judge(int lane, const QString &laneDir, const QString &diff, int attempt, QSet<QString> tried,
               std::function<void(std::optional<double>, QString)> done);

    // agents
    QString pickProfile(const QString &role, int lane, const QSet<QString> &exclude) const;
    bool profileAvailable(const QString &profile) const;
    qint64 earliestAvailability(const QStringList &roles) const;
    QStringList rolesInUse() const;
    AgentSlot *obtainSlot(const QString &key, const QString &profile, const QString &cwd);
    void recordTurn(const QString &profile, const TurnResult &r, const QString &context,
                    const QJsonObject &where = QJsonObject());

    // monitor
    void triggerMonitor(const QString &why);
    void onMonitorTurn(const QString &profile, const TurnResult &r);

    // prompts
    QString readInstructions(QByteArray *hash) const;
    QString goalBlock() const;
    QString historyBlock(int maxRows) const;
    QString monitorBlock(int lane) const;
    QString agentPrompt(int lane, int node, AgentSlot *slot, const QString &slotKey);
    QString monitorPrompt() const;

    // utilities
    bool improves(double candidate) const;
    bool goalReached() const;
    QString fmtMetric(const std::optional<double> &m) const;
    QProcessEnvironment commandEnv(int lane) const;
    SandboxPolicy agentSandbox(const AgentProfile &profile, const QString &cwd) const;
    ProcessTask *shell(const QString &command, const QString &cwd, int timeoutMs, const QProcessEnvironment &env,
                       const QString &logPath, std::function<void(const ProcessResult &)> done);
    void checkLaneGitLink(int lane);
    ProcessTask *track(ProcessTask *t);
    void persist();
    void event(const QString &type, const QJsonObject &payload);
    void say(const QString &line);
    void finishRun(const QString &status, const QString &reason);
    void onControlChanged();

    GoalSpec m_spec;
    Options m_opts;
    RunState m_state;
    QString m_runDir;
    std::unique_ptr<RunStore> m_store;
    std::unique_ptr<QLockFile> m_lock;
    QFileSystemWatcher m_watcher;
    QTimer m_waitTimer;
    QTimer m_monitorTimer;
    QTimer m_deadlineTimer;
    QTimer m_forceStopTimer;
    std::function<void()> m_waitAction;

    QVector<Lane> m_lanes;
    QHash<int, QByteArray> m_laneGitLink;  // expected contents of each worktree's .git file
    quint64 m_gen = 0;
    bool m_inIteration = false;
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
    qint64 m_startedMs = 0;
};

} // namespace zabot::goals
