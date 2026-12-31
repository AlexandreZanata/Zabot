#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QVariantList>
#include <QVariantMap>

#include <QHash>
#include <functional>

namespace zabot {

// Minimal Agent Client Protocol (ACP v1) client over stdio (newline-delimited JSON-RPC 2.0).
class AcpClient : public QObject
{
    Q_OBJECT
public:
    explicit AcpClient(QObject *parent = nullptr);
    ~AcpClient() override;

    void start(const QString &program, const QStringList &args, const QString &cwd,
               const QProcessEnvironment &env, const QString &logPath = QString());
    void connectSession(const QString &cwd, const QString &model, const QString &effort,
                        const QString &mode, const QJsonArray &mcpServers = {},
                        const QString &systemPrompt = QString(),
                        const QString &resumeSessionId = QString());
    // Opens a fresh ACP session (`session/new`) on an already-initialized running process,
    // skipping OS spawn, sandbox setup, runtime startup, and `initialize` (ADR-0027, SLO-03/SLO-04).
    void startFreshSession(const QString &model, const QString &effort,
                           const QString &mode, const QString &systemPrompt,
                           const QString &logPath = QString());
    void prompt(const QJsonArray &blocks);
    void cancel();
    void stopProcess();
    void replyPermission(qint64 requestId, const QString &optionId, bool cancelled = false);
    // MCP-over-ACP server: tools exposed to the agent over `type: "acp"` MCP server.
    void setAcpMcpTools(const QString &serverName, const QJsonArray &tools);
    void setAcpMcpInstructions(const QString &instructions) { m_acpInstructions = instructions; }
    // Optional factory invoked after `initialize` with `agentCapabilities`, so callers can pick
    // MCP-over-ACP, loopback HTTP, or stdio fallback based on what the native CLI actually supports.
    void setMcpServerFactory(std::function<QJsonArray(const QJsonObject &agentCaps)> factory);
    void completeMcpToolCall(const QString &token, bool ok, const QString &text,
                             const QByteArray &imagePng = QByteArray());
    // Optional extra metadata for MCP-over-ACP structuredContent (ignored if empty).
    void completeMcpToolCall(const QString &token, bool ok, const QString &text,
                             const QJsonObject &structuredContent, const QByteArray &imagePng);
    // Restricts fs/read_text_file and fs/write_text_file to these roots (empty = unrestricted).
    void setFsRoots(const QStringList &roots);
    // Optional policy mediation callback invoked for fs.read / fs.write (INV-08).
    using PolicyCheck = std::function<bool(const QString &action, const QString &target, QString *reason)>;
    void setPolicyCheck(PolicyCheck check);
    // Optional mediated ACP terminal/* handler. Setting this enables `clientCapabilities.terminal = true`.
    using TerminalReply = std::function<void(bool ok, const QJsonObject &result, const QString &error)>;
    using TerminalHandler = std::function<void(const QString &method, const QJsonObject &params, TerminalReply reply)>;
    void setTerminalHandler(TerminalHandler handler);
    // Optional secret redactor applied to stderr logs and emitted stderrText (INV-09).
    void setRedactor(std::function<QByteArray(const QByteArray &)> redactor);
    // With a strict model, a requested model that the agent does not offer (or rejects) emits
    // configRejected and the session does not become ready, instead of falling back to the default model.
    void setStrictModel(bool strict) { m_strictModel = strict; }
    // Text put before the first prompt when the session is new, i.e. was not loaded with resumeSessionId.
    void setNewSessionNote(const QString &text) { m_newSessionNote = text; }
    QString currentModel() const { return m_currentModel; }
    // Other options of the session, by id, set after the model and the effort. One that the agent does not offer for
    // that model is left alone.
    void setExtraOptions(const QMap<QString, QString> &options) { m_extraOptions = options; }
    // Changes one option of an open session. The answer brings every option as it is afterwards (they may depend on the
    // model), or the error of the agent.
    using ConfigReply = std::function<void(const QJsonArray &configOptions, const QJsonObject &error)>;
    void setConfigOption(const QString &id, const QJsonValue &value, const ConfigReply &reply);

