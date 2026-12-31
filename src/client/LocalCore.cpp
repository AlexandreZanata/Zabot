#include "LocalCore.h"

#include "../core/InProcessCore.h"
#include "../daemon/RpcServer.h"
#include "RemoteCore.h"

#include <QDir>
#include <QFileInfo>

namespace zabot::client {

LocalCore::LocalCore(QObject *parent) : CoreApi(parent)
{
    m_thread.setObjectName(QStringLiteral("zabot-core"));
}

LocalCore::~LocalCore()
{
    stop();
}

void LocalCore::start(const QString &dataDir)
{
    if (m_host || m_remote)
        return;
    m_dataDir = QDir::cleanPath(dataDir);
    m_host = new QObject;
    m_host->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_host, &QObject::deleteLater);
    m_thread.start();
    QMetaObject::invokeMethod(m_host, [this, host = m_host, dir = m_dataDir]() {
        QDir().mkpath(dir);
        QFile::setPermissions(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        auto *core = new core::InProcessCore(host);
        // The server takes the lock of the folder before the database opens: one core per folder (INV-05). It also lets
        // `zabotctl` talk to this program.
        auto *server = new daemon::RpcServer(core, host);
        QString error;
        const bool locked = server->start(socketFor(dir), dir + QStringLiteral("/core.lock"), &error);
        const bool ok = locked && core->init(dir, QString(), QStringLiteral("/etc/zabot-orq/policy.d"), &error);
        if (ok) {
            connect(core, &CoreApi::eventReceived, this, &CoreApi::eventReceived, Qt::QueuedConnection);
        } else {
            delete server;
            delete core;
            core = nullptr;
        }
        QMetaObject::invokeMethod(this, [this, core, ok, locked, error]() {
            m_core = core;
            opened(ok ? QString() : error, !locked);
        }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
}

void LocalCore::opened(const QString &error, bool busy)
{
    if (error.isEmpty()) {
        m_ready = true;
        flush();
        emit ready();
        emit connectionStateChanged(true);
        return;
    }
    if (!busy) {
        m_error = error;
        flush();
        emit failed(error);
        return;
    }
    // Another program has this folder: `zabotd`, or a second window.
    m_remote = new RemoteCore(this);
    const QString own = socketFor(m_dataDir);
    m_remote->setSocketPath(QFileInfo::exists(own) ? own : daemon::RpcServer::defaultSocketPath());
    connect(m_remote, &CoreApi::eventReceived, this, &CoreApi::eventReceived);
    connect(m_remote, &CoreApi::connectionStateChanged, this, [this](bool on) {
        m_ready = on;
        if (on) {
            flush();
            emit ready();
        }
        emit connectionStateChanged(on);
    });
    m_remote->connectToDaemon();
}

void LocalCore::flush()
{
    const QList<Waiting> line = std::exchange(m_line, {});
    for (const Waiting &w : line)
        call(w.method, w.params, w.cb);
}

void LocalCore::call(const QString &method, const QJsonObject &params, Callback cb)
{
    if (!m_error.isEmpty()) {
        if (cb)
            cb(false, {}, -32000, m_error);
        return;
    }
    if (!m_ready) {
        m_line.append({ method, params, std::move(cb) });
        return;
    }
    if (m_remote) {
        m_remote->call(method, params, std::move(cb));
        return;
    }
    // The callback stays here; only its number goes to the other thread.
    const int id = m_nextId++;
    m_calls.insert(id, std::move(cb));
    QMetaObject::invokeMethod(m_host, [this, core = m_core, method, params, id]() {
        if (!core)
            return;
        core->call(method, params, [this, id](bool ok, const QJsonObject &result, int code, const QString &error) {
            QMetaObject::invokeMethod(this, [=]() { answer(id, ok, result, code, error); }, Qt::QueuedConnection);
        });
    }, Qt::QueuedConnection);
}

void LocalCore::answer(int id, bool ok, const QJsonObject &result, int code, const QString &error)
{
    const Callback cb = m_calls.take(id);
    if (cb)
        cb(ok, result, code, error);
}

void LocalCore::stop()
{
    m_ready = false;
    m_error = QStringLiteral("O Zabot está sendo fechado.");
    if (m_remote)
        m_remote->disconnectFromDaemon();
    if (!m_thread.isRunning())
        return;
    m_thread.quit(); // the host is deleted in the thread: core, agents and database with it
    m_thread.wait(15000);
    m_host = nullptr;
}

} // namespace zabot::client
