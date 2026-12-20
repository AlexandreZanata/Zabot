#pragma once

#include "ClientStore.h"
#include "../core/CoreApi.h"

#include <QHash>
#include <QSocketNotifier>
#include <QString>
#include <QTimer>

namespace zabot::client {

// Non-blocking Unix domain socket client for zabotd core-rpc v1 (ADR-0001, ADR-0016, INV-04).
// Uses POSIX AF_UNIX + QSocketNotifier (no Qt6::Network, no waitFor*, no QEventLoop).
// Automatically reconnects with exponential backoff and catches up from ClientStore::lastSeq().
class RemoteCore : public core::CoreApi
{
    Q_OBJECT
public:
    explicit RemoteCore(QObject *parent = nullptr);
    ~RemoteCore() override;

    void setSocketPath(const QString &path) { m_socketPath = path; }
    QString socketPath() const { return m_socketPath; }
    void setAutoReconnect(bool enabled) { m_autoReconnect = enabled; }
    void setPreferredLang(const QString &lang) { m_lang = lang; }

    bool connectToDaemon();
    void disconnectFromDaemon();
    bool isConnected() const { return m_connected; }

    ClientStore &store() { return m_store; }
    const ClientStore &store() const { return m_store; }

    void call(const QString &method, const QJsonObject &params, Callback cb) override;

private:
    void onReadReady();
    void onWriteReady();
    void handleDisconnect();
    void scheduleReconnect();
    void enqueueJson(const QJsonObject &obj);
    void handleMessage(const QJsonObject &msg);
    void performHandshakeAndCatchUp();
    void fetchCatchUpBatch(qint64 afterSeq);

    QString m_socketPath;
    QString m_lang;
    bool m_autoReconnect = true;
    int m_fd = -1;
    bool m_connected = false;
    bool m_connecting = false;
    int m_backoffMs = 200;
    qint64 m_nextId = 1;

    QByteArray m_inBuf;
    QByteArray m_outBuf;
    QSocketNotifier *m_readNotifier = nullptr;
    QSocketNotifier *m_writeNotifier = nullptr;
    QTimer m_reconnectTimer;
    QHash<qint64, Callback> m_pending;
    ClientStore m_store;
};

} // namespace zabot::client
