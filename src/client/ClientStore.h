#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QVector>

namespace zabot::client {

// Ultra-lightweight bounded in-memory view store for thin clients (ADR-0016, INV-04, INV-05).
// Holds NO SQLite handles and strictly caps every ring buffer so RSS stays flat across
// multi-day continuous workflows.
class ClientStore : public QObject
{
    Q_OBJECT
public:
    explicit ClientStore(int maxEvents = 500, int maxLogs = 200, QObject *parent = nullptr);

    void setLimits(int maxEvents, int maxLogs);
    int maxEvents() const { return m_maxEvents; }
    int maxLogs() const { return m_maxLogs; }

    // Applies an incoming event from core-rpc; drops duplicates/stale seq <= lastSeq.
    bool applyEvent(const QJsonObject &event);
    void applySnapshot(const QJsonObject &snapshot);
    void appendLog(const QString &line);

    qint64 lastSeq() const { return m_lastSeq; }
    qint64 totalEventsSeen() const { return m_totalEventsSeen; }
    int bufferedEventCount() const { return m_events.size(); }
    int bufferedLogCount() const { return m_logs.size(); }

    QVector<QJsonObject> events() const { return m_events; }
    QStringList logs() const { return m_logs; }
    QJsonObject snapshot() const { return m_snapshot; }

    // Estimated heap footprint of buffered events + logs for memory-budget verification.
    qint64 estimatedBytes() const { return m_estimatedBytes; }

signals:
    void eventAccepted(qint64 seq, const QString &type);
    void snapshotUpdated();

private:
    int m_maxEvents = 500;
    int m_maxLogs = 200;
    qint64 m_lastSeq = 0;
    qint64 m_totalEventsSeen = 0;
    qint64 m_estimatedBytes = 0;
    QVector<QJsonObject> m_events;
    QVector<int> m_eventSizes;
    QStringList m_logs;
    QJsonObject m_snapshot;
};

} // namespace zabot::client
