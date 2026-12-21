#pragma once

#include "../../core/CoreApi.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace zabot::ui {

// Headless CoreApi-backed proxy for EXT-1 ("Tarefas" / Tasks graph & runs area, ADR-0020).
// Ready to be bound once Qt6Qml/Qt6WebEngineQuick builds are available (INV-02, INV-04).
class TasksProxy : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList runs READ runs NOTIFY runsChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
public:
    explicit TasksProxy(QObject *parent = nullptr);

    void setCoreApi(core::CoreApi *core);
    QVariantList runs() const { return m_runs; }
    bool busy() const { return m_busy; }
    QString lastError() const { return m_lastError; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void stopGoal(const QString &runId, const QString &reason = QString());

signals:
    void runsChanged();
    void busyChanged();
    void lastErrorChanged();

private:
    core::CoreApi *m_core = nullptr;
    QVariantList m_runs;
    bool m_busy = false;
    QString m_lastError;
};

// Headless CoreApi-backed proxy for EXT-2 ("Alterações" / Changes, diffs, checkpoints & undo).
class ChangesProxy : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList checkpoints READ checkpoints NOTIFY checkpointsChanged)
    Q_PROPERTY(QString activeDiff READ activeDiff NOTIFY activeDiffChanged)
public:
    explicit ChangesProxy(QObject *parent = nullptr);

    void setCoreApi(core::CoreApi *core);
    void setCheckpoints(const QVariantList &list);
    void setActiveDiff(const QString &diff);
    QVariantList checkpoints() const { return m_checkpoints; }
    QString activeDiff() const { return m_activeDiff; }

    Q_INVOKABLE void requestUndoCheckpoint(const QString &checkpointId);

signals:
    void checkpointsChanged();
    void activeDiffChanged();
    void undoRequested(const QString &checkpointId);

private:
    core::CoreApi *m_core = nullptr;
    QVariantList m_checkpoints;
    QString m_activeDiff;
};

// Headless CoreApi-backed proxy for Auto router controls (mode, allow_models, savings receipt, AA attribution).
class AutoRouterProxy : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY modeChanged)
    Q_PROPERTY(QStringList allowModels READ allowModels WRITE setAllowModels NOTIFY allowModelsChanged)
    Q_PROPERTY(QVariantMap savings READ savings NOTIFY savingsChanged)
    Q_PROPERTY(QStringList attributions READ attributions NOTIFY attributionsChanged)
    Q_PROPERTY(QVariantList models READ models NOTIFY modelsChanged)
public:
    explicit AutoRouterProxy(QObject *parent = nullptr);

    void setCoreApi(core::CoreApi *core);
    QString mode() const { return m_mode; }
    void setMode(const QString &mode);
    QStringList allowModels() const { return m_allowModels; }
    void setAllowModels(const QStringList &models);
    QVariantMap savings() const { return m_savings; }
    QStringList attributions() const { return m_attributions; }
    QVariantList models() const { return m_models; }

    Q_INVOKABLE void refreshCatalog();
    Q_INVOKABLE void refreshSavings();
    Q_INVOKABLE void pushQuotaWindow(const QString &provider, double used5hPct, double usedWeeklyPct);

signals:
    void modeChanged();
    void allowModelsChanged();
    void savingsChanged();
    void attributionsChanged();
    void modelsChanged();

private:
    core::CoreApi *m_core = nullptr;
    QString m_mode = QStringLiteral("value");
    QStringList m_allowModels;
    QVariantMap m_savings;
    QStringList m_attributions;
    QVariantList m_models;
};

} // namespace zabot::ui
