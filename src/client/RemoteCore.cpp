#include "RemoteCore.h"

#include "../core/i18n/Translator.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <QJsonArray>
#include <QJsonDocument>

namespace zabot::client {

RemoteCore::RemoteCore(QObject *parent)
    : core::CoreApi(parent)
{
    m_reconnectTimer.setSingleShot(true);
    connect(&m_reconnectTimer, &QTimer::timeout, this, [this]() {
        if (!m_connected)
            connectToDaemon();
    });
}

RemoteCore::~RemoteCore()
{
    m_autoReconnect = false;
    disconnectFromDaemon();
}

bool RemoteCore::connectToDaemon()
{
    disconnectFromDaemon();
    if (m_socketPath.isEmpty())
        return false;

    const QByteArray pathBytes = m_socketPath.toLocal8Bit();
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    if (static_cast<size_t>(pathBytes.size()) >= sizeof(addr.sun_path))
        return false;
    addr.sun_family = AF_UNIX;
    memcpy(addr.sun_path, pathBytes.constData(), static_cast<size_t>(pathBytes.size()));

    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return false;

    const int rc = ::connect(fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr));
    if (rc < 0 && errno != EINPROGRESS) {
        ::close(fd);
        scheduleReconnect();
        return false;
    }

    m_fd = fd;
    m_connecting = (rc < 0);
    m_connected = (rc == 0);
    m_readNotifier = new QSocketNotifier(m_fd, QSocketNotifier::Read, this);
    m_writeNotifier = new QSocketNotifier(m_fd, QSocketNotifier::Write, this);
    m_writeNotifier->setEnabled(m_connecting);

    connect(m_readNotifier, &QSocketNotifier::activated, this, [this](QSocketDescriptor) { onReadReady(); });
    connect(m_writeNotifier, &QSocketNotifier::activated, this, [this](QSocketDescriptor) { onWriteReady(); });

    if (m_connected) {
        m_backoffMs = 200;
        emit connectionStateChanged(true);
        performHandshakeAndCatchUp();
    }
    return true;
}

void RemoteCore::disconnectFromDaemon()
{
    m_reconnectTimer.stop();
    if (m_readNotifier) {
        m_readNotifier->setEnabled(false);
        m_readNotifier->deleteLater();
        m_readNotifier = nullptr;
    }
    if (m_writeNotifier) {
        m_writeNotifier->setEnabled(false);
        m_writeNotifier->deleteLater();
        m_writeNotifier = nullptr;
    }
    if (m_fd >= 0) {
        ::close(m_fd);
        m_fd = -1;
    }
    const bool wasConnected = m_connected;
    m_connected = false;
    m_connecting = false;
    m_inBuf.clear();
    m_outBuf.clear();

    const auto pending = std::move(m_pending);
    m_pending.clear();
    for (auto it = pending.begin(); it != pending.end(); ++it) {
        if (it.value())
            it.value()(false, QJsonObject(), -32000, i18n::tr("daemon.disconnected"));
    }
    if (wasConnected)
        emit connectionStateChanged(false);
}

void RemoteCore::handleDisconnect()
{
    disconnectFromDaemon();
    scheduleReconnect();
}

void RemoteCore::scheduleReconnect()
{
    if (!m_autoReconnect)
        return;
    m_reconnectTimer.start(m_backoffMs);
    m_backoffMs = qMin(m_backoffMs * 2, 10000);
}

void RemoteCore::performHandshakeAndCatchUp()
{
    QJsonObject hello;
    hello.insert(QStringLiteral("protocol_major"), core::kCoreRpcMajorVersion);
    if (!m_lang.isEmpty())
        hello.insert(QStringLiteral("lang"), m_lang);
    const qint64 resumeFrom = m_store.lastSeq();
    call(QStringLiteral("core/hello"), hello, [this, resumeFrom](bool ok, const QJsonObject &, int, const QString &) {
        if (ok)
            fetchCatchUpBatch(resumeFrom);
    });
}

void RemoteCore::fetchCatchUpBatch(qint64 afterSeq)
{
    QJsonObject p;
    p.insert(QStringLiteral("after_seq"), afterSeq);
    p.insert(QStringLiteral("limit"), 200);
    call(QStringLiteral("events/subscribe"), p, [this](bool ok, const QJsonObject &res, int, const QString &) {
        if (!ok)
            return;
        const QJsonArray arr = res.value(QStringLiteral("events")).toArray();
        for (const QJsonValue &v : arr) {
            const QJsonObject ev = v.toObject();
            if (m_store.applyEvent(ev))
                emit eventReceived(ev);
        }
        if (res.value(QStringLiteral("has_more")).toBool(false))
            fetchCatchUpBatch(qint64(res.value(QStringLiteral("last_seq")).toDouble(m_store.lastSeq())));
    });
}

