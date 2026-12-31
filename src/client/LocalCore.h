#pragma once

#include "../core/CoreApi.h"

#include <QHash>
#include <QList>
#include <QPointer>
#include <QString>
#include <QThread>

namespace zabot::client {

class RemoteCore;

// The core for a program that is not `zabotd` (ADR-0022, item 2): runs it in a thread of its own, or, when another
// program already holds the data folder, talks to that one. Calls made before it is ready wait in line, and every answer
// comes back in the caller's thread, so the UI never waits (INV-04).
class LocalCore : public core::CoreApi
{
    Q_OBJECT
public:
    explicit LocalCore(QObject *parent = nullptr);
    ~LocalCore() override;

    void start(const QString &dataDir);
    // Ends the agents and closes the database. Waits a few seconds at most: only for the end of the program.
    void stop();
    void call(const QString &method, const QJsonObject &params, Callback cb) override;

    bool isReady() const { return m_ready; }
    QString error() const { return m_error; }

    static QString socketFor(const QString &dataDir) { return dataDir + QStringLiteral("/core.sock"); }

signals:
    void ready();
    void failed(const QString &error);

private:
    struct Waiting {
        QString method;
        QJsonObject params;
        Callback cb;
    };
    void opened(const QString &error, bool busy);
    void answer(int id, bool ok, const QJsonObject &result, int code, const QString &error);
    void flush();

    QString m_dataDir;
    QThread m_thread;
    QObject *m_host = nullptr;               // lives in m_thread and owns the core
    QPointer<core::CoreApi> m_core;          // the one in m_thread
    RemoteCore *m_remote = nullptr;
    bool m_ready = false;
    QString m_error;
    int m_nextId = 1;
    QHash<int, Callback> m_calls;
    QList<Waiting> m_line;
};

} // namespace zabot::client
