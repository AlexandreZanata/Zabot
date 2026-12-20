#pragma once

#include <QHash>
#include <QObject>
#include <QSocketNotifier>
#include <QString>
#include <QStringList>

#include <functional>

namespace zabot::sandbox {

// Non-blocking loopback HTTP CONNECT proxy enforcing a strict host allowlist (fail-closed, ADR-0003).
// Uses POSIX sockets + QSocketNotifier so Qt6::Network is not required.
class NetProxy : public QObject
{
    Q_OBJECT
public:
    explicit NetProxy(QObject *parent = nullptr);
    ~NetProxy() override;

    void setAllowHosts(const QStringList &hosts);
    QStringList allowHosts() const { return m_allowHosts; }
    bool isHostAllowed(const QString &host) const;

    bool start(quint16 port = 0, QString *error = nullptr);
    void stop();
    bool isRunning() const { return m_listenFd >= 0; }
    quint16 port() const { return m_port; }
    QString proxyUrl() const;

signals:
    void requestAllowed(const QString &host, quint16 port);
    void requestDenied(const QString &host, quint16 port, const QString &reason);

private:
    struct Conn {
        int clientFd = -1;
        int upstreamFd = -1;
        bool tunnelEstablished = false;
        QByteArray headerBuf;
        QByteArray toClient;
        QByteArray toUpstream;
        QSocketNotifier *clientRead = nullptr;
        QSocketNotifier *clientWrite = nullptr;
        QSocketNotifier *upstreamRead = nullptr;
        QSocketNotifier *upstreamWrite = nullptr;
    };

    void onAccept();
    void onClientRead(int id);
    void onClientWrite(int id);
    void onUpstreamRead(int id);
    void onUpstreamWrite(int id);
    void handleConnectHeader(int id);
    void closeConn(int id);
    void setWriteInterest(QSocketNotifier *n, bool want);
    void sendHttpReply(int id, const QByteArray &statusLineAndBody, bool closeAfter = false);

    QStringList m_allowHosts;
    int m_listenFd = -1;
    quint16 m_port = 0;
    int m_nextId = 1;
    QSocketNotifier *m_acceptNotifier = nullptr;
    QHash<int, Conn *> m_conns;
};

} // namespace zabot::sandbox
