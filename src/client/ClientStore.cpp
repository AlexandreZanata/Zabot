#include "ClientStore.h"

#include <QJsonDocument>

namespace zabot::client {

ClientStore::ClientStore(int maxEvents, int maxLogs, QObject *parent)
    : QObject(parent)
    , m_maxEvents(qMax(1, maxEvents))
    , m_maxLogs(qMax(1, maxLogs))
{
}

void ClientStore::setLimits(int maxEvents, int maxLogs)
{
    m_maxEvents = qMax(1, maxEvents);
    m_maxLogs = qMax(1, maxLogs);
    while (m_events.size() > m_maxEvents) {
        m_estimatedBytes -= m_eventSizes.takeFirst();
        m_events.removeFirst();
    }
    while (m_logs.size() > m_maxLogs) {
        m_estimatedBytes -= m_logs.takeFirst().size() * 2;
    }
    if (m_estimatedBytes < 0)
        m_estimatedBytes = 0;
}

bool ClientStore::applyEvent(const QJsonObject &event)
{
    const qint64 seq = qint64(event.value(QStringLiteral("seq")).toDouble(-1));
    if (seq > 0 && seq <= m_lastSeq)
        return false; // Duplicate or stale event already processed before reconnect.

    if (seq > m_lastSeq)
        m_lastSeq = seq;
    ++m_totalEventsSeen;

    const int sz = QJsonDocument(event).toJson(QJsonDocument::Compact).size();
    m_events.append(event);
    m_eventSizes.append(sz);
    m_estimatedBytes += sz;
    while (m_events.size() > m_maxEvents) {
        m_estimatedBytes -= m_eventSizes.takeFirst();
        m_events.removeFirst();
    }
    if (m_estimatedBytes < 0)
        m_estimatedBytes = 0;

    emit eventAccepted(m_lastSeq, event.value(QStringLiteral("type")).toString());
    return true;
}

void ClientStore::applySnapshot(const QJsonObject &snapshot)
{
    m_snapshot = snapshot;
    const qint64 seq = qint64(snapshot.value(QStringLiteral("latest_seq")).toDouble(0));
    if (seq > m_lastSeq)
        m_lastSeq = seq;
    emit snapshotUpdated();
}

void ClientStore::appendLog(const QString &line)
{
    const QString capped = (line.size() > 4096) ? line.left(4096) : line;
    m_logs.append(capped);
    m_estimatedBytes += capped.size() * 2;
    while (m_logs.size() > m_maxLogs)
        m_estimatedBytes -= m_logs.takeFirst().size() * 2;
    if (m_estimatedBytes < 0)
        m_estimatedBytes = 0;
}

} // namespace zabot::client
