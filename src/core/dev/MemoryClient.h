#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QString>

#include <functional>

class QTimer;

namespace zabot::dev {

// The project memory (ADR-0024): one private ai-memory process for the whole core, spoken to over stdio. It has no port,
// no token, no model and no network. Starts with the first request. Lives in the core's thread and never blocks.
class MemoryClient : public QObject
{
    Q_OBJECT
public:
    using Reply = std::function<void(bool ok, const QJsonObject &result, const QString &error)>;

    explicit MemoryClient(const QString &root, QObject *parent = nullptr);
    ~MemoryClient() override;

    static QString version();
    QString program() const;
    bool installed() const { return !program().isEmpty(); }
    QString dataFolder() const { return m_root + QStringLiteral("/data"); }

    // {hits: [{path, title, snippet}]}
    void search(const QString &project, const QString &text, int limit, Reply reply);
    // {path, title, body}
    void read(const QString &project, const QString &path, int maxChars, Reply reply);
    // {pages: [{path, title, …}]}
    void recent(const QString &project, int limit, Reply reply);
    // Writes the page and reads it back; ok only when the text that came back is the one that was sent.
    void write(const QString &project, const QString &path, const QString &body, const QJsonObject &attributes, Reply reply);
    void remove(const QString &project, const QString &path, Reply reply);

    void stop();

    // Downloads the pinned version and checks its SHA-256. Blocks: call it from a worker thread.
    static bool install(const QString &root, QString *error);
    // The same, from a file that is already on the computer.
    static bool installFrom(const QString &root, const QString &archive, QString *error);

private:
    struct Pending {
        Reply reply;
        qint64 deadlineMs = 0;
        bool raw = false;
    };
    void ensureStarted();
    void tool(const QString &name, QJsonObject arguments, const QString &project, Reply reply);
    void send(const QString &method, const QJsonObject &params, Reply reply, bool raw = false);
    void onOutput();
    void failAll(const QString &error);
    void armTimer();

    QString m_root;
    QProcess m_process;
    QByteArray m_buffer;
    QHash<int, Pending> m_pending;
    QList<std::function<void()>> m_waiting;   // until the handshake ends
    int m_nextId = 1;
    bool m_ready = false;
    qint64 m_brokenUntilMs = 0;
    QString m_lastError;
    QTimer *m_timer = nullptr;
};

} // namespace zabot::dev
