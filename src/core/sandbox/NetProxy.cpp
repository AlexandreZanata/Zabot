#include "NetProxy.h"

#include "../i18n/Translator.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <QRegularExpression>

namespace zabot::sandbox {

namespace {

bool setNonBlocking(int fd)
{
    const int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0)
        return false;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

bool matchHostPattern(const QString &patternRaw, const QString &hostRaw)
{
    const QString pat = patternRaw.trimmed().toLower();
    const QString host = hostRaw.trimmed().toLower();
    if (pat.isEmpty() || host.isEmpty())
        return false;
    if (pat == QLatin1String("*"))
        return true;
    if (pat.startsWith(QLatin1String("*."))) {
        const QString suffix = pat.mid(1); // ".example.com"
        return host.endsWith(suffix) && host.size() > suffix.size();
    }
    return pat == host;
}

} // namespace

NetProxy::NetProxy(QObject *parent)
    : QObject(parent)
{
}

NetProxy::~NetProxy()
{
    stop();
}

void NetProxy::setAllowHosts(const QStringList &hosts)
{
    m_allowHosts = hosts;
}

bool NetProxy::isHostAllowed(const QString &host) const
{
    // Fail-closed: empty allowlist denies every host.
    if (m_allowHosts.isEmpty())
        return false;
    for (const QString &pat : m_allowHosts) {
        if (matchHostPattern(pat, host))
            return true;
    }
    return false;
}

QString NetProxy::proxyUrl() const
{
    if (!isRunning())
        return QString();
    return QStringLiteral("http://127.0.0.1:%1").arg(m_port);
}

bool NetProxy::start(quint16 port, QString *error)
{
    stop();
    const int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        if (error) *error = QString::fromLocal8Bit(strerror(errno));
        return false;
    }
    int opt = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);

    if (::bind(fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) != 0 ||
        ::listen(fd, 64) != 0) {
        if (error) *error = QString::fromLocal8Bit(strerror(errno));
        ::close(fd);
        return false;
    }

    socklen_t len = sizeof(addr);
    if (::getsockname(fd, reinterpret_cast<struct sockaddr *>(&addr), &len) == 0)
        m_port = ntohs(addr.sin_port);
    setNonBlocking(fd);

    m_listenFd = fd;
    m_acceptNotifier = new QSocketNotifier(m_listenFd, QSocketNotifier::Read, this);
    connect(m_acceptNotifier, &QSocketNotifier::activated, this, [this](QSocketDescriptor) { onAccept(); });
    return true;
}

void NetProxy::stop()
{
    const QList<int> ids = m_conns.keys();
    for (int id : ids)
        closeConn(id);
    if (m_acceptNotifier) {
        m_acceptNotifier->setEnabled(false);
        m_acceptNotifier->deleteLater();
        m_acceptNotifier = nullptr;
    }
    if (m_listenFd >= 0) {
        ::close(m_listenFd);
        m_listenFd = -1;
    }
    m_port = 0;
}

