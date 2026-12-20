#include "StoreWriter.h"

#include "Migrator.h"
#include "../i18n/Translator.h"
#include "../secrets/SecretVault.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QUuid>

#include <sqlite3.h>

namespace zabot::store {

namespace {

constexpr int kMaxBatchSize = 64;
constexpr int kBatchCoalesceMs = 5;
constexpr int kMaxPayloadBytes = 65536;

class WriterThread final : public QThread
{
public:
    explicit WriterThread(std::function<void()> fn) : m_fn(std::move(fn)) {}
protected:
    void run() override { m_fn(); }
private:
    std::function<void()> m_fn;
};

} // namespace

StoreWriter::StoreWriter(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<EventRecord>("zabot::store::EventRecord");
}

StoreWriter::~StoreWriter()
{
    close();
}

QString StoreWriter::genesisHash()
{
    return QString(64, QLatin1Char('0'));
}

QString StoreWriter::computeEventHash(const QString &prevHash, qint64 seq, const QString &eventId,
                                      const QString &type, const QString &streamId,
                                      const QString &payloadJson, qint64 recordedAtMs)
{
    QCryptographicHash sha(QCryptographicHash::Sha256);
    const QByteArrayView sep("\n", 1);
    sha.addData(prevHash.toUtf8());
    sha.addData(sep);
    sha.addData(QByteArray::number(seq));
    sha.addData(sep);
    sha.addData(eventId.toUtf8());
    sha.addData(sep);
    sha.addData(type.toUtf8());
    sha.addData(sep);
    sha.addData(streamId.toUtf8());
    sha.addData(sep);
    sha.addData(payloadJson.toUtf8());
    sha.addData(sep);
    sha.addData(QByteArray::number(recordedAtMs));
    return QString::fromLatin1(sha.result().toHex());
}

bool StoreWriter::open(const QString &dbPath, const QString &backupDir, QString *error)
{
    close();
    m_dbPath = dbPath;
    m_backupDir = backupDir;

    {
        QMutexLocker lock(&m_mutex);
        m_stopRequested = false;
        m_running = false;
        m_openOk = false;
        m_openError.clear();
    }

    m_thread = new WriterThread([this]() { runLoop(); });
    m_thread->start();

    QMutexLocker lock(&m_mutex);
    while (!m_running && m_openError.isEmpty() && !m_stopRequested)
        m_doneCond.wait(&m_mutex);

    if (!m_openOk) {
        if (error) *error = m_openError;
        lock.unlock();
        if (m_thread) {
            m_thread->wait();
            delete m_thread;
            m_thread = nullptr;
        }
        return false;
    }
    return true;
}

void StoreWriter::close()
{
    if (!m_thread)
        return;

    {
        QMutexLocker lock(&m_mutex);
        m_stopRequested = true;
        m_cond.wakeAll();
    }
    m_thread->wait();
    delete m_thread;
    m_thread = nullptr;

    QMutexLocker lock(&m_mutex);
    m_running = false;
    m_openOk = false;
}

bool StoreWriter::isOpen() const
{
    QMutexLocker lock(&m_mutex);
    return m_openOk && m_running;
}

void StoreWriter::enqueueEvent(EventInput input)
{
    QMutexLocker lock(&m_mutex);
    if (!m_running)
        return;
    Job job;
    job.kind = JobKind::Event;
    job.event = std::move(input);
    m_queue.append(std::move(job));
    ++m_pendingJobs;
    m_cond.wakeOne();
}

void StoreWriter::enqueueWrite(std::function<bool(Database &, QString *)> op)
{
    QMutexLocker lock(&m_mutex);
    if (!m_running || !op)
        return;
    Job job;
    job.kind = JobKind::Write;
    job.writeOp = std::move(op);
    m_queue.append(std::move(job));
    ++m_pendingJobs;
    m_cond.wakeOne();
}

bool StoreWriter::appendEventSync(EventInput input, EventRecord *outRecord, QString *error)
{
    bool done = false;
    bool ok = false;
    QString err;

    QMutexLocker lock(&m_mutex);
    if (!m_running) {
        if (error) *error = i18n::tr("store.not_open");
        return false;
    }
    Job job;
    job.kind = JobKind::Event;
    job.event = std::move(input);
    job.sync = true;
    job.done = &done;
    job.ok = &ok;
    job.error = &err;
    job.outRecord = outRecord;
    m_queue.append(std::move(job));
    ++m_pendingJobs;
    m_cond.wakeOne();

    while (!done)
        m_doneCond.wait(&m_mutex);
    if (!ok && error)
        *error = err;
    return ok;
}

bool StoreWriter::execWriteSync(std::function<bool(Database &, QString *)> op, QString *error)
{
    if (!op)
        return true;
    bool done = false;
    bool ok = false;
    QString err;

    QMutexLocker lock(&m_mutex);
    if (!m_running) {
        if (error) *error = i18n::tr("store.not_open");
        return false;
    }
    Job job;
    job.kind = JobKind::Write;
    job.writeOp = std::move(op);
    job.sync = true;
    job.done = &done;
    job.ok = &ok;
    job.error = &err;
    m_queue.append(std::move(job));
    ++m_pendingJobs;
    m_cond.wakeOne();

    while (!done)
        m_doneCond.wait(&m_mutex);
    if (!ok && error)
        *error = err;
    return ok;
}

bool StoreWriter::flush(int timeoutMs)
{
    QMutexLocker lock(&m_mutex);
    const qint64 deadline = QDateTime::currentMSecsSinceEpoch() + timeoutMs;
    while (m_pendingJobs > 0 && m_running) {
        const qint64 remain = deadline - QDateTime::currentMSecsSinceEpoch();
        if (remain <= 0)
            return false;
        m_doneCond.wait(&m_mutex, static_cast<unsigned long>(remain));
    }
    return m_pendingJobs == 0;
}

bool StoreWriter::backupTo(const QString &destPath, QString *error)
{
    return execWriteSync([&destPath](Database &db, QString *err) {
        return db.backupTo(destPath, err);
    }, error);
}

bool StoreWriter::checkpointAndOptimize(int *logFrames, int *checkpointed)
{
    return execWriteSync([logFrames, checkpointed](Database &db, QString *) {
        db.optimize();
        return db.checkpointPassive(logFrames, checkpointed);
    });
}

int StoreWriter::importJournalJsonl(const QString &jsonlPath, const QString &streamId,
                                    const QString &defaultType, QString *error)
{
    QFile f(jsonlPath);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = i18n::tr("store.open_fail", { jsonlPath, f.errorString() });
        return -1;
    }

