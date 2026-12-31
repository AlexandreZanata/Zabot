#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace zabot::orchestrator {

struct TaskBudget {
    qint64 maxTokens = 0;
    qint64 maxCostMicros = 0;
    int maxMinutes = 0;
    QJsonObject toJson() const;
    static TaskBudget fromJson(const QJsonObject &o);
};

// Task lifecycle aligned with docs/architecture/orchestrator.md §2.
// Status: queued | working | input_required | completed | failed | cancelled | interrupted
// Substatus (when working): running | waiting_children | integrating
struct TaskRecord {
    QString taskId;
    QString runId;
    QString parentTaskId;
    int depth = 0;                  // 0 = orchestrator child, max 3
    qint64 seq = 0;                 // creation order (tie-break in ready queue)

    QString title;
    QString prompt;
    QString role = QStringLiteral("implement");     // implement | review | test | research | integrate
    QString requestedAgent;
    QString requestedModel;
    QString workspaceMode = QStringLiteral("new");  // new | inherit | readonly
    QStringList dependsOn;
    bool verify = true;
    int priority = 0;
    TaskBudget budget;
    QString idempotencyKey;

    QString status = QStringLiteral("queued");
    QString substatus = QStringLiteral("queued");
    QString assignedProfile;
    QString assignedAgent;          // native provider id (claude-code, opencode, codex...)
    QString assignedAccount;
    bool warmStart = false;
    QString principalId;

    QString worktreePath;
    QString branchRef;
    QString baseRev;
    QString headCommit;
    QString lastCheckpointRef;
    QString mergedCommit;
    QString diffStat;
    bool verified = false;
    int verifyAttempts = 0;
    int attempts = 0;
    int wave = 0;
    std::optional<double> metric;
    QString metricOutcome; // kept | discarded | metric_failed | binary_rejected | no_changes | unconfirmed
    QString summary;
    QString error;
    QStringList artifacts;
    QJsonObject usage;
    qint64 createdAtMs = 0;
    qint64 updatedAtMs = 0;
    qint64 bootEpoch = 0;

    bool isTerminal() const;
    bool isActive() const;
    QJsonObject toJson() const;
    static TaskRecord fromJson(const QJsonObject &o);
};

// Dynamic DAG of orchestrator tasks with cycle detection, depth cap, and idempotency keys.
class TaskGraph
{
public:
    static constexpr int kMaxDepth = 3;

    struct AddResult {
        bool ok = false;
        bool deduplicated = false;
        QString taskId;
        QString error;
    };

    AddResult addTask(TaskRecord task, int maxTasks = 64);
    TaskRecord *find(const QString &taskId);
    const TaskRecord *find(const QString &taskId) const;
    QString findByIdempotencyKey(const QString &key) const;
    QList<TaskRecord> allTasks() const;
    QList<QString> taskIds() const { return m_order; }

    // Ready queued tasks whose dependencies are all completed, ordered by priority desc, seq asc.
    QList<TaskRecord> readyTasks() const;
    // Direct and transitive dependents of taskId.
    QStringList dependents(const QString &taskId, bool recursive = true) const;
    // Cancels taskId (and optionally its dependents); returns all cancelled task ids.
    QStringList cancelTask(const QString &taskId, const QString &reason, bool cascade = true);
    // Returns true if any task dependency failed or was cancelled (so this task can never run).
    bool hasFailedDependency(const QString &taskId, QString *failedDep = nullptr) const;
    // Marks stale working tasks from an older boot_epoch as interrupted for ResumeManager.
    QStringList markInterruptedFromOldEpoch(qint64 currentEpoch);
    // Re-queues interrupted tasks (resetting active flags, preserving commits/idempotency).
    QStringList requeueInterrupted();
    // Provider ids of direct dependencies (used for cross-vendor review diversity).
    QSet<QString> dependencyProviders(const QString &taskId) const;

    bool allTerminal() const;
    int activeCount() const;
    int queuedCount() const;
    int completedCount() const;
    int failedCount() const;

    QJsonObject toJson() const;
    void fromJson(const QJsonObject &o);

private:
    bool createsCycle(const QString &newId, const QStringList &deps) const;
    bool reaches(const QString &from, const QString &target) const;

    QList<QString> m_order;
    QHash<QString, TaskRecord> m_tasks;
    QHash<QString, QString> m_idempotency;  // idempotencyKey -> taskId
    qint64 m_nextSeq = 1;
};

} // namespace zabot::orchestrator
