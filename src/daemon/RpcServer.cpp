#include "RpcServer.h"

#include "../core/i18n/Translator.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>

#ifdef ZABOT_HAVE_SYSTEMD
#include <systemd/sd-daemon.h>
#endif

namespace zabot::daemon {

namespace {
constexpr qint64 kMaxClientQueueBytes = 8 * 1024 * 1024; // 8 MiB cap (core-rpc.md)
constexpr qint64 kMaxRequestLineBytes = 1024 * 1024;     // 1 MiB request cap

bool setNonBlocking(int fd)
{
    const int flags = ::fcntl(fd, F_GETFL, 0);
    return flags >= 0 && ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}
} // namespace

QString RpcServer::defaultSocketPath()
{
    QString runtimeDir = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (runtimeDir.isEmpty())
        runtimeDir = QStringLiteral("/tmp/zabot-runtime-%1").arg(::getuid());
    return runtimeDir + QStringLiteral("/zabot-orq/core.sock");
}

RpcServer::RpcServer(core::CoreApi *core, QObject *parent)
    : QObject(parent)
    , m_core(core)
{
    if (m_core) {
        connect(m_core, &core::CoreApi::eventReceived, this, &RpcServer::broadcastEvent);
    }
    m_ephemeralTimer.setSingleShot(true);
    m_ephemeralTimer.setInterval(33);
    connect(&m_ephemeralTimer, &QTimer::timeout, this, &RpcServer::flushEphemeral);
}

RpcServer::~RpcServer()
{
    stop();
}

bool RpcServer::start(const QString &socketPath, const QString &lockPath, QString *error)
{
    stop();
    m_socketPath = socketPath;
    const QString sockDir = QFileInfo(socketPath).absolutePath();
    QDir().mkpath(sockDir);
    ::chmod(sockDir.toLocal8Bit().constData(), 0700);

    // Single-instance advisory lock (INV-05: one core daemon per data dir).
    const QString effectiveLock = lockPath.isEmpty() ? (sockDir + QStringLiteral("/core.lock")) : lockPath;
    m_lockFd = ::open(effectiveLock.toLocal8Bit().constData(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (m_lockFd < 0 || ::flock(m_lockFd, LOCK_EX | LOCK_NB) != 0) {
        if (error) *error = i18n::tr("daemon.lock_busy", { effectiveLock });
        if (m_lockFd >= 0) { ::close(m_lockFd); m_lockFd = -1; }
        return false;
    }

    int fd = -1;
#ifdef ZABOT_HAVE_SYSTEMD
    const int nFds = sd_listen_fds(0);
    if (nFds >= 1) {
        fd = SD_LISTEN_FDS_START;
        m_ownsSocketFile = false;
    }
#endif
    if (fd < 0) {
        const QByteArray pathBytes = socketPath.toLocal8Bit();
        struct sockaddr_un addr;
        memset(&addr, 0, sizeof(addr));
        if (static_cast<size_t>(pathBytes.size()) >= sizeof(addr.sun_path)) {
            if (error) *error = QStringLiteral("Socket path too long: %1").arg(socketPath);
            ::close(m_lockFd);
            m_lockFd = -1;
            return false;
        }
        ::unlink(pathBytes.constData());
        fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd < 0) {
            if (error) *error = QString::fromLocal8Bit(strerror(errno));
            ::close(m_lockFd);
            m_lockFd = -1;
            return false;
        }
        addr.sun_family = AF_UNIX;
        memcpy(addr.sun_path, pathBytes.constData(), static_cast<size_t>(pathBytes.size()));
        if (::bind(fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) != 0 ||
            ::chmod(pathBytes.constData(), 0600) != 0 ||
            ::listen(fd, 32) != 0) {
            if (error) *error = QString::fromLocal8Bit(strerror(errno));
            ::close(fd);
            ::close(m_lockFd);
            m_lockFd = -1;
            return false;
        }
        m_ownsSocketFile = true;
    }

    setNonBlocking(fd);
    m_listenFd = fd;
    m_acceptNotifier = new QSocketNotifier(m_listenFd, QSocketNotifier::Read, this);
    connect(m_acceptNotifier, &QSocketNotifier::activated, this, [this](QSocketDescriptor) { onAccept(); });
    return true;
}

void RpcServer::stop()
{
    m_ephemeralTimer.stop();
    m_ephemeralCoalesced.clear();
    const QList<int> ids = m_clients.keys();
    for (int id : ids)
        closeClient(id);
    if (m_acceptNotifier) {
        m_acceptNotifier->setEnabled(false);
        m_acceptNotifier->deleteLater();
        m_acceptNotifier = nullptr;
    }
    if (m_listenFd >= 0) {
        ::close(m_listenFd);
        m_listenFd = -1;
    }
    if (m_ownsSocketFile && !m_socketPath.isEmpty()) {
        ::unlink(m_socketPath.toLocal8Bit().constData());
        m_ownsSocketFile = false;
    }
    if (m_lockFd >= 0) {
        ::flock(m_lockFd, LOCK_UN);
        ::close(m_lockFd);
        m_lockFd = -1;
    }
}

void RpcServer::onAccept()
{
    while (true) {
        const int cfd = ::accept4(m_listenFd, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (cfd < 0)
            break;

        // SO_PEERCRED same-UID verification (security.md).
        struct ucred cred;
        socklen_t len = sizeof(cred);
        if (::getsockopt(cfd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 || cred.uid != ::getuid()) {
            const QByteArray errLine =
                "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32001,\"message\":\"Unauthorized UID\"}}\n";
            const ssize_t ignored = ::send(cfd, errLine.constData(), static_cast<size_t>(errLine.size()), MSG_NOSIGNAL);
            Q_UNUSED(ignored);
            ::close(cfd);
            continue;
        }

        const int id = m_nextClientId++;
        auto *c = new Client;
        c->fd = cfd;
        c->readNotifier = new QSocketNotifier(cfd, QSocketNotifier::Read, this);
        c->writeNotifier = new QSocketNotifier(cfd, QSocketNotifier::Write, this);
        c->writeNotifier->setEnabled(false);
        connect(c->readNotifier, &QSocketNotifier::activated, this, [this, id](QSocketDescriptor) { onClientRead(id); });
        connect(c->writeNotifier, &QSocketNotifier::activated, this, [this, id](QSocketDescriptor) { onClientWrite(id); });
        m_clients.insert(id, c);
    }
}

void RpcServer::onClientRead(int id)
{
    Client *c = m_clients.value(id, nullptr);
    if (!c)
        return;
    char buf[16384];
    while (true) {
        const ssize_t n = ::recv(c->fd, buf, sizeof(buf), 0);
        if (n > 0) {
            c->inBuf.append(buf, int(n));
            if (c->inBuf.size() > kMaxRequestLineBytes) {
                closeClient(id);
                return;
            }
        } else if (n == 0) {
            closeClient(id);
            return;
        } else {
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                break;
            closeClient(id);
            return;
        }
    }

    int nl;
    while ((nl = c->inBuf.indexOf('\n')) >= 0) {
        const QByteArray line = c->inBuf.left(nl).trimmed();
        c->inBuf.remove(0, nl + 1);
        if (line.isEmpty())
            continue;
        QJsonParseError pe;
        const QJsonDocument doc = QJsonDocument::fromJson(line, &pe);
        if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
            QJsonObject errObj;
            errObj.insert(QStringLiteral("jsonrpc"), QStringLiteral("2.0"));
            errObj.insert(QStringLiteral("id"), QJsonValue::Null);
            QJsonObject e;
            e.insert(QStringLiteral("code"), -32700);
            e.insert(QStringLiteral("message"), QStringLiteral("Invalid JSON"));
            errObj.insert(QStringLiteral("error"), e);
            sendToClient(id, errObj);
            continue;
        }
        handleRequest(id, doc.object());
    }
}

void RpcServer::handleRequest(int id, const QJsonObject &msg)
{
    const QJsonValue reqId = msg.value(QStringLiteral("id"));
    const QString method = msg.value(QStringLiteral("method")).toString();
    const QJsonObject params = msg.value(QStringLiteral("params")).toObject();

    if (method == QLatin1String("core/shutdown")) {
        QJsonObject resp;
        resp.insert(QStringLiteral("jsonrpc"), QStringLiteral("2.0"));
        resp.insert(QStringLiteral("id"), reqId);
        resp.insert(QStringLiteral("result"), QJsonObject{ { QStringLiteral("stopping"), true } });
        sendToClient(id, resp);
        if (Client *c = m_clients.value(id, nullptr); c && !c->outBuf.isEmpty()) {
            const ssize_t n = ::send(c->fd, c->outBuf.constData(), static_cast<size_t>(c->outBuf.size()), MSG_NOSIGNAL);
            if (n > 0) c->outBuf.remove(0, int(n));
        }
        QTimer::singleShot(0, this, &RpcServer::shutdownRequested);
        return;
    }

    if (!m_core)
        return;

    m_core->call(method, params, [this, id, reqId](bool ok, const QJsonObject &result, int errCode, const QString &errMsg) {
        if (!m_clients.contains(id) || reqId.isUndefined())
            return;
        QJsonObject resp;
        resp.insert(QStringLiteral("jsonrpc"), QStringLiteral("2.0"));
        resp.insert(QStringLiteral("id"), reqId);
        if (ok) {
            resp.insert(QStringLiteral("result"), result);
        } else {
            QJsonObject e;
            e.insert(QStringLiteral("code"), errCode);
            e.insert(QStringLiteral("message"), errMsg);
            resp.insert(QStringLiteral("error"), e);
        }
        sendToClient(id, resp);
    });
}

void RpcServer::sendToClient(int id, const QJsonObject &obj, bool isEvent)
{
    Client *c = m_clients.value(id, nullptr);
    if (!c)
        return;
    const QByteArray bytes = QJsonDocument(obj).toJson(QJsonDocument::Compact) + '\n';
    if (c->outBuf.size() + bytes.size() > kMaxClientQueueBytes) {
        if (isEvent) {
            // Send explicit overload error and disconnect slow event consumer so daemon stays healthy.
            const QByteArray overload =
                "{\"jsonrpc\":\"2.0\",\"method\":\"core/error\",\"params\":{\"code\":-32070,\"message\":\"overloaded\"}}\n";
            const ssize_t ignored = ::send(c->fd, overload.constData(), static_cast<size_t>(overload.size()), MSG_NOSIGNAL);
            Q_UNUSED(ignored);
            closeClient(id);
        }
        return;
    }
    c->outBuf.append(bytes);
    if (c->writeNotifier && !c->writeNotifier->isEnabled())
        c->writeNotifier->setEnabled(true);
}

void RpcServer::onClientWrite(int id)
{
    Client *c = m_clients.value(id, nullptr);
    if (!c || c->outBuf.isEmpty()) {
        if (c && c->writeNotifier) c->writeNotifier->setEnabled(false);
        return;
    }
    const ssize_t n = ::send(c->fd, c->outBuf.constData(), static_cast<size_t>(c->outBuf.size()), MSG_NOSIGNAL);
    if (n > 0)
        c->outBuf.remove(0, int(n));
    else if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
        closeClient(id);
        return;
    }
    if (c->outBuf.isEmpty() && c->writeNotifier)
        c->writeNotifier->setEnabled(false);
}

void RpcServer::queueEphemeralEvent(const QString &key, const QJsonObject &event)
{
    m_ephemeralCoalesced.insert(key, event);
    if (!m_ephemeralTimer.isActive())
        m_ephemeralTimer.start();
}

void RpcServer::flushEphemeral()
{
    const auto map = std::move(m_ephemeralCoalesced);
    m_ephemeralCoalesced.clear();
    for (auto it = map.begin(); it != map.end(); ++it)
        broadcastEvent(it.value());
}

void RpcServer::broadcastEvent(const QJsonObject &event)
{
    QJsonObject note;
    note.insert(QStringLiteral("jsonrpc"), QStringLiteral("2.0"));
    note.insert(QStringLiteral("method"), QStringLiteral("core/event"));
    note.insert(QStringLiteral("params"), event);
    const QList<int> ids = m_clients.keys();
    for (int id : ids)
        sendToClient(id, note, true);
}

void RpcServer::closeClient(int id)
{
    Client *c = m_clients.take(id);
    if (!c)
        return;
    if (c->readNotifier) { c->readNotifier->setEnabled(false); c->readNotifier->deleteLater(); }
    if (c->writeNotifier) { c->writeNotifier->setEnabled(false); c->writeNotifier->deleteLater(); }
    if (c->fd >= 0) ::close(c->fd);
    delete c;
}

} // namespace zabot::daemon
