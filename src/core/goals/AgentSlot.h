#pragma once

#include "GoalSpec.h"
#include "Sandbox.h"

#include <QJsonObject>

#include <QObject>
#include <QPointer>
#include <QTimer>

#include <functional>

namespace zabot {
class AcpClient;
}

namespace zabot::goals {

struct TurnResult {
    enum class Kind { Ok, Failed, Quota, Timeout, Cancelled, Exited };
    Kind kind = Kind::Failed;
    QString text;        // agent's final answer
    QString stopReason;
    QString error;
    qint64 durationMs = 0;
    qint64 firstEventMs = -1;  // from sending the prompt to the agent's first event (thought, text or tool)
    qint64 firstTextMs = -1;   // from sending the prompt to the first answer chunk
    int toolCalls = 0;
    bool stepBudgetExceeded = false;
    QJsonObject usage;         // inputTokens, outputTokens, thoughtTokens, cachedReadTokens, totalTokens (if the agent reports them)
    QString model;             // model in use according to the agent ("" if it does not expose it)
    bool freshSession = false;
    QJsonObject metrics() const;
    bool ok() const { return kind == Kind::Ok; }
    static const char *kindName(Kind k);
};

// One ACP session of a native agent, reused across turns and iterations (warm session).
// Launches the CLI on demand, answers permission requests according to the spec's policy, applies a
// per-turn timeout and classifies failures (quota, crash, timeout).
class AgentSlot : public QObject
{
    Q_OBJECT
public:
    AgentSlot(const AgentProfile &profile, const QString &cwd, const QString &logPath,
              bool allowPermissions, const SandboxPolicy &sandbox = {}, QObject *parent = nullptr);
    ~AgentSlot() override;

    using Done = std::function<void(const TurnResult &)>;
    void setMaxToolCalls(int limit) { m_maxToolCalls = qMax(0, limit); }
    void runTurn(const QString &prompt, int timeoutMs, Done done);
    void cancelTurn();          // stop request: session/cancel and, if there is no answer, kills the process
    void renewSession();        // the next call starts a new session (clean context)
    void shutdown();

    const AgentProfile &profile() const { return m_profile; }
    bool busy() const { return bool(m_done); }
    bool sessionFresh() const { return m_turnsInSession == 0; }
    int turnsInSession() const { return m_turnsInSession; }
    qint64 lastUsedMs() const { return m_lastUsedMs; }
    QString cwd() const { return m_cwd; }

private:
    void ensureClient();
    void dropClient();
    void finish(TurnResult::Kind kind, const QString &error, const QString &stopReason = QString());
    bool looksLikeQuota(const QString &text) const;

    AgentProfile m_profile;
    QString m_cwd;
    QString m_logPath;
    bool m_allowPermissions = true;
    SandboxPolicy m_sandbox;
    qint64 m_firstEventMs = -1;
    qint64 m_firstTextMs = -1;
    int m_toolCalls = 0;
    int m_maxToolCalls = 0;
    bool m_stepBudgetExceeded = false;
    QJsonObject m_usage;
    bool m_turnFreshSession = false;
    QPointer<AcpClient> m_client;
    Done m_done;
    QString m_text;
    QString m_stderrTail;
    QTimer m_turnTimer;
    QTimer m_cancelGrace;
    bool m_timedOut = false;
    bool m_cancelRequested = false;
    int m_turnsInSession = 0;
    qint64 m_turnStartedMs = 0;
    qint64 m_lastUsedMs = 0;
};

} // namespace zabot::goals
