#include "EnterpriseProxies.h"

namespace zabot::ui {

// ---------------------------------------------------------------------------
TasksProxy::TasksProxy(QObject *parent) : QObject(parent) {}

void TasksProxy::setCoreApi(core::CoreApi *core)
{
    m_core = core;
}

void TasksProxy::refresh()
{
    if (!m_core)
        return;
    m_busy = true;
    emit busyChanged();
    m_core->call(QStringLiteral("goals/status"), QJsonObject(),
                 [this](bool ok, const QJsonObject &res, int, const QString &errMsg) {
        m_busy = false;
        emit busyChanged();
        if (!ok) {
            m_lastError = errMsg;
            emit lastErrorChanged();
            return;
        }
        QVariantList out;
        for (const QJsonValue &rv : res.value(QStringLiteral("runs")).toArray())
            out.append(rv.toObject().toVariantMap());
        m_runs = std::move(out);
        emit runsChanged();
    });
}

void TasksProxy::stopGoal(const QString &runId, const QString &reason)
{
    if (!m_core || runId.isEmpty())
        return;
    m_core->call(QStringLiteral("goals/stop"),
                 QJsonObject{ { QStringLiteral("run_id"), runId },
                              { QStringLiteral("reason"), reason } },
                 [this](bool ok, const QJsonObject &, int, const QString &errMsg) {
        if (!ok) {
            m_lastError = errMsg;
            emit lastErrorChanged();
            return;
        }
        refresh();
    });
}

// ---------------------------------------------------------------------------
ChangesProxy::ChangesProxy(QObject *parent) : QObject(parent) {}

void ChangesProxy::setCoreApi(core::CoreApi *core)
{
    m_core = core;
}

void ChangesProxy::setCheckpoints(const QVariantList &list)
{
    m_checkpoints = list;
    emit checkpointsChanged();
}

void ChangesProxy::setActiveDiff(const QString &diff)
{
    if (m_activeDiff == diff)
        return;
    m_activeDiff = diff;
    emit activeDiffChanged();
}

void ChangesProxy::requestUndoCheckpoint(const QString &checkpointId)
{
    emit undoRequested(checkpointId);
    if (m_core) {
        m_core->call(QStringLiteral("events/append"),
                     QJsonObject{ { QStringLiteral("type"), QStringLiteral("workspaces.undo_requested") },
                                  { QStringLiteral("stream_id"), QStringLiteral("workspace") },
                                  { QStringLiteral("payload"), QJsonObject{ { QStringLiteral("checkpoint_id"), checkpointId } } } },
                     nullptr);
    }
}

// ---------------------------------------------------------------------------
AutoRouterProxy::AutoRouterProxy(QObject *parent) : QObject(parent) {}

void AutoRouterProxy::setCoreApi(core::CoreApi *core)
{
    m_core = core;
}

void AutoRouterProxy::setMode(const QString &mode)
{
    if (m_mode == mode)
        return;
    m_mode = mode;
    emit modeChanged();
}

void AutoRouterProxy::setAllowModels(const QStringList &models)
{
    if (m_allowModels == models)
        return;
    m_allowModels = models;
    emit allowModelsChanged();
}

void AutoRouterProxy::refreshCatalog()
{
    if (!m_core)
        return;
    m_core->call(QStringLiteral("router/catalog"), QJsonObject(),
                 [this](bool ok, const QJsonObject &res, int, const QString &) {
        if (!ok)
            return;
        QVariantList mods;
        for (const QJsonValue &mv : res.value(QStringLiteral("models")).toArray())
            mods.append(mv.toObject().toVariantMap());
        m_models = std::move(mods);
        emit modelsChanged();

        QStringList attrs;
        for (const QJsonValue &sv : res.value(QStringLiteral("sources")).toArray()) {
            const QString a = sv.toObject().value(QStringLiteral("attribution")).toString();
            if (!a.isEmpty() && !attrs.contains(a))
                attrs << a;
        }
        m_attributions = std::move(attrs);
        emit attributionsChanged();
    });
}

void AutoRouterProxy::refreshSavings()
{
    if (!m_core)
        return;
    m_core->call(QStringLiteral("router/savings"), QJsonObject(),
                 [this](bool ok, const QJsonObject &res, int, const QString &) {
        if (!ok)
            return;
        m_savings = res.toVariantMap();
        emit savingsChanged();
    });
}

void AutoRouterProxy::pushQuotaWindow(const QString &provider, double used5hPct, double usedWeeklyPct)
{
    if (!m_core || provider.isEmpty())
        return;
    QJsonObject win{
        { QStringLiteral("provider"), provider },
        { QStringLiteral("used_5h_pct"), used5hPct },
        { QStringLiteral("used_weekly_pct"), usedWeeklyPct }
    };
    m_core->call(QStringLiteral("router/set_quota"),
                 QJsonObject{ { QStringLiteral("windows"), QJsonArray{ win } } },
                 nullptr);
}

} // namespace zabot::ui
