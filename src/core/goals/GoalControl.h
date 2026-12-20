#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace zabot::goals::control {

// Shared control and alert helpers for continuous-goal runs (ADR-0010, ADR-0015).
// Standalone (QtCore only; no AcpClient dependency) so both zabotgoals and the QML app (Chat.cpp)
// can expose goal_status and goal_stop without pulling in the full engine.
QString alertsFilePath();
void appendGoalAlert(const QString &runId, const QString &kind, const QString &summary,
                     const QJsonObject &details = QJsonObject());
QJsonArray recentGoalAlerts(const QString &runId = QString(), int limit = 20);

QJsonObject goalStatusJson(const QString &runId = QString());
QJsonObject requestGoalStop(const QString &runId, const QString &reason = QString());

} // namespace zabot::goals::control