    int imported = 0;
    int lineNo = 0;
    while (!f.atEnd()) {
        const QByteArray raw = f.readLine().trimmed();
        ++lineNo;
        if (raw.isEmpty())
            continue;
        QJsonParseError pe;
        const QJsonDocument doc = QJsonDocument::fromJson(raw, &pe);
        QJsonObject obj;
        if (pe.error == QJsonParseError::NoError && doc.isObject()) {
            obj = doc.object();
        } else {
            obj.insert(QStringLiteral("raw"), QString::fromUtf8(raw));
        }

        const QString seed = jsonlPath + QLatin1Char(':') + QString::number(lineNo) + QLatin1Char(':') + QString::fromUtf8(raw);
        const QString eventId = QStringLiteral("jsonl-") +
                                QString::fromLatin1(QCryptographicHash::hash(seed.toUtf8(), QCryptographicHash::Sha256).toHex().left(24));

        EventInput ev;
        ev.eventId = eventId;
        ev.type = obj.value(QStringLiteral("type")).toString(
            obj.value(QStringLiteral("event")).toString(defaultType));
        ev.streamId = streamId;
        ev.payload = obj;
        ev.recordedAtMs = obj.value(QStringLiteral("ts_ms")).toInteger(
            obj.value(QStringLiteral("recorded_at_ms")).toInteger(0));
        if (ev.recordedAtMs <= 0)
            ev.recordedAtMs = QDateTime::currentMSecsSinceEpoch();

        bool inserted = false;
        const bool ok = execWriteSync([&](Database &db, QString *err) {
            Statement chk(db, "SELECT 1 FROM ev_events WHERE event_id = ?1 LIMIT 1;");
            if (chk.valid()) {
                chk.bindText(1, ev.eventId);
                if (chk.step() == SQLITE_ROW)
                    return true;
            }
            if (!db.beginImmediate(err))
                return false;
            qint64 lastSeq = 0;
            QString tailHash = loadTailHashLocked(db, &lastSeq);
            qint64 nextSeq = lastSeq + 1;
            EventRecord rec;
            if (!appendEventInTx(db, ev, &rec, tailHash, nextSeq, err) || !db.commit(err)) {
                db.rollback();
                return false;
            }
            inserted = true;
            return true;
        }, error);
        if (!ok)
            return -1;
        if (inserted)
            ++imported;
    }
    return imported;
}

