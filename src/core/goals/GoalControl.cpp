#include "GoalControl.h"

#include "RunStore.h"
#include "RunSupport.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLockFile>
#include <QSaveFile>

namespace zabot::goals::control {

namespace {

qint64 activePid(const QString &runDir)
{
    QLockFile lock(runDir + QStringLiteral("/run.lock"));
    lock.setStaleLockTime(0);
    if (lock.tryLock(0)) {
        lock.unlock();
        return 0;
    }
    qint64 pid = 0;
    QString host, app;
    lock.getLockInfo(&pid, &host, &app);
    return pid > 0 ? pid : -1;
}

QJsonObject singleRunJson(const QString &dir, const RunState &s)
{
    const qint64 pid = activePid(dir);
    QJsonObject o = runs::liveStatus(dir, s.toJson());
    o.insert("active_pid", double(pid));
    o.insert("active", pid != 0);
    o.insert("alerts", recentGoalAlerts(s.runId, 10));
    return o;
}

} // namespace

QString alertsFilePath()
{
    const QString root = goalsRoot();
    return root.isEmpty() ? QString() : (root + QStringLiteral("/alerts.jsonl"));
}

void appendGoalAlert(const QString &runId, const QString &kind, const QString &summary, const QJsonObject &details)
{
    const QString path = alertsFilePath();
    if (path.isEmpty())
        return;
    QDir().mkpath(QFileInfo(path).absolutePath());
    QJsonObject o;
    o.insert("run_id", runId);
    o.insert("kind", kind);
    o.insert("summary", summary.left(600));
    o.insert("at_ms", double(QDateTime::currentMSecsSinceEpoch()));
    if (!details.isEmpty())
        o.insert("details", details);
    QFile f(path);
    if (f.open(QIODevice::Append))
        f.write(QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n');
}

QJsonArray recentGoalAlerts(const QString &runId, int limit)
{
    const QString path = alertsFilePath();
    QJsonArray all;
    if (path.isEmpty())
        return all;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return all;
    QList<QJsonObject> matched;
    while (!f.atEnd()) {
        const QByteArray line = f.readLine().trimmed();
        if (line.isEmpty())
            continue;
        const QJsonObject o = QJsonDocument::fromJson(line).object();
        if (o.isEmpty())
            continue;
        if (!runId.isEmpty() && o.value("run_id").toString() != runId)
            continue;
        matched.append(o);
        if (limit > 0 && matched.size() > limit)
            matched.removeFirst();
    }
    const int start = (limit > 0 && matched.size() > limit) ? int(matched.size() - limit) : 0;
    for (int i = start; i < matched.size(); ++i)
        all.append(matched.at(i));
    return all;
}

QJsonObject goalStatusJson(const QString &runId)
{
    const QString root = goalsRoot();
    if (root.isEmpty()) {
        return QJsonObject{ { "ok", false }, { "summary", QStringLiteral("Diretório de dados inválido.") },
                            { "runs", QJsonArray() } };
    }
    QJsonArray runs;
    QStringList lines;
    if (!runId.isEmpty()) {
        const QString dir = root + QLatin1Char('/') + runId;
        const auto s = zabot::runs::validId(runId) && !QFileInfo(dir).isSymLink() ? RunStore::loadState(dir) : std::nullopt;
        if (!s) {
            return QJsonObject{ { "ok", false },
                                { "summary", QStringLiteral("Run %1 não encontrado.").arg(runId) },
                                { "runs", QJsonArray() } };
        }
        const QJsonObject ro = singleRunJson(dir, *s);
        runs.append(ro);
        lines << QStringLiteral("%1 | %2%3 | iter %4 | melhor %5 | alertas %6")
                .arg(s->runId, s->status,
                     ro.value("active").toBool() ? QStringLiteral(" (ativo)") : QString(),
                     QString::number(s->iteration),
                     s->bestMetric ? QString::number(*s->bestMetric, 'g', 10) : QStringLiteral("—"),
                     QString::number(ro.value("alerts").toArray().size()));
    } else {
        const QStringList ids = QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
        for (const QString &id : ids) {
            const QString dir = root + QLatin1Char('/') + id;
            const auto s = RunStore::loadState(dir);
            if (!s)
                continue;
            const QJsonObject ro = singleRunJson(dir, *s);
            runs.append(ro);
            lines << QStringLiteral("%1 | %2%3 | iter %4 | melhor %5")
                    .arg(s->runId, s->status,
                         ro.value("active").toBool() ? QStringLiteral(" (ativo)") : QString(),
                         QString::number(s->iteration),
                         s->bestMetric ? QString::number(*s->bestMetric, 'g', 10) : QStringLiteral("—"));
        }
    }
    return QJsonObject{
        { "ok", true },
        { "runs", runs },
        { "alerts", recentGoalAlerts(runId, 20) },
        { "summary", lines.isEmpty() ? QStringLiteral("Nenhum run de meta contínua encontrado.") : lines.join(QLatin1Char('\n')) }
    };
}

QJsonObject requestGoalStop(const QString &runId, const QString &reason)
{
    const QString id = runId.trimmed();
    if (!runs::validId(id)) {
        return QJsonObject{ { "ok", false }, { "requested", false },
                            { "message", QStringLiteral("Informe run_id.") } };
    }
    const QString root = goalsRoot();
    if (root.isEmpty()) {
        return QJsonObject{ { "ok", false }, { "requested", false },
                            { "message", QStringLiteral("Diretório de dados inválido.") } };
    }
    const QString dir = root + QLatin1Char('/') + id;
    auto state = QFileInfo(dir).isSymLink() ? std::nullopt : RunStore::loadState(dir);
    if (!state) {
        return QJsonObject{ { "ok", false }, { "run_id", id }, { "requested", false },
                            { "message", QStringLiteral("Run %1 não encontrado.").arg(id) } };
    }
    const QString why = reason.trimmed().isEmpty() ? QStringLiteral("pedido de parada") : reason.trimmed();
    const qint64 pid = activePid(dir);
    if (pid == 0) {
        QLockFile lock(dir + "/run.lock");
        lock.setStaleLockTime(0);
        if (!lock.tryLock(0) || !(state = RunStore::loadState(dir)))
            return {{"ok", false}, {"message", QStringLiteral("Run indisponível.")}};
        if (state->status == QLatin1String("running")) {
            state->status = QStringLiteral("stopped");
            state->stopReason = why;
            RunStore store(dir);
            if (!store.recover() || !store.saveState(*state))
                return {{"ok", false}, {"message", QStringLiteral("Não foi possível gravar o checkpoint.")}};
        }
        return QJsonObject{
            { "ok", true }, { "run_id", id }, { "requested", false }, { "status", state->status },
            { "message", QStringLiteral("O run %1 não está ativo (estado: %2).").arg(id, state->status) }
        };
    }
    QDir().mkpath(dir + QStringLiteral("/control"));
    QSaveFile f(dir + QStringLiteral("/control/stop"));
    QJsonObject payload{ { "reason", why }, { "at_ms", double(QDateTime::currentMSecsSinceEpoch()) } };
    if (!f.open(QIODevice::WriteOnly)) {
        return QJsonObject{ { "ok", false }, { "run_id", id }, { "requested", false },
                            { "message", QStringLiteral("Não foi possível gravar o pedido de parada.") } };
    }
    f.write(QJsonDocument(payload).toJson(QJsonDocument::Compact));
    f.commit();
    return QJsonObject{
        { "ok", true }, { "run_id", id }, { "requested", true }, { "status", state->status },
        { "message", QStringLiteral("Pedido de parada enviado ao run %1 (pid %2).").arg(id).arg(pid) }
    };
}

} // namespace zabot::goals::control
