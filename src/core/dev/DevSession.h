#pragma once

#include "../CoreApi.h"
#include "../orchestrator/OrchestratorEngine.h"
#include "../workspace/Slots.h"
#include "Delivery.h"
#include "DevStore.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QPointer>
#include <QTimer>

#include <functional>

namespace zabot::dev {

class DevService;

// One window of a project (ADR-0022): a conversation with the commander, the folder where the work happens, and what is
// done with that folder at the end (ADR-0023). The rows are the truth; this object exists only while the session is used.
class DevSession : public QObject
{
    Q_OBJECT
public:
    using Callback = core::CoreApi::Callback;
    using Done = std::function<void(bool ok, const QString &error)>;

    DevSession(DevService &service, const QString &id);
    ~DevSession() override;

    void send(const QString &text, Callback reply);
    // Result of something the owner decided, or that ended later: the commander reads it as a message.
    void tell(const QString &text);
    void interrupt();

    void changes(Callback reply);
    void diff(const QString &path, Callback reply);
    // Files as they were after `turn` (0 = before the session). The state before it stays in a ref.
    void undo(int turn, Callback reply);
    // Commit, push, pull request; then, without holding the caller: memory page, receipt, cleanup.
    void deliver(const QJsonObject &options, Callback reply);
    // Called by the commander's tool: runs when its turn ends.
    void deliverWhenIdle(const QJsonObject &options);
    // The memory came back: finishes the deliveries that were waiting for it.
    void finishHeldDelivery(const QString &memoryPage);
    void close(bool discard, Callback reply);
    // Ends the agents. The rows and the folder stay.
    void stop();

    // What the turn in progress has so far.
    // Sends the text that waits for the next push first, so that the answer and the pushes never repeat a piece.
    void flushStream();
    QJsonObject live() const;
    bool busy() const { return m_state != QLatin1String("idle") && m_state != QLatin1String("held"); }
    QString id() const { return m_id; }

signals:
    void becameIdle();

private:
    QJsonObject row() const;
    void setState(const QString &state, const QString &reason = QString());
    void say(const QString &role, const QString &text, const QJsonObject &details = {});
    void update(const QString &assignments, const QVariantList &values);
    QString refPrefix() const;

    void prepareFolder(Done done);
    void prepareTemporary(const QJsonObject &session, const QString &repoRoot, Done done);
    void startEngine(const QString &firstPrompt, Done done);
    void createEngine(const QString &memoryText, Done done);
    void stopEngine();
    QString recap() const;
    void stream(const QString &key, const QString &text);
    void onTool(const QString &taskId, const QVariantMap &tool);
    void onTurnFinished(bool ok, const QString &text, const QString &error);
    void onIdle();
    void checkpoint();
    void runAfterCheckpoints(std::function<void()> fn);

    Sql holdDelivery(const QJsonObject &delivery) const;
    void afterPush(const DeliveryResult &result, const QJsonObject &options);
    void recordMemory(const QJsonObject &delivery);
    void writeMemoryPage(const QJsonObject &delivery, const QString &text);
    void finishDelivery(const QJsonObject &delivery, const QString &memoryPage);
    void maybeReviewMemory();
    QString plainRecord(const QJsonObject &delivery) const;

    DevService &m_service;
    QString m_id;
    QString m_state = QStringLiteral("idle");
    QPointer<orchestrator::OrchestratorEngine> m_engine;
    QString m_engineFolder;
    workspace::Slot m_slot;
    QStringList m_queue;          // written while the folder was being prepared

    // Turn in progress.
    QString m_text;
    QString m_thought;
    QJsonArray m_tools;
    QSet<QString> m_toldTasks;
    QHash<QString, int> m_toolIndex;
    QJsonObject m_pendingStream;
    QTimer m_streamTimer;
    QJsonObject m_deliverOptions;
    bool m_deliverQueued = false;
    int m_checkpointsInFlight = 0;
    QList<std::function<void()>> m_afterCheckpoint;
    bool m_closing = false;
};

} // namespace zabot::dev
