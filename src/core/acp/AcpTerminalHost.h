#pragma once

#include "../policy/PolicyEngine.h"

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

#include <functional>

namespace zabot { class AcpClient; }

namespace zabot::acp {

// Async mediated ACP v1 terminal/* host (ADR-0003, ADR-0016, INV-04, INV-08).
// Evaluates every exec request through PolicyEngine, runs commands inside zabot-sandbox
// when configured, enforces concurrency and output-buffer caps (flat memory over days),
// and redacts captured output via Redactor (INV-09).
class AcpTerminalHost : public QObject
{
    Q_OBJECT
public:
    explicit AcpTerminalHost(QObject *parent = nullptr);
    ~AcpTerminalHost() override;

    void setPolicyEngine(policy::PolicyEngine *engine) { m_policy = engine; }
    void setSandboxBinary(const QString &path) { m_sandboxBin = path; }
    void setAllowedRoots(const QStringList &roots) { m_allowedRoots = roots; }
    void setAgentId(const QString &agentId) { m_agentId = agentId; }
    void setMaxConcurrent(int max) { m_maxConcurrent = max > 0 ? max : 8; }
    void setMaxOutputBytes(int maxBytes) { m_maxOutputBytes = maxBytes > 0 ? maxBytes : 1024 * 1024; }

    using ReplyCallback = std::function<void(bool ok, const QJsonObject &result, const QString &error)>;
    void handleRequest(const QString &method, const QJsonObject &params, ReplyCallback reply);

    void releaseAll();
    int activeCount() const;

    // Convenience wiring: attaches PolicyEngine (fs/* + stderr redaction) and this terminal host
    // (enabling clientCapabilities.terminal = true) onto an AcpClient.
    static void attachSecurity(AcpClient *client, policy::PolicyEngine *policy,
                               AcpTerminalHost *terminal, const QString &agentId = QString());

private:
    struct Term {
        QString id;
        QProcess *proc = nullptr;
        QByteArray output;
        bool truncated = false;
        bool exited = false;
        int exitCode = -1;
        QString signalName;
        int outputByteLimit = 0;
        QList<ReplyCallback> waiters;
    };

    void handleCreate(const QJsonObject &params, ReplyCallback reply);
    void handleOutput(const QJsonObject &params, ReplyCallback reply);
    void handleWaitForExit(const QJsonObject &params, ReplyCallback reply);
    void handleKill(const QJsonObject &params, ReplyCallback reply);
    void handleRelease(const QJsonObject &params, ReplyCallback reply);
    void appendOutput(Term *t, const QByteArray &chunk);
    void finishWaiters(Term *t);

    policy::PolicyEngine *m_policy = nullptr;
    QString m_sandboxBin;
    QStringList m_allowedRoots;
    QString m_agentId;
    int m_maxConcurrent = 8;
    int m_maxOutputBytes = 1024 * 1024;
    QHash<QString, Term *> m_terms;
};

} // namespace zabot::acp