void NetProxy::onAccept()
{
    while (true) {
        const int cfd = ::accept4(m_listenFd, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (cfd < 0)
            break;
        const int id = m_nextId++;
        auto *c = new Conn;
        c->clientFd = cfd;
        c->clientRead = new QSocketNotifier(cfd, QSocketNotifier::Read, this);
        c->clientWrite = new QSocketNotifier(cfd, QSocketNotifier::Write, this);
        c->clientWrite->setEnabled(false);
        connect(c->clientRead, &QSocketNotifier::activated, this, [this, id](QSocketDescriptor) { onClientRead(id); });
        connect(c->clientWrite, &QSocketNotifier::activated, this, [this, id](QSocketDescriptor) { onClientWrite(id); });
        m_conns.insert(id, c);
    }
}

void NetProxy::setWriteInterest(QSocketNotifier *n, bool want)
{
    if (n && n->isEnabled() != want)
        n->setEnabled(want);
}

void NetProxy::sendHttpReply(int id, const QByteArray &data, bool closeAfter)
{
    Conn *c = m_conns.value(id, nullptr);
    if (!c)
        return;
    c->toClient.append(data);
    if (closeAfter) {
        const ssize_t n = ::send(c->clientFd, c->toClient.constData(), static_cast<size_t>(c->toClient.size()), MSG_NOSIGNAL);
        Q_UNUSED(n);
        closeConn(id);
        return;
    }
    setWriteInterest(c->clientWrite, true);
}

void NetProxy::onClientRead(int id)
{
    Conn *c = m_conns.value(id, nullptr);
    if (!c)
        return;
    char buf[16384];
    const ssize_t n = ::recv(c->clientFd, buf, sizeof(buf), 0);
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
        closeConn(id);
        return;
    }
    if (n < 0)
        return;

    if (!c->tunnelEstablished) {
        c->headerBuf.append(buf, int(n));
        if (c->headerBuf.size() > 16384) {
            sendHttpReply(id, "HTTP/1.1 400 Bad Request\r\nConnection: close\r\n\r\n", true);
            return;
        }
        if (c->headerBuf.contains("\r\n\r\n"))
            handleConnectHeader(id);
    } else {
        c->toUpstream.append(buf, int(n));
        setWriteInterest(c->upstreamWrite, true);
    }
}

void NetProxy::handleConnectHeader(int id)
{
    Conn *c = m_conns.value(id, nullptr);
    if (!c)
        return;
    const int eol = c->headerBuf.indexOf("\r\n");
    const QString requestLine = QString::fromLatin1(c->headerBuf.left(eol));
    const QStringList parts = requestLine.split(' ', Qt::SkipEmptyParts);
    if (parts.size() < 2) {
        sendHttpReply(id, "HTTP/1.1 400 Bad Request\r\nConnection: close\r\n\r\n", true);
        return;
    }

    const QString method = parts[0].toUpper();
    QString target = parts[1];
    QString host;
    quint16 port = 0;

    if (method == QLatin1String("CONNECT")) {
        const int colon = target.lastIndexOf(':');
        if (colon > 0) {
            host = target.left(colon);
            port = static_cast<quint16>(target.mid(colon + 1).toUInt());
        } else {
            host = target;
            port = 443;
        }
    } else {
        // Plain HTTP proxy request (e.g. GET http://example.com/path HTTP/1.1): extract host for allowlist check.
        const int schemeIdx = target.indexOf(QLatin1String("://"));
        QString authority = (schemeIdx >= 0) ? target.mid(schemeIdx + 3) : target;
        const int slash = authority.indexOf('/');
        if (slash >= 0)
            authority = authority.left(slash);
        const int colon = authority.lastIndexOf(':');
        if (colon > 0) {
            host = authority.left(colon);
            port = static_cast<quint16>(authority.mid(colon + 1).toUInt());
        } else {
            host = authority;
            port = 80;
        }
    }

    if (host.startsWith('[') && host.endsWith(']'))
        host = host.mid(1, host.size() - 2);

    if (!isHostAllowed(host)) {
        emit requestDenied(host, port, i18n::tr("sandbox.proxy_denied", { host }));
        sendHttpReply(id,
                      "HTTP/1.1 403 Forbidden\r\nContent-Type: text/plain\r\nConnection: close\r\n\r\n"
                      "Blocked by Zabot sandbox allowlist\n",
                      true);
        return;
    }

    // Resolve and open non-blocking upstream TCP socket.
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo *res = nullptr;
    const QByteArray hostBytes = host.toUtf8();
    const QByteArray portBytes = QByteArray::number(port);
    if (::getaddrinfo(hostBytes.constData(), portBytes.constData(), &hints, &res) != 0 || !res) {
        sendHttpReply(id, "HTTP/1.1 502 Bad Gateway\r\nConnection: close\r\n\r\n", true);
        return;
    }

    int ufd = -1;
    for (struct addrinfo *rp = res; rp; rp = rp->ai_next) {
        ufd = ::socket(rp->ai_family, rp->ai_socktype | SOCK_NONBLOCK | SOCK_CLOEXEC, rp->ai_protocol);
        if (ufd < 0)
            continue;
        const int cr = ::connect(ufd, rp->ai_addr, rp->ai_addrlen);
        if (cr == 0 || errno == EINPROGRESS)
            break;
        ::close(ufd);
        ufd = -1;
    }
    ::freeaddrinfo(res);

    if (ufd < 0) {
        sendHttpReply(id, "HTTP/1.1 502 Bad Gateway\r\nConnection: close\r\n\r\n", true);
        return;
    }

    emit requestAllowed(host, port);
    c->upstreamFd = ufd;
    c->tunnelEstablished = true;
    c->upstreamRead = new QSocketNotifier(ufd, QSocketNotifier::Read, this);
    c->upstreamWrite = new QSocketNotifier(ufd, QSocketNotifier::Write, this);
    connect(c->upstreamRead, &QSocketNotifier::activated, this, [this, id](QSocketDescriptor) { onUpstreamRead(id); });
    connect(c->upstreamWrite, &QSocketNotifier::activated, this, [this, id](QSocketDescriptor) { onUpstreamWrite(id); });

    if (method == QLatin1String("CONNECT")) {
        c->toClient.append("HTTP/1.1 200 Connection Established\r\n\r\n");
        setWriteInterest(c->clientWrite, true);
        setWriteInterest(c->upstreamWrite, false);
    } else {
        c->toUpstream.append(c->headerBuf);
        setWriteInterest(c->upstreamWrite, true);
    }
    c->headerBuf.clear();
}