    bool isRunning() const;
    bool isInitialized() const { return m_initialized; }
    bool isReady() const { return m_ready; }
    bool isPromptActive() const { return m_promptActive; }
    QString sessionId() const { return m_sessionId; }

signals:
    void sessionReady(const QString &sessionId);
    void configOptionsReady(const QVariantList &configOptions, const QVariantList &modes);
    void chunk(const QString &text);
    void thought(const QString &text);
    void toolCall(const QVariantMap &tool);
    void toolUpdate(const QVariantMap &tool);
    void planUpdated(const QVariantList &entries);
    void permissionRequested(qint64 requestId, const QVariantMap &request);
    void promptFinished(const QString &stopReason);
    void failed(const QString &message);
    void stderrText(const QString &text);
    void mcpToolCall(const QString &token, const QString &name, const QJsonObject &arguments);
    void exited(int exitCode);
    void promptUsage(const QJsonObject &usage);
    void configRejected(const QString &configId, const QString &value, const QString &message);
    void initialized(const QJsonObject &agentCapabilities);

private slots:
    void onStdout();
    void onStderr();
    void onError(QProcess::ProcessError error);
    void onFinished(int exitCode, QProcess::ExitStatus status);

private:
    void send(const QJsonObject &obj);
    void sendRequest(const QString &method, const QJsonObject &params,
                     std::function<void(const QJsonObject &)> callback);
    void sendResult(const QJsonValue &id, const QJsonObject &result);
    void sendError(const QJsonValue &id, int code, const QString &message);
    void handleMessage(const QJsonObject &msg);
    void handleRequest(const QJsonObject &msg);
    void handleMcpMessage(const QJsonValue &outerId, const QJsonObject &params);
    void handleNotification(const QJsonObject &msg);
    void handleNewSession(const QJsonObject &result);
    void sendNewSessionRequest(bool withSystemPrompt);
    void sendLoadSessionRequest();
    void applyNextConfig();
    void flushPrompt();
    bool fsAllowed(const QString &path) const;

    QProcess m_proc;
    QByteArray m_buf;
    QByteArray m_errBuf;
    qint64 m_nextId = 1;
    qint64 m_initId = 0;
    qint64 m_newId = 0;
    qint64 m_promptId = 0;
    bool m_ready = false;
    bool m_initialized = false;
    bool m_promptActive = false;
    bool m_supportsSystemPrompt = false;
    bool m_canLoadSession = false;
    bool m_retriedSystemPrompt = false;
    bool m_firstPrompt = true;
    QString m_sessionId;
    QString m_logPath;
    QString m_requestedModel;
    QString m_requestedEffort;
    QString m_requestedMode;
    QString m_systemPrompt;
    QString m_resumeSessionId;
    QString m_newSessionNote;
    bool m_replaying = false;
    QJsonArray m_pendingPrompt;
    bool m_hasPendingPrompt = false;
    QJsonArray m_mcpServers;
    QString m_acpServerName;
    QString m_acpInstructions;
    QJsonArray m_acpTools;
    QJsonObject m_agentCaps;
    std::function<QJsonArray(const QJsonObject &)> m_mcpServerFactory;
    QHash<QString, QJsonValue> m_mcpPending;
    QList<QPair<QString, QJsonValue>> m_configQueue;
    QJsonArray m_configs;                 // the options as the agent last described them
    QMap<QString, QString> m_extraOptions;
    bool m_extraQueued = false;
    bool m_modelBySetModel = false;       // the agent lists its models apart and changes them with session/set_model
    QHash<qint64, std::function<void(const QJsonObject &)>> m_callbacks;
    QStringList m_fsRoots;
    QStringList m_fsOwn; // the agent's own folders, resolved: its working directory and its account
    PolicyCheck m_policyCheck;
    TerminalHandler m_terminalHandler;
    std::function<QByteArray(const QByteArray &)> m_redactor;
    bool m_strictModel = false;
    QString m_currentModel;
    QString m_modelConfigId;
};

} // namespace zabot
