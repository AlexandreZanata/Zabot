#pragma once

#include "../core/CoreApi.h"

#include <QHash>
#include <QObject>
#include <QSocketNotifier>
#include <QString>
#include <QTimer>

namespace zabot::daemon {

// Non-blocking Unix domain socket JSON-RPC 2.0 server for zabotd (ADR-0001, ADR-0016, INV-04).
//   - $XDG_RUNTIME_DIR/zabot-orq/core.sock (dir 0700, socket 0600)
//   - SO_PEERCRED same-UID verification
//   - sd_listen_fds socket activation (when ZABOT_HAVE_SYSTEMD)
//   - flock() single-instance guard on core.lock
//   - 8 MiB per-client output queue cap (-32070 overloaded)
//   - 33 ms coalescing buffer for ephemeral events
class RpcServer : public QObject
{
    Q_OBJECT
public:
    explicit RpcServer(core::CoreApi *core, QObject *parent = nullptr);
    ~RpcServer() override;

    static QString defaultSocketPath();

    bool start(const QString &socketPath, const QString &lockPath = QString(), QString *error = nullptr);
    void stop();
    bool isRunning() const { return m_listenFd >= 0; }
    QString socketPath() const { return m_socketPath; }
    int clientCount() const { return m_clients.size(); }

    void queueEphemeralEvent(const QString &key, const QJsonObject &event);
    void broadcastEvent(const QJsonObject &event);

signals:
    void shutdownRequested();

private:
    struct Client {
        int fd = -1;
        QByteArray inBuf;
        QByteArray outBuf;
        QSocketNotifier *readNotifier = nullptr;
        QSocketNotifier *writeNotifier = nullptr;
        bool subscribed = true;
    };

    void onAccept();
    void onClientRead(int id);
    void onClientWrite(int id);
    void handleRequest(int id, const QJsonObject &msg);
    void sendToClient(int id, const QJsonObject &obj, bool isEvent = false);
    void closeClient(int id);
    void flushEphemeral();

    core::CoreApi *m_core = nullptr;
    QString m_socketPath;
    int m_listenFd = -1;
    int m_lockFd = -1;
    bool m_ownsSocketFile = false;
    int m_nextClientId = 1;
    QSocketNotifier *m_acceptNotifier = nullptr;
    QHash<int, Client *> m_clients;
    QHash<QString, QJsonObject> m_ephemeralCoalesced;
    QTimer m_ephemeralTimer;
};

} // namespace zabot::daemon
