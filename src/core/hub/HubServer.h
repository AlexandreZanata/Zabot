#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QSocketNotifier>
#include <QString>
#include <QStringList>

#include <functional>

namespace zabot::hub {

struct Principal {
    QString principalId;
    QString taskId;        // empty for top-level orchestrator
    QString role;          // orchestrator | implement | review | test | research | integrate | chat
    QStringList scopes;
    int depth = 0;
    QString token;         // ephemeral 256-bit CSPRNG secret, never persisted (INV-09)
};

using ToolReply = std::function<void(bool ok, const QString &text, const QJsonObject &structured)>;
using ToolHandler = std::function<void(const Principal &principal, const QString &name,
                                       const QJsonObject &args, ToolReply reply)>;

// Multi-transport MCP Hub server (ADR-0009, ADR-0015).
// Pure QtCore + POSIX sockets + QSocketNotifier (no polling, no QtNetwork dependency):
//   1. In-process dispatch() for MCP-over-ACP (type: "acp", SLO-01).
//   2. Loopback HTTP endpoint (127.0.0.1:0/mcp, Bearer token) for CLIs with mcpCapabilities.http (e.g. OpenCode).
//   3. Unix socket (hub.sock, mode 0600) for `zabotctl hub-bridge` stdio fallback.
class HubServer : public QObject
{
    Q_OBJECT
public:
    explicit HubServer(QObject *parent = nullptr);
    ~HubServer() override;

    // Starts Unix socket (if socketPath non-empty) and loopback HTTP endpoint.
    bool start(const QString &socketPath, bool enableHttp, QString *error = nullptr);
    void stop();

    QString socketPath() const { return m_socketPath; }
    quint16 httpPort() const { return m_httpPort; }
    QString httpUrl() const;

    void setHandler(ToolHandler handler) { m_handler = std::move(handler); }

    // Principal lifecycle (tokens live only in memory).
    Principal createPrincipal(const QString &principalId, const QString &taskId,
                              const QString &role, int depth, const QStringList &scopes = {});
    void revokePrincipal(const QString &principalId);
    const Principal *authenticate(const QString &token) const;

    // Tool definitions (matching docs/protocol/schemas/hub-tools.schema.json + goal_status/goal_stop).
    static QJsonArray allToolSchemas();
    static QStringList defaultScopesForRole(const QString &role);
    static QJsonArray toolSchemasForScopes(const QStringList &scopes);
    static bool toolAllowed(const Principal &p, const QString &name);

    // Direct in-process call (MCP-over-ACP transport).
    void dispatch(const Principal &principal, const QString &name, const QJsonObject &args, ToolReply reply);

    // Builds the ACP `mcpServers` array for a principal given the CLI's `agentCapabilities`.
    QJsonArray mcpServersForAgent(const Principal &principal, const QJsonObject &agentCaps,
                                  const QString &zabotctlPath = QString()) const;

signals:
    void toolCalled(const QString &principalId, const QString &toolName, bool ok, qint64 durationUs);

private:
    struct UnixConn {
        int fd = -1;
        QSocketNotifier *notifier = nullptr;
        QByteArray readBuf;
        QByteArray writeBuf;
    };

    struct HttpConn {
        int fd = -1;
        QSocketNotifier *notifier = nullptr;
        QByteArray readBuf;
        bool headersDone = false;
        int contentLength = 0;
        bool chunked = false;
    };

    void acceptUnix();
    void onUnixRead(int fd);
    void handleUnixLine(int fd, const QByteArray &line);
    void writeUnixAndCloseLater(int fd, const QJsonObject &obj);
    void closeUnixConn(int fd);

    void acceptHttp();
    void onHttpRead(int fd);
    void handleHttpRequest(int fd, const QByteArray &headerPart, const QByteArray &body);
    void sendHttpResponse(int fd, int status, const QByteArray &statusText, const QByteArray &contentType,
                          const QByteArray &body, const QString &sessionId = QString());
    void closeHttpConn(int fd);

    void handleMcpJsonRpc(const Principal &p, const QJsonObject &req,
                          std::function<void(const QJsonObject &response)> respond);

    static QString generateToken();
    static bool constantTimeEquals(const QString &a, const QString &b);

    ToolHandler m_handler;
    QHash<QString, Principal> m_principalsById;
    QString m_socketPath;
    int m_unixListenFd = -1;
    QSocketNotifier *m_unixAccept = nullptr;
    QHash<int, UnixConn *> m_unixConns;

    quint16 m_httpPort = 0;
    int m_httpListenFd = -1;
    QSocketNotifier *m_httpAccept = nullptr;
    QHash<int, HttpConn *> m_httpConns;
};

} // namespace zabot::hub