QVector<EventRecord> StoreWriter::readEventsSince(qint64 afterSeq, int limit, const QString &streamId) const
{
    QVector<EventRecord> out;
    if (m_dbPath.isEmpty())
        return out;
    Database ro;
    if (!ro.open(m_dbPath, true))
        return out;

    const char *sqlAll =
        "SELECT seq, event_id, type, version, stream_id, stream_version, "
        "COALESCE(correlation_id,''), COALESCE(causation_id,''), payload_json, "
        "recorded_at_ms, COALESCE(prev_hash,''), COALESCE(hash,'') "
        "FROM ev_events WHERE seq > ?1 ORDER BY seq ASC LIMIT ?2;";
    const char *sqlStream =
        "SELECT seq, event_id, type, version, stream_id, stream_version, "
        "COALESCE(correlation_id,''), COALESCE(causation_id,''), payload_json, "
        "recorded_at_ms, COALESCE(prev_hash,''), COALESCE(hash,'') "
        "FROM ev_events WHERE seq > ?1 AND stream_id = ?2 ORDER BY seq ASC LIMIT ?3;";

    Statement st(ro, streamId.isEmpty() ? sqlAll : sqlStream);
    if (!st.valid())
        return out;
    st.bindInt64(1, afterSeq);
    if (streamId.isEmpty()) {
        st.bindInt64(2, limit > 0 ? limit : 500);
    } else {
        st.bindText(2, streamId);
        st.bindInt64(3, limit > 0 ? limit : 500);
    }
    while (st.step() == SQLITE_ROW) {
        EventRecord r;
        r.seq = st.colInt64(0);
        r.eventId = st.colText(1);
        r.type = st.colText(2);
        r.version = int(st.colInt64(3));
        r.streamId = st.colText(4);
        r.streamVersion = int(st.colInt64(5));
        r.correlationId = st.colText(6);
        r.causationId = st.colText(7);
        r.payloadJson = st.colText(8);
        r.recordedAtMs = st.colInt64(9);
        r.prevHash = st.colText(10);
        r.hash = st.colText(11);
        out.append(std::move(r));
    }
    return out;
}

qint64 StoreWriter::latestSeq() const
{
    if (m_dbPath.isEmpty())
        return 0;
    Database ro;
    if (!ro.open(m_dbPath, true))
        return 0;
    Statement st(ro, "SELECT COALESCE(MAX(seq), 0) FROM ev_events;");
    if (st.valid() && st.step() == SQLITE_ROW)
        return st.colInt64(0);
    return 0;
}

void StoreWriter::runLoop()
{
    QString err;
    if (!m_db.open(m_dbPath, false, false, &err)) {
        QMutexLocker lock(&m_mutex);
        m_openError = err;
        m_openOk = false;
        m_stopRequested = true;
        m_doneCond.wakeAll();
        return;
    }
    int applied = 0;
    if (!Migrator::migrate(m_db, m_backupDir, &applied, &err)) {
        m_db.close();
        QMutexLocker lock(&m_mutex);
        m_openError = err;
        m_openOk = false;
        m_stopRequested = true;
        m_doneCond.wakeAll();
        return;
    }

    {
        QMutexLocker lock(&m_mutex);
        m_openOk = true;
        m_running = true;
        m_doneCond.wakeAll();
    }

    while (true) {
        QVector<Job> batch;
        {
            QMutexLocker lock(&m_mutex);
            while (m_queue.isEmpty() && !m_stopRequested)
                m_cond.wait(&m_mutex);
            if (m_queue.isEmpty() && m_stopRequested)
                break;

            // Brief coalesce window to batch rapid bursts within 5 ms (INV-06 / ADR-0007).
            if (m_queue.size() < kMaxBatchSize && !m_stopRequested) {
                bool hasSync = false;
                for (const Job &j : m_queue) {
                    if (j.sync) { hasSync = true; break; }
                }
                if (!hasSync)
                    m_cond.wait(&m_mutex, kBatchCoalesceMs);
            }

            const int take = qMin(m_queue.size(), kMaxBatchSize);
            batch.reserve(take);
            for (int i = 0; i < take; ++i)
                batch.append(std::move(m_queue[i]));
            m_queue.remove(0, take);
        }

        processBatch(batch);

        {
            QMutexLocker lock(&m_mutex);
            m_pendingJobs -= batch.size();
            m_doneCond.wakeAll();
        }
    }

    m_db.checkpointPassive();
    m_db.close();

    QMutexLocker lock(&m_mutex);
    m_running = false;
    m_doneCond.wakeAll();
}

