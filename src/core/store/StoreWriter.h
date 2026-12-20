#pragma once

#include "Database.h"

#include <QJsonObject>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QThread>
#include <QVector>
#include <QWaitCondition>

#include <functional>

namespace zabot::store {

struct EventRecord {
    qint64 seq = 0;
    QString eventId;
    QString type;
    int version = 1;
    QString streamId;
    int streamVersion = 1;
    QString correlationId;
    QString causationId;
    QString payloadJson;
    qint64 recordedAtMs = 0;
    QString prevHash;
    QString hash;
};

struct EventInput {
    QString eventId;       // Optional; generated UUID if empty.
    QString type;
    int version = 1;
    QString streamId;
    int streamVersion = 1;
    QString correlationId;
    QString causationId;
    QJsonObject payload;
    qint64 recordedAtMs = 0; // Optional; currentMSecsSinceEpoch if 0.
    // Optional projection executed inside the exact same transaction (INV-06).
    std::function<bool(Database &, const EventRecord &, QString *)> projection;
};

// Single-writer SQLite engine running on a dedicated QThread (INV-04, INV-05, INV-06).
// Batches writes (<= 5 ms or 64 operations), redacts secrets before storage (INV-09),
// maintains the SHA-256 hash chain on ev_events, inserts into ev_outbox in the same
// transaction, and emits eventCommitted() strictly after commit.
class StoreWriter : public QObject
{
    Q_OBJECT
public:
    explicit StoreWriter(QObject *parent = nullptr);
    ~StoreWriter() override;

    StoreWriter(const StoreWriter &) = delete;
    StoreWriter &operator=(const StoreWriter &) = delete;

    bool open(const QString &dbPath, const QString &backupDir, QString *error = nullptr);
    void close();
    bool isOpen() const;
    QString dbPath() const { return m_dbPath; }

    // Async non-blocking write queue API (safe from UI / RPC threads).
    void enqueueEvent(EventInput input);
    void enqueueWrite(std::function<bool(Database &, QString *)> op);

    // Synchronous helpers for CLI, daemon shutdown, and unit tests.
    bool appendEventSync(EventInput input, EventRecord *outRecord = nullptr, QString *error = nullptr);
    bool execWriteSync(std::function<bool(Database &, QString *)> op, QString *error = nullptr);
    bool flush(int timeoutMs = 5000);

    bool backupTo(const QString &destPath, QString *error = nullptr);
    bool checkpointAndOptimize(int *logFrames = nullptr, int *checkpointed = nullptr);

    // Imports an existing JSONL goal/orchestrator journal into ev_events idempotently.
    int importJournalJsonl(const QString &jsonlPath, const QString &streamId,
                           const QString &defaultType = QStringLiteral("goals.legacy_event"),
                           QString *error = nullptr);

    // Canonical SHA-256 chain computation shared with AuditLog::verifyChain().
    static QString genesisHash();
    static QString computeEventHash(const QString &prevHash, qint64 seq, const QString &eventId,
                                    const QString &type, const QString &streamId,
                                    const QString &payloadJson, qint64 recordedAtMs);

    // Read helpers (open short-lived SQLITE_OPEN_READONLY handle so WAL readers never block writer).
    QVector<EventRecord> readEventsSince(qint64 afterSeq, int limit = 500, const QString &streamId = QString()) const;
    qint64 latestSeq() const;

signals:
    void eventCommitted(const zabot::store::EventRecord &record);
    void writeFailed(const QString &error);

private:
    enum class JobKind { Event, Write };
    struct Job {
        JobKind kind = JobKind::Event;
        EventInput event;
        std::function<bool(Database &, QString *)> writeOp;
        bool sync = false;
        bool *done = nullptr;
        bool *ok = nullptr;
        QString *error = nullptr;
        EventRecord *outRecord = nullptr;
    };

    void runLoop();
    bool processBatch(QVector<Job> &batch);
    bool appendEventInTx(Database &db, const EventInput &input, EventRecord *outRecord,
                         QString &prevHashCache, qint64 &nextSeqCache, QString *error);
    QString loadTailHashLocked(Database &db, qint64 *lastSeq = nullptr);

    QString m_dbPath;
    QString m_backupDir;
    Database m_db;

    mutable QMutex m_mutex;
    QWaitCondition m_cond;
    QWaitCondition m_doneCond;
    QVector<Job> m_queue;
    bool m_running = false;
    bool m_stopRequested = false;
    bool m_openOk = false;
    QString m_openError;
    qint64 m_pendingJobs = 0;

    QThread *m_thread = nullptr;
};

} // namespace zabot::store

Q_DECLARE_METATYPE(zabot::store::EventRecord)
