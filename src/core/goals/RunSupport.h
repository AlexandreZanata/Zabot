#pragma once

#include <QJsonObject>
#include <QTimer>
#include <functional>

namespace zabot::runs {

bool validId(const QString &id);
bool writeJson(const QString &path, const QJsonObject &object);
QJsonObject readJson(const QString &path);
bool append(const QString &path, const QByteArray &bytes);
void appendLog(const QString &path, const QByteArray &bytes);
QString redact(QString text);
QJsonObject redactFields(const QJsonObject &object);

// Offsets are committed with the state. Only the lock owner may discard a torn/uncommitted tail.
QJsonObject offsets(const QString &dir, const QString &journal, qint64 nextSeq);
bool recover(const QString &dir, const QString &journal, const QJsonObject &checkpoint, qint64 *nextSeq);

qint64 deadline(qint64 created, double hours);
void armDeadline(QTimer &timer, qint64 deadlineMs, std::function<void()> expired);
void heartbeat(QTimer &timer, const QString &dir);
QJsonObject liveStatus(const QString &dir, QJsonObject state);

QJsonObject turnUsage(const QJsonObject &usage, const QString &agent, const QString &model,
                      qint64 durationMs, bool recovery);
void accumulate(QJsonObject &total, const QJsonObject &delta);
QJsonObject report(const QJsonObject &state, int count);
} // namespace zabot::runs