QString StoreWriter::loadTailHashLocked(Database &db, qint64 *lastSeq)
{
    Statement st(db, "SELECT seq, COALESCE(hash, '') FROM ev_events ORDER BY seq DESC LIMIT 1;");
    if (st.valid() && st.step() == SQLITE_ROW) {
        const qint64 seq = st.colInt64(0);
        const QString h = st.colText(1);
        if (lastSeq) *lastSeq = seq;
        if (!h.isEmpty())
            return h;
    }
    Statement anc(db, "SELECT up_to_seq, anchor_hash FROM ev_audit_anchors ORDER BY anchor_id DESC LIMIT 1;");
    if (anc.valid() && anc.step() == SQLITE_ROW) {
        if (lastSeq && *lastSeq < anc.colInt64(0))
            *lastSeq = anc.colInt64(0);
        return anc.colText(1);
    }
    if (lastSeq) *lastSeq = 0;
    return genesisHash();
}

bool StoreWriter::appendEventInTx(Database &db, const EventInput &input, EventRecord *outRecord,
                                  QString &prevHashCache, qint64 &nextSeqCache, QString *error)
{
    // Redact secret values before persisting (INV-09).
    QString payloadStr = QString::fromUtf8(QJsonDocument(input.payload).toJson(QJsonDocument::Compact));
    payloadStr = secrets::Redactor::instance().redact(payloadStr);
    if (payloadStr.toUtf8().size() > kMaxPayloadBytes) {
        // Truncate safely into a compact wrapper object so CHECK(length(payload_json) <= 65536) holds.
        QJsonObject slim;
        slim.insert(QStringLiteral("truncated"), true);
        slim.insert(QStringLiteral("original_bytes"), payloadStr.toUtf8().size());
        slim.insert(QStringLiteral("preview"), payloadStr.left(1024));
        payloadStr = QString::fromUtf8(QJsonDocument(slim).toJson(QJsonDocument::Compact));
    }

    EventRecord rec;
    rec.seq = nextSeqCache++;
    rec.eventId = input.eventId.isEmpty() ? QUuid::createUuid().toString(QUuid::WithoutBraces) : input.eventId;
    rec.type = input.type.isEmpty() ? QStringLiteral("system.event") : input.type;
    rec.version = input.version > 0 ? input.version : 1;
    rec.streamId = input.streamId.isEmpty() ? QStringLiteral("system") : input.streamId;
    rec.streamVersion = input.streamVersion > 0 ? input.streamVersion : 1;
    rec.correlationId = input.correlationId;
    rec.causationId = input.causationId;
    rec.payloadJson = payloadStr;
    rec.recordedAtMs = input.recordedAtMs > 0 ? input.recordedAtMs : QDateTime::currentMSecsSinceEpoch();
    rec.prevHash = prevHashCache;
    rec.hash = computeEventHash(rec.prevHash, rec.seq, rec.eventId, rec.type, rec.streamId,
                                rec.payloadJson, rec.recordedAtMs);

    Statement ins(db,
                  "INSERT INTO ev_events("
                  "  seq, event_id, type, version, stream_id, stream_version, "
                  "  correlation_id, causation_id, payload_json, recorded_at_ms, prev_hash, hash"
                  ") VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12);",
                  error);
    if (!ins.valid())
        return false;
    ins.bindInt64(1, rec.seq);
    ins.bindText(2, rec.eventId);
    ins.bindText(3, rec.type);
    ins.bindInt64(4, rec.version);
    ins.bindText(5, rec.streamId);
    ins.bindInt64(6, rec.streamVersion);
    ins.bindTextOrNull(7, rec.correlationId);
    ins.bindTextOrNull(8, rec.causationId);
    ins.bindText(9, rec.payloadJson);
    ins.bindInt64(10, rec.recordedAtMs);
    ins.bindText(11, rec.prevHash);
    ins.bindText(12, rec.hash);
    if (ins.step() != SQLITE_DONE) {
        if (error) *error = db.lastError();
        return false;
    }

    if (input.projection) {
        if (!input.projection(db, rec, error))
            return false;
    }

    Statement outbox(db,
                     "INSERT INTO ev_outbox(seq, stream_id, type, recorded_at_ms) "
                     "VALUES(?1, ?2, ?3, ?4);",
                     error);
    if (!outbox.valid())
        return false;
    outbox.bindInt64(1, rec.seq);
    outbox.bindText(2, rec.streamId);
    outbox.bindText(3, rec.type);
    outbox.bindInt64(4, rec.recordedAtMs);
    if (outbox.step() != SQLITE_DONE) {
        if (error) *error = db.lastError();
        return false;
    }

    prevHashCache = rec.hash;
    if (outRecord)
        *outRecord = rec;
    return true;
}