void RemoteCore::call(const QString &method, const QJsonObject &params, Callback cb)
{
    if (m_fd < 0) {
        if (cb) cb(false, QJsonObject(), -32000, i18n::tr("daemon.disconnected"));
        return;
    }
    const qint64 id = m_nextId++;
    if (cb)
        m_pending.insert(id, std::move(cb));
    QJsonObject req;
    req.insert(QStringLiteral("jsonrpc"), QStringLiteral("2.0"));
    req.insert(QStringLiteral("id"), id);
    req.insert(QStringLiteral("method"), method);
    req.insert(QStringLiteral("params"), params);
    enqueueJson(req);
}

void RemoteCore::enqueueJson(const QJsonObject &obj)
{
    m_outBuf.append(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    m_outBuf.append('\n');
    if (m_writeNotifier && !m_writeNotifier->isEnabled())
        m_writeNotifier->setEnabled(true);
}

void RemoteCore::onWriteReady()
{
    if (m_fd < 0)
        return;
    if (m_connecting) {
        int soErr = 0;
        socklen_t len = sizeof(soErr);
        if (::getsockopt(m_fd, SOL_SOCKET, SO_ERROR, &soErr, &len) != 0 || soErr != 0) {
            handleDisconnect();
            return;
        }
        m_connecting = false;
        m_connected = true;
        m_backoffMs = 200;
        emit connectionStateChanged(true);
        performHandshakeAndCatchUp();
    }
    if (m_outBuf.isEmpty()) {
        if (m_writeNotifier) m_writeNotifier->setEnabled(false);
        return;
    }
    const ssize_t n = ::send(m_fd, m_outBuf.constData(), static_cast<size_t>(m_outBuf.size()), MSG_NOSIGNAL);
    if (n > 0)
        m_outBuf.remove(0, int(n));
    else if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
        handleDisconnect();
        return;
    }
    if (m_outBuf.isEmpty() && m_writeNotifier)
        m_writeNotifier->setEnabled(false);
}

void RemoteCore::onReadReady()
{
    if (m_fd < 0)
        return;
    char buf[16384];
    while (true) {
        const ssize_t n = ::recv(m_fd, buf, sizeof(buf), 0);
        if (n > 0) {
            m_inBuf.append(buf, int(n));
        } else if (n == 0) {
            handleDisconnect();
            return;
        } else {
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                break;
            handleDisconnect();
            return;
        }
    }

    int nl;
    while ((nl = m_inBuf.indexOf('\n')) >= 0) {
        const QByteArray line = m_inBuf.left(nl).trimmed();
        m_inBuf.remove(0, nl + 1);
        if (line.isEmpty())
            continue;
        QJsonParseError pe;
        const QJsonDocument doc = QJsonDocument::fromJson(line, &pe);
        if (pe.error == QJsonParseError::NoError && doc.isObject())
            handleMessage(doc.object());
    }
}

void RemoteCore::handleMessage(const QJsonObject &msg)
{
    if (msg.contains(QStringLiteral("method")) && !msg.contains(QStringLiteral("id"))) {
        const QString method = msg.value(QStringLiteral("method")).toString();
        if (method == QLatin1String("core/event")) {
            const QJsonObject ev = msg.value(QStringLiteral("params")).toObject();
            if (m_store.applyEvent(ev))
                emit eventReceived(ev);
        }
        return;
    }
    if (msg.contains(QStringLiteral("id"))) {
        const qint64 id = qint64(msg.value(QStringLiteral("id")).toDouble(-1));
        if (!m_pending.contains(id))
            return;
        auto cb = m_pending.take(id);
        if (!cb)
            return;
        if (msg.contains(QStringLiteral("error"))) {
            const QJsonObject e = msg.value(QStringLiteral("error")).toObject();
            cb(false, QJsonObject(), e.value(QStringLiteral("code")).toInt(-32000),
               e.value(QStringLiteral("message")).toString());
        } else {
            cb(true, msg.value(QStringLiteral("result")).toObject(), 0, QString());
        }
    }
}

} // namespace zabot::client
