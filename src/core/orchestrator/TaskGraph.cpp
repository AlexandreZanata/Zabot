#include "TaskGraph.h"

#include <QDateTime>
#include <QSet>
#include <QUuid>

#include <algorithm>

namespace zabot::orchestrator {

namespace {

qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

} // namespace

QJsonObject TaskBudget::toJson() const
{
    QJsonObject o;
    if (maxTokens > 0) o.insert("max_tokens", double(maxTokens));
    if (maxCostMicros > 0) o.insert("max_cost_micros", double(maxCostMicros));
    if (maxMinutes > 0) o.insert("max_minutes", maxMinutes);
    return o;
}

TaskBudget TaskBudget::fromJson(const QJsonObject &o)
{
    TaskBudget b;
    b.maxTokens = qMax<qint64>(0, qint64(qBound(0.0, o.value("max_tokens").toDouble(0.0), 1e18)));
    b.maxCostMicros = qMax<qint64>(0, qint64(qBound(0.0, o.value("max_cost_micros").toDouble(0.0), 1e18)));
    // Keep max_minutes inside QTimer's int millisecond range: (2^31-1)/60000 == 35791.
    b.maxMinutes = qBound(0, o.value("max_minutes").toInt(0), 35791);
    return b;
}

bool TaskRecord::isTerminal() const
{
    return status == QLatin1String("completed")
            || status == QLatin1String("failed")
            || status == QLatin1String("cancelled");
}

bool TaskRecord::isActive() const
{
    return status == QLatin1String("working");
}

QJsonObject TaskRecord::toJson() const
{
    QJsonObject o;
    o.insert("task_id", taskId);
    o.insert("run_id", runId);
    if (!parentTaskId.isEmpty()) o.insert("parent_task_id", parentTaskId);
    o.insert("depth", depth);
    o.insert("seq", double(seq));
    o.insert("title", title);
    o.insert("prompt", prompt);
    o.insert("role", role);
    if (!requestedAgent.isEmpty()) o.insert("requested_agent", requestedAgent);
    if (!requestedModel.isEmpty()) o.insert("requested_model", requestedModel);
    o.insert("workspace", workspaceMode);
    o.insert("depends_on", QJsonArray::fromStringList(dependsOn));
    o.insert("verify", verify);
    o.insert("priority", priority);
    const QJsonObject b = budget.toJson();
    if (!b.isEmpty()) o.insert("budget", b);
    o.insert("idempotency_key", idempotencyKey);
    o.insert("status", status);
    o.insert("substatus", substatus);
    if (!assignedProfile.isEmpty()) o.insert("assigned_profile", assignedProfile);
    if (!assignedAgent.isEmpty()) o.insert("agent", assignedAgent);
    if (!assignedAccount.isEmpty()) o.insert("account", assignedAccount);
    o.insert("warm", warmStart);
    if (!principalId.isEmpty()) o.insert("principal_id", principalId);
    if (!worktreePath.isEmpty()) o.insert("worktree_path", worktreePath);
    if (!branchRef.isEmpty()) o.insert("branch", branchRef);
    if (!baseRev.isEmpty()) o.insert("base_rev", baseRev);
    if (!headCommit.isEmpty()) o.insert("head_commit", headCommit);
    if (!lastCheckpointRef.isEmpty()) o.insert("last_checkpoint_ref", lastCheckpointRef);
    if (!mergedCommit.isEmpty()) o.insert("merged_commit", mergedCommit);
    if (!diffStat.isEmpty()) o.insert("diffstat", diffStat);
    o.insert("verified", verified);
    o.insert("verify_attempts", verifyAttempts);
    o.insert("attempts", attempts);
    if (wave > 0) o.insert("wave", wave);
    if (metric) o.insert("metric", *metric);
    if (!metricOutcome.isEmpty()) o.insert("metric_outcome", metricOutcome);
    if (!summary.isEmpty()) o.insert("summary", summary);
    if (!error.isEmpty()) o.insert("error", error);
    if (!artifacts.isEmpty()) o.insert("artifacts", QJsonArray::fromStringList(artifacts));
    if (!usage.isEmpty()) o.insert("usage", usage);
    o.insert("created_at_ms", double(createdAtMs));
    o.insert("updated_at_ms", double(updatedAtMs));
    o.insert("boot_epoch", double(bootEpoch));
    return o;
}

TaskRecord TaskRecord::fromJson(const QJsonObject &o)
{
    TaskRecord t;
    t.taskId = o.value("task_id").toString();
    t.runId = o.value("run_id").toString();
    t.parentTaskId = o.value("parent_task_id").toString();
    t.depth = o.value("depth").toInt();
    t.seq = qint64(o.value("seq").toDouble());
    t.title = o.value("title").toString();
    t.prompt = o.value("prompt").toString();
    t.role = o.value("role").toString(QStringLiteral("implement"));
    t.requestedAgent = o.value("requested_agent").toString();
    t.requestedModel = o.value("requested_model").toString();
    t.workspaceMode = o.value("workspace").toString(QStringLiteral("new"));
    if (t.workspaceMode != QLatin1String("new") && t.workspaceMode != QLatin1String("inherit")
        && t.workspaceMode != QLatin1String("readonly"))
        t.workspaceMode = QStringLiteral("new");
    for (const QJsonValue &v : o.value("depends_on").toArray())
        t.dependsOn << v.toString();
    t.verify = o.value("verify").toBool(true);
    t.priority = o.value("priority").toInt();
    t.budget = TaskBudget::fromJson(o.value("budget").toObject());
    t.idempotencyKey = o.value("idempotency_key").toString();
    t.status = o.value("status").toString(QStringLiteral("queued"));
    t.substatus = o.value("substatus").toString(t.status);
    t.assignedProfile = o.value("assigned_profile").toString();
    t.assignedAgent = o.value("agent").toString();
    t.assignedAccount = o.value("account").toString();
    t.warmStart = o.value("warm").toBool();
    t.principalId = o.value("principal_id").toString();
    t.worktreePath = o.value("worktree_path").toString();
    t.branchRef = o.value("branch").toString();
    t.baseRev = o.value("base_rev").toString();
    t.headCommit = o.value("head_commit").toString();
    t.lastCheckpointRef = o.value("last_checkpoint_ref").toString();
    t.mergedCommit = o.value("merged_commit").toString();
    t.diffStat = o.value("diffstat").toString();
    t.verified = o.value("verified").toBool();
    t.verifyAttempts = o.value("verify_attempts").toInt();
    t.attempts = o.value("attempts").toInt();
    t.wave = o.value("wave").toInt();
    if (o.contains("metric") && o.value("metric").isDouble())
        t.metric = o.value("metric").toDouble();
    t.metricOutcome = o.value("metric_outcome").toString();
    t.summary = o.value("summary").toString();
    t.error = o.value("error").toString();
    for (const QJsonValue &v : o.value("artifacts").toArray())
        t.artifacts << v.toString();
    t.usage = o.value("usage").toObject();
    t.createdAtMs = qint64(o.value("created_at_ms").toDouble());
    t.updatedAtMs = qint64(o.value("updated_at_ms").toDouble());
    t.bootEpoch = qint64(o.value("boot_epoch").toDouble());
    return t;
}

TaskGraph::AddResult TaskGraph::addTask(TaskRecord task, int maxTasks)
{
    if (task.title.trimmed().isEmpty() || task.prompt.trimmed().isEmpty())
        return { false, false, {}, QStringLiteral("title e prompt são obrigatórios.") };
    if (task.title.size() > 120)
        return { false, false, {}, QStringLiteral("title excede 120 caracteres.") };
    if (task.prompt.size() > 32768)
        return { false, false, {}, QStringLiteral("prompt excede 32768 caracteres.") };
    task.idempotencyKey = task.idempotencyKey.trimmed();
    if (task.idempotencyKey.size() < 8)
        return { false, false, {}, QStringLiteral("idempotency_key deve ter pelo menos 8 caracteres.") };
    if (task.workspaceMode != QLatin1String("new") && task.workspaceMode != QLatin1String("inherit")
        && task.workspaceMode != QLatin1String("readonly"))
        return { false, false, {},
                 QStringLiteral("workspace inválido: %1 (use new, inherit ou readonly).").arg(task.workspaceMode) };
    if (m_idempotency.contains(task.idempotencyKey)) {
        return { true, true, m_idempotency.value(task.idempotencyKey), QString() };
    }
    if (maxTasks > 0 && m_tasks.size() >= maxTasks)
        return { false, false, {}, QStringLiteral("Limite de tarefas do run (%1) atingido.").arg(maxTasks) };
    if (task.depth > kMaxDepth)
        return { false, false, {}, QStringLiteral("Profundidade máxima de delegação (%1) excedida.").arg(kMaxDepth) };
    if (task.taskId.isEmpty())
        task.taskId = QStringLiteral("t%1-%2").arg(m_nextSeq).arg(QUuid::createUuid().toString(QUuid::WithoutBraces).left(6));
    if (m_tasks.contains(task.taskId))
        return { false, false, {}, QStringLiteral("Já existe tarefa com id %1.").arg(task.taskId) };

    QStringList deduped;
    for (const QString &dep : std::as_const(task.dependsOn)) {
        if (dep == task.taskId)
            return { false, false, {}, QStringLiteral("A tarefa não pode depender de si mesma.") };
        if (!m_tasks.contains(dep))
            return { false, false, {}, QStringLiteral("Dependência inexistente: %1").arg(dep) };
        if (!deduped.contains(dep))
            deduped << dep;
    }
    task.dependsOn = deduped;
    if (createsCycle(task.taskId, task.dependsOn))
        return { false, false, {}, QStringLiteral("A tarefa criaria um ciclo no grafo.") };

    task.priority = qBound(-10, task.priority, 10);
    task.seq = m_nextSeq++;
    const qint64 t = nowMs();
    if (task.createdAtMs <= 0)
        task.createdAtMs = t;
    task.updatedAtMs = t;
    task.status = QStringLiteral("queued");
    task.substatus = QStringLiteral("queued");

    const QString id = task.taskId;
    m_idempotency.insert(task.idempotencyKey, id);
    m_order.append(id);
    m_tasks.insert(id, std::move(task));
    return { true, false, id, QString() };
}

bool TaskGraph::reaches(const QString &from, const QString &target) const
{
    QSet<QString> visited;
    QStringList stack{ from };
    while (!stack.isEmpty()) {
        const QString cur = stack.takeLast();
        if (cur == target)
            return true;
        if (visited.contains(cur))
            continue;
        visited.insert(cur);
        const auto it = m_tasks.constFind(cur);
        if (it == m_tasks.constEnd())
            continue;
        for (const QString &d : it->dependsOn)
            stack.append(d);
    }
    return false;
}

bool TaskGraph::createsCycle(const QString &newId, const QStringList &deps) const
{
    for (const QString &d : deps) {
        if (reaches(d, newId))
            return true;
    }
    return false;
}

TaskRecord *TaskGraph::find(const QString &taskId)
{
    auto it = m_tasks.find(taskId);
    return it == m_tasks.end() ? nullptr : &it.value();
}

const TaskRecord *TaskGraph::find(const QString &taskId) const
{
    const auto it = m_tasks.constFind(taskId);
    return it == m_tasks.constEnd() ? nullptr : &it.value();
}

QString TaskGraph::findByIdempotencyKey(const QString &key) const
{
    return m_idempotency.value(key);
}

QList<TaskRecord> TaskGraph::allTasks() const
{
    QList<TaskRecord> out;
    out.reserve(m_order.size());
    for (const QString &id : m_order)
        out.append(m_tasks.value(id));
    return out;
}

QList<TaskRecord> TaskGraph::readyTasks() const
{
    QList<TaskRecord> out;
    for (const QString &id : m_order) {
        const TaskRecord &t = m_tasks.value(id);
        if (t.status != QLatin1String("queued"))
            continue;
        bool depsMet = true;
        for (const QString &dep : t.dependsOn) {
            const auto it = m_tasks.constFind(dep);
            if (it == m_tasks.constEnd() || it->status != QLatin1String("completed")) {
                depsMet = false;
                break;
            }
        }
        if (depsMet)
            out.append(t);
    }
    std::sort(out.begin(), out.end(), [](const TaskRecord &a, const TaskRecord &b) {
        if (a.priority != b.priority)
            return a.priority > b.priority;
        return a.seq < b.seq;
    });
    return out;
}

QStringList TaskGraph::dependents(const QString &taskId, bool recursive) const
{
    QStringList out;
    QSet<QString> seen;
    QStringList queue{ taskId };
    while (!queue.isEmpty()) {
        const QString cur = queue.takeFirst();
        for (const QString &id : m_order) {
            const TaskRecord &t = m_tasks.value(id);
            if (t.dependsOn.contains(cur) && !seen.contains(id)) {
                seen.insert(id);
                out << id;
                if (recursive)
                    queue << id;
            }
        }
    }
    return out;
}

QStringList TaskGraph::cancelTask(const QString &taskId, const QString &reason, bool cascade)
{
    QStringList cancelled;
    auto it = m_tasks.find(taskId);
    if (it == m_tasks.end())
        return cancelled;
    QStringList targets{ taskId };
    if (cascade)
        targets += dependents(taskId, true);
    const qint64 t = nowMs();
    for (const QString &id : targets) {
        TaskRecord *rec = find(id);
        if (!rec || rec->isTerminal())
            continue;
        rec->status = QStringLiteral("cancelled");
        rec->substatus = QStringLiteral("cancelled");
        rec->error = reason;
        rec->updatedAtMs = t;
        cancelled << id;
    }
    return cancelled;
}

bool TaskGraph::hasFailedDependency(const QString &taskId, QString *failedDep) const
{
    const TaskRecord *t = find(taskId);
    if (!t)
        return false;
    for (const QString &dep : t->dependsOn) {
        const TaskRecord *d = find(dep);
        if (d && (d->status == QLatin1String("failed") || d->status == QLatin1String("cancelled"))) {
            if (failedDep)
                *failedDep = dep;
            return true;
        }
    }
    return false;
}

QStringList TaskGraph::markInterruptedFromOldEpoch(qint64 currentEpoch)
{
    QStringList out;
    const qint64 t = nowMs();
    for (const QString &id : m_order) {
        TaskRecord &rec = m_tasks[id];
        if (rec.status == QLatin1String("working") && rec.bootEpoch != currentEpoch) {
            rec.status = QStringLiteral("interrupted");
            rec.substatus = QStringLiteral("interrupted");
            rec.updatedAtMs = t;
            out << id;
        }
    }
    return out;
}

QStringList TaskGraph::requeueInterrupted()
{
    QStringList out;
    const qint64 t = nowMs();
    for (const QString &id : m_order) {
        TaskRecord &rec = m_tasks[id];
        if (rec.status == QLatin1String("interrupted")) {
            rec.status = QStringLiteral("queued");
            rec.substatus = QStringLiteral("queued");
            rec.updatedAtMs = t;
            out << id;
        }
    }
    return out;
}

QSet<QString> TaskGraph::dependencyProviders(const QString &taskId) const
{
    QSet<QString> providers;
    const TaskRecord *t = find(taskId);
    if (!t)
        return providers;
    for (const QString &dep : t->dependsOn) {
        const TaskRecord *d = find(dep);
        if (d && !d->assignedAgent.isEmpty())
            providers.insert(d->assignedAgent);
    }
    return providers;
}

bool TaskGraph::allTerminal() const
{
    for (const TaskRecord &t : m_tasks) {
        if (!t.isTerminal())
            return false;
    }
    return true;
}

int TaskGraph::activeCount() const
{
    int n = 0;
    for (const TaskRecord &t : m_tasks) {
        if (t.isActive())
            ++n;
    }
    return n;
}

int TaskGraph::queuedCount() const
{
    int n = 0;
    for (const TaskRecord &t : m_tasks) {
        if (t.status == QLatin1String("queued"))
            ++n;
    }
    return n;
}

int TaskGraph::completedCount() const
{
    int n = 0;
    for (const TaskRecord &t : m_tasks) {
        if (t.status == QLatin1String("completed"))
            ++n;
    }
    return n;
}

int TaskGraph::failedCount() const
{
    int n = 0;
    for (const TaskRecord &t : m_tasks) {
        if (t.status == QLatin1String("failed"))
            ++n;
    }
    return n;
}

QJsonObject TaskGraph::toJson() const
{
    QJsonArray arr;
    for (const QString &id : m_order)
        arr.append(m_tasks.value(id).toJson());
    QJsonObject idem;
    for (auto it = m_idempotency.constBegin(); it != m_idempotency.constEnd(); ++it)
        idem.insert(it.key(), it.value());
    return QJsonObject{
        { "next_seq", double(m_nextSeq) },
        { "tasks", arr },
        { "idempotency", idem }
    };
}

void TaskGraph::fromJson(const QJsonObject &o)
{
    m_order.clear();
    m_tasks.clear();
    m_idempotency.clear();
    m_nextSeq = qMax<qint64>(1, qint64(o.value("next_seq").toDouble(1)));
    for (const QJsonValue &v : o.value("tasks").toArray()) {
        TaskRecord t = TaskRecord::fromJson(v.toObject());
        if (t.taskId.isEmpty())
            continue;
        m_order.append(t.taskId);
        if (!t.idempotencyKey.isEmpty())
            m_idempotency.insert(t.idempotencyKey, t.taskId);
        const qint64 seq = t.seq;
        m_tasks.insert(t.taskId, std::move(t));
        if (seq >= m_nextSeq)
            m_nextSeq = seq + 1;
    }
    const QJsonObject idem = o.value("idempotency").toObject();
    for (auto it = idem.begin(); it != idem.end(); ++it)
        m_idempotency.insert(it.key(), it.value().toString());
}

} // namespace zabot::orchestrator