bool StoreWriter::processBatch(QVector<Job> &batch)
{
    QVector<EventRecord> committedEvents;
    QVector<QString> errorsToEmit;

    // Group pure-event jobs together in a single transaction for throughput; run arbitrary
    // write ops individually so a failing op never rolls back unrelated events.
    QVector<int> eventIndices;
    eventIndices.reserve(batch.size());
    for (int i = 0; i < batch.size(); ++i) {
        if (batch[i].kind == JobKind::Event)
            eventIndices.append(i);
    }

    if (!eventIndices.isEmpty()) {
        QString txErr;
        bool batchOk = m_db.beginImmediate(&txErr);
        if (batchOk) {
            qint64 lastSeq = 0;
            QString tailHash = loadTailHashLocked(m_db, &lastSeq);
            qint64 nextSeq = lastSeq + 1;
            QVector<EventRecord> staged;
            staged.reserve(eventIndices.size());

            for (int idx : eventIndices) {
                Job &job = batch[idx];
                EventRecord rec;
                QString itemErr;
                if (!appendEventInTx(m_db, job.event, &rec, tailHash, nextSeq, &itemErr)) {
                    batchOk = false;
                    txErr = itemErr;
                    break;
                }
                staged.append(std::move(rec));
            }
            if (batchOk)
                batchOk = m_db.commit(&txErr);
            if (!batchOk) {
                m_db.rollback();
            } else {
                for (int k = 0; k < eventIndices.size(); ++k) {
                    Job &job = batch[eventIndices[k]];
                    if (job.outRecord) *job.outRecord = staged[k];
                    if (job.ok) *job.ok = true;
                    committedEvents.append(std::move(staged[k]));
                }
            }
        }
        if (!batchOk) {
            // Fall back to single-event transactions so valid jobs still succeed.
            for (int idx : eventIndices) {
                Job &job = batch[idx];
                QString err;
                bool ok = m_db.beginImmediate(&err);
                EventRecord rec;
                if (ok) {
                    qint64 lastSeq = 0;
                    QString tailHash = loadTailHashLocked(m_db, &lastSeq);
                    qint64 nextSeq = lastSeq + 1;
                    ok = appendEventInTx(m_db, job.event, &rec, tailHash, nextSeq, &err) && m_db.commit(&err);
                    if (!ok) m_db.rollback();
                }
                if (job.ok) *job.ok = ok;
                if (job.error && !ok) *job.error = err;
                if (ok) {
                    if (job.outRecord) *job.outRecord = rec;
                    committedEvents.append(std::move(rec));
                } else {
                    errorsToEmit.append(err);
                }
            }
        }
    }

    for (Job &job : batch) {
        if (job.kind == JobKind::Write) {
            QString err;
            const bool ok = job.writeOp ? job.writeOp(m_db, &err) : true;
            if (job.ok) *job.ok = ok;
            if (job.error && !ok) *job.error = err;
            if (!ok) errorsToEmit.append(err);
        }
    }

    {
        QMutexLocker lock(&m_mutex);
        for (Job &job : batch) {
            if (job.sync && job.done)
                *job.done = true;
        }
    }

    // Emit signals strictly after commit (INV-06).
    for (const EventRecord &rec : committedEvents)
        emit eventCommitted(rec);
    for (const QString &err : errorsToEmit)
        emit writeFailed(err);

    return errorsToEmit.isEmpty();
}

} // namespace zabot::store
