#pragma once

#include "../goals/GoalSpec.h"
#include "../goals/Sandbox.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <functional>

namespace zabot {
class AcpClient;
}

namespace zabot::pool {

struct TurnResult {
    enum class Kind { Ok, Failed, Quota, Timeout, Cancelled, Exited };
    Kind kind = Kind::Failed;
    QString text;
    QString stopReason;
    QString error;
    QString model;
    qint64 durationMs = 0;
    qint64 firstEventMs = -1;
    qint64 firstTextMs = -1;
    int toolCalls = 0;
    bool stepBudgetExceeded = false;
    bool warm = false;              // true when dispatched on an already-warm ACP session (SLO-04)
    int initAttempts = 1;           // > 1 when cold-start retry recovered a transient init error (ADR-0020)
    qint64 dispatchLatencyUs = 0;   // call -> session/prompt sent (SLO-02/SLO-03)
    QJsonObject usage;
    bool ok() const { return kind == Kind::Ok; }
    static const char *kindName(Kind k);
    QJsonObject metrics() const;
};

struct SessionConfig {
    QString key;                    // logical pool key (e.g. taskId|profileId)
    goals::AgentProfile profile;
    QString cwd;
    QString logPath;
    QString systemPrompt;
    QString resumeSessionId;
    QString newSessionNote;         // put before the prompt when the agent starts without the earlier conversation
    bool freshSession = false;      // reuse warm ACP process but open a fresh `session/new` (ADR-0027)
    bool allowPermissions = true;
    // Files that the agent asks Zabot to write (fs/write_text_file) do not pass through the sandbox (INV-08).
    std::function<bool(const QString &path, QString *reason)> mayWrite;
    goals::SandboxPolicy sandbox;
    QJsonArray mcpTools;            // exposed via MCP-over-ACP when supported
    QString mcpServerName = QStringLiteral("hub");
    QString mcpInstructions;
    // Called after ACP initialize with agentCapabilities so caller can select MCP-over-ACP,
    // loopback HTTP, or stdio bridge fallback based on what the CLI supports.
    std::function<QJsonArray(const QJsonObject &agentCaps)> mcpServerFactory;
    std::function<void(const QString &name, const QJsonObject &args,
                       std::function<void(bool ok, const QString &text, const QJsonObject &structured)> reply)> onToolCall;
    std::function<void(const QString &text)> onChunk;
    std::function<void(const QString &text)> onThought;
    std::function<void(const QVariantMap &tool)> onToolActivity;
    std::function<void(const QVariantList &entries)> onPlanUpdated;
};

// Warm ACP session pool (ADR-0005, SLO-02/SLO-03/SLO-04, INV-10).
// Keeps initialized sessions alive per key with LRU and idle TTL eviction.
class AgentPool : public QObject
{
    Q_OBJECT
public:
    explicit AgentPool(QObject *parent = nullptr);
    ~AgentPool() override;

    void setMaxWarm(int maxWarm) { m_maxWarm = qMax(1, maxWarm); }
    void setIdleTtlMs(qint64 ms) { m_idleTtlMs = qMax<qint64>(0, ms); }
    void setInitRetryCount(int retries) { m_initRetryCount = qMax(0, retries); }
    void setInitRetryBackoffMs(int ms) { m_initRetryBackoffMs = qMax(50, ms); }

    bool isWarm(const QString &key) const;
    bool isBusy(const QString &key) const;
    int warmCount() const;
    int busyCount() const;
    QString sessionId(const QString &key) const;
    QStringList keys() const { return m_entries.keys(); }

    // Pre-warms a session in the background (initialize + session/new) before its turn arrives.
    void prewarm(const SessionConfig &cfg);

    // Runs one turn on a warm session if available, otherwise spawns and initializes.
    // maxToolCalls > 0 enforces a step budget: when hit, cancels cleanly and reports Timeout + stepBudgetExceeded.
    void runTurn(const SessionConfig &cfg, const QString &prompt, int timeoutMs, int maxToolCalls,
                 std::function<void(const TurnResult &)> done);

    void cancelTurn(const QString &key);
    void renewSession(const QString &key);
    void clearIdleCallbacks();
    void evict(const QString &key);
    void evictPrefix(const QString &prefix);
    void shutdownAll();

signals:
    void sessionOpened(const QString &key, const QString &profileId, bool resumed);
    void sessionClosed(const QString &key, const QString &reason);
    void initRetried(const QString &key, int attempt, const QString &reason);
    void turnMeasured(const QString &profileId, const QJsonObject &metrics); // every turn that ended, whatever its result

private:
    struct Entry {
        QString key;
        SessionConfig cfg;
        QPointer<AcpClient> client;
        QTimer *turnTimer = nullptr;
        QTimer *cancelGrace = nullptr;
        QTimer *idleTimer = nullptr;
        QTimer *retryTimer = nullptr;
        std::function<void(const TurnResult &)> done;
        QString pendingPrompt;
        int pendingTimeoutMs = 0;
        QString text;
        QString stderrTail;
        QJsonObject usage;
        qint64 turnStartedMs = 0;
        qint64 dispatchUs = 0;
        qint64 firstEventMs = -1;
        qint64 firstTextMs = -1;
        qint64 lastUsedMs = 0;
        int toolCalls = 0;
        int maxToolCalls = 0;
        int turnsInSession = 0;
        int initRetriesUsed = 0;
        bool clientReady = false;
        bool sawOutput = false;
        bool warmAtDispatch = false;
        bool timedOut = false;
        bool stepBudgetExceeded = false;
        bool cancelRequested = false;
        bool busy() const { return bool(done); }
    };

    Entry *ensureEntry(const SessionConfig &cfg);
    void spawnClient(Entry *e);
    void dropClient(Entry *e, const QString &reason);
    bool maybeRetryColdInit(Entry *e, const QString &reason);
    void finishTurn(Entry *e, TurnResult::Kind kind, const QString &error, const QString &stopReason = QString());
    void evictIfNeeded(const QString &keepKey);
    void armIdleTimer(Entry *e);
    static bool looksLikeQuota(const QString &text);
    static bool looksLikeTransientInit(const QString &text);

    QHash<QString, Entry *> m_entries;
    int m_maxWarm = 6;
    qint64 m_idleTtlMs = 600000;
    int m_initRetryCount = 1;
    int m_initRetryBackoffMs = 500;
};

} // namespace zabot::pool
