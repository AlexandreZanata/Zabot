#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>

namespace zabot::bus {

struct Ref {
    QString type;    // blob | board | commit | artifact | task
    QString sha256;
    QString key;
    QString rev;
    QString id;
    QJsonObject toJson() const;
    static Ref fromJson(const QJsonObject &o);
};

struct Envelope {
    QString id;
    QString runId;
    QString from;
    QString to;
    QString kind;        // ask | inform | handoff | result | cancel
    QString body;        // <= 4 KiB
    QList<Ref> refs;
    QString replyTo;
    int priority = 0;    // higher delivered first
    qint64 createdAtMs = 0;
    QString dedupeKey;
    QJsonObject toJson() const;
};

struct DeliveryReceipt {
    QString id;
    bool accepted = false;
    bool deduplicated = false;
    bool delivered = false;
    bool warm = false;
    int queuedPosition = 0;
    qint64 latencyUs = 0;
    QJsonObject toJson() const;
};

// Compact PT-BR handoff prompt formatter (docs/architecture/native-agents-and-rotation.md §6).
class HandoffComposer
{
public:
    static QString compose(const QString &source, const QString &target, const QString &runTitle,
                           const QString &taskId, const QString &summary, const QString &nextStep,
                           const QList<Ref> &refs, const QStringList &deltaLines);
};

// In-memory event-driven agent-to-agent bus with dedupe, priority queues, and zero polling (INV-10, SLO-02).
class AgentBus : public QObject
{
    Q_OBJECT
public:
    using Handler = std::function<void(const Envelope &, bool warm)>;

    explicit AgentBus(QObject *parent = nullptr);

    void registerRecipient(const QString &address, bool warm, Handler handler);
    void setRecipientState(const QString &address, bool warm, bool busy);
    void unregisterRecipient(const QString &address);

    DeliveryReceipt send(Envelope env);
    // Called when a busy recipient turns idle: delivers highest-priority queued message immediately.
    void flushNext(const QString &address);
    int queueLength(const QString &address) const;
    QList<Envelope> recentHistory(int limit = 50) const;

signals:
    void messageSent(const zabot::bus::Envelope &env);
    void messageDelivered(const zabot::bus::Envelope &env, bool warm, qint64 latencyUs);

private:
    struct Recipient {
        bool warm = false;
        bool busy = false;
        Handler handler;
        QList<Envelope> queue;
    };

    void deliverNow(Recipient &r, const Envelope &env);
    void rememberSeenId(const QString &id);
    void rememberSeenDedupe(const QString &key);

    QHash<QString, Recipient> m_recipients;
    QSet<QString> m_seenIds;
    QList<QString> m_seenIdOrder;
    QSet<QString> m_seenDedupe;
    QList<QString> m_seenDedupeOrder;
    QList<Envelope> m_history;
    int m_maxSeen = 2000;
};

} // namespace zabot::bus