void NetProxy::onClientWrite(int id)
{
    Conn *c = m_conns.value(id, nullptr);
    if (!c || c->toClient.isEmpty()) {
        if (c) setWriteInterest(c->clientWrite, false);
        return;
    }
    const ssize_t n = ::send(c->clientFd, c->toClient.constData(), static_cast<size_t>(c->toClient.size()), MSG_NOSIGNAL);
    if (n > 0)
        c->toClient.remove(0, int(n));
    else if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
        closeConn(id);
        return;
    }
    if (c->toClient.isEmpty())
        setWriteInterest(c->clientWrite, false);
}

void NetProxy::onUpstreamRead(int id)
{
    Conn *c = m_conns.value(id, nullptr);
    if (!c)
        return;
    char buf[16384];
    const ssize_t n = ::recv(c->upstreamFd, buf, sizeof(buf), 0);
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
        closeConn(id);
        return;
    }
    if (n > 0) {
        c->toClient.append(buf, int(n));
        setWriteInterest(c->clientWrite, true);
    }
}

void NetProxy::onUpstreamWrite(int id)
{
    Conn *c = m_conns.value(id, nullptr);
    if (!c || c->toUpstream.isEmpty()) {
        if (c) setWriteInterest(c->upstreamWrite, false);
        return;
    }
    const ssize_t n = ::send(c->upstreamFd, c->toUpstream.constData(), static_cast<size_t>(c->toUpstream.size()), MSG_NOSIGNAL);
    if (n > 0)
        c->toUpstream.remove(0, int(n));
    else if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
        closeConn(id);
        return;
    }
    if (c->toUpstream.isEmpty())
        setWriteInterest(c->upstreamWrite, false);
}

void NetProxy::closeConn(int id)
{
    Conn *c = m_conns.take(id);
    if (!c)
        return;
    auto dropNotifier = [](QSocketNotifier *n) {
        if (n) { n->setEnabled(false); n->deleteLater(); }
    };
    dropNotifier(c->clientRead);
    dropNotifier(c->clientWrite);
    dropNotifier(c->upstreamRead);
    dropNotifier(c->upstreamWrite);
    if (c->clientFd >= 0) ::close(c->clientFd);
    if (c->upstreamFd >= 0) ::close(c->upstreamFd);
    delete c;
}

} // namespace zabot::sandbox
