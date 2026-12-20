#include "AuditLog.h"

#include "../i18n/Translator.h"
#include "../secrets/SecretVault.h"
#include "../store/StoreWriter.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <sqlite3.h>

#ifdef ZABOT_HAVE_SYSTEMD
#include <systemd/sd-journal.h>
#endif

namespace zabot::audit {

AuditVerifyResult AuditLog::verifyChain(const store::Database &db)
{
    AuditVerifyResult res;
    if (!db.isOpen()) {
        res.message = i18n::tr("store.not_open");
        return res;
    }

    QString expectedPrev = store::StoreWriter::genesisHash();
    qint64 anchoredUpToSeq = 0;

    // If historical events were purged under an explicit retention anchor, resume verification there.
    store::Statement anc(db, "SELECT up_to_seq, anchor_hash FROM ev_audit_anchors ORDER BY up_to_seq DESC LIMIT 1;");
    bool hasAnchor = false;
    QString anchorHash;
    if (anc.valid() && anc.step() == SQLITE_ROW) {
        hasAnchor = true;
        anchoredUpToSeq = anc.colInt64(0);
        anchorHash = anc.colText(1);
    }

    store::Statement st(db,
                        "SELECT seq, event_id, type, stream_id, payload_json, recorded_at_ms, "
                        "COALESCE(prev_hash, ''), COALESCE(hash, '') "
                        "FROM ev_events ORDER BY seq ASC;");
    if (!st.valid()) {
        res.message = db.lastError();
        return res;
    }

    bool firstRow = true;
    while (st.step() == SQLITE_ROW) {
        const qint64 seq = st.colInt64(0);
        const QString eventId = st.colText(1);
        const QString type = st.colText(2);
        const QString streamId = st.colText(3);
        const QString payloadJson = st.colText(4);
        const qint64 recordedAtMs = st.colInt64(5);
        const QString prevHash = st.colText(6);
        const QString actualHash = st.colText(7);

        if (firstRow && hasAnchor && seq > anchoredUpToSeq) {
            expectedPrev = anchorHash;
        }
        firstRow = false;

        if (prevHash != expectedPrev) {
            res.ok = false;
            res.brokenSeq = seq;
            res.expectedHash = expectedPrev;
            res.actualHash = prevHash;
            res.message = i18n::tr("audit.chain_broken", { QString::number(seq), expectedPrev.left(12), prevHash.left(12) });
            return res;
        }

        const QString computed = store::StoreWriter::computeEventHash(
            prevHash, seq, eventId, type, streamId, payloadJson, recordedAtMs);
        if (actualHash != computed) {
            res.ok = false;
            res.brokenSeq = seq;
            res.expectedHash = computed;
            res.actualHash = actualHash;
            res.message = i18n::tr("audit.chain_broken", { QString::number(seq), computed.left(12), actualHash.left(12) });
            return res;
        }

        expectedPrev = actualHash;
        res.lastSeq = seq;
        res.lastHash = actualHash;
        ++res.checkedCount;
    }

    res.ok = true;
    res.message = i18n::tr("audit.chain_ok", { QString::number(res.checkedCount), res.lastHash.left(16) });
    return res;
}

PurgeResult AuditLog::purgeOlderThanDays(store::Database &db, store::BlobStore &blobs, int days,
                                         bool purgeEvents, const QString &reason)
{
    PurgeResult res;
    if (days <= 0) {
        res.error = i18n::tr("audit.invalid_days");
        return res;
    }
    if (!db.beginImmediate(&res.error))
        return res;

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const qint64 cutoffMs = nowMs - (qint64(days) * 86400LL * 1000LL);

    auto runDelete = [&](const char *sql, int *outCount) -> bool {
        store::Statement st(db, sql, &res.error);
        if (!st.valid()) return false;
        st.bindInt64(1, cutoffMs);
        if (st.step() != SQLITE_DONE) {
            res.error = db.lastError();
            return false;
        }
        *outCount = sqlite3_changes(db.raw());
        return true;
    };

    if (!runDelete("DELETE FROM ex_snapshots WHERE recorded_at_ms < ?1;", &res.snapshotsDeleted) ||
        !runDelete("DELETE FROM te_turn_metrics WHERE recorded_at_ms < ?1;", &res.metricsDeleted) ||
        !runDelete("DELETE FROM ev_outbox WHERE recorded_at_ms < ?1;", &res.outboxDeleted)) {
        db.rollback();
        return res;
    }

    if (purgeEvents) {
        store::Statement anchorSel(db, "SELECT seq, COALESCE(hash, '') FROM ev_events WHERE recorded_at_ms < ?1 ORDER BY seq DESC LIMIT 1;");
        if (anchorSel.valid()) {
            anchorSel.bindInt64(1, cutoffMs);
            if (anchorSel.step() == SQLITE_ROW) {
                const qint64 upToSeq = anchorSel.colInt64(0);
                const QString hash = anchorSel.colText(1);
                store::Statement ins(db,
                                     "INSERT INTO ev_audit_anchors(up_to_seq, anchor_hash, reason, created_at_ms) "
                                     "VALUES(?1, ?2, ?3, ?4);",
                                     &res.error);
                if (!ins.valid()) {
                    db.rollback();
                    return res;
                }
                ins.bindInt64(1, upToSeq);
                ins.bindText(2, hash);
                ins.bindText(3, reason);
                ins.bindInt64(4, nowMs);
                if (ins.step() != SQLITE_DONE) {
                    res.error = db.lastError();
                    db.rollback();
                    return res;
                }
                res.anchorSeq = upToSeq;
            }
        }
        if (!runDelete("DELETE FROM ev_events WHERE recorded_at_ms < ?1;", &res.eventsDeleted)) {
            db.rollback();
            return res;
        }
    }

    if (!db.commit(&res.error)) {
        db.rollback();
        return res;
    }

    res.blobsDeleted = blobs.garbageCollect(db, cutoffMs);
    res.ok = true;
    return res;
}

bool AuditLog::exportJsonl(const store::Database &db, const QString &outPath,
                           qint64 sinceSeq, int *exportedCount, QString *error)
{
    QDir().mkpath(QFileInfo(outPath).absolutePath());
    QFile f(outPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error) *error = f.errorString();
        return false;
    }

    store::Statement st(db,
                        "SELECT seq, event_id, type, stream_id, payload_json, recorded_at_ms, "
                        "COALESCE(prev_hash,''), COALESCE(hash,'') "
                        "FROM ev_events WHERE seq > ?1 ORDER BY seq ASC;",
                        error);
    if (!st.valid())
        return false;
    st.bindInt64(1, sinceSeq);

    int count = 0;
    while (st.step() == SQLITE_ROW) {
        QJsonObject obj;
        obj.insert(QStringLiteral("seq"), st.colInt64(0));
        obj.insert(QStringLiteral("event_id"), st.colText(1));
        obj.insert(QStringLiteral("type"), st.colText(2));
        obj.insert(QStringLiteral("stream_id"), st.colText(3));
        const QString redactedPayload = secrets::Redactor::instance().redact(st.colText(4));
        const QJsonDocument pd = QJsonDocument::fromJson(redactedPayload.toUtf8());
        obj.insert(QStringLiteral("payload"), pd.isObject() ? pd.object() : QJsonValue(redactedPayload));
        obj.insert(QStringLiteral("recorded_at_ms"), st.colInt64(5));
        obj.insert(QStringLiteral("prev_hash"), st.colText(6));
        obj.insert(QStringLiteral("hash"), st.colText(7));
        f.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
        f.write("\n", 1);
        ++count;
    }
    f.close();
    if (exportedCount) *exportedCount = count;
    return true;
}

bool AuditLog::exportOtlpJson(const store::Database &db, const QString &outPath,
                              qint64 sinceSeq, int *exportedCount, QString *error)
{
    QDir().mkpath(QFileInfo(outPath).absolutePath());
    QFile f(outPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error) *error = f.errorString();
        return false;
    }

    store::Statement st(db,
                        "SELECT seq, event_id, type, stream_id, payload_json, recorded_at_ms, COALESCE(hash,'') "
                        "FROM ev_events WHERE seq > ?1 ORDER BY seq ASC;",
                        error);
    if (!st.valid())
        return false;
    st.bindInt64(1, sinceSeq);

    QJsonArray logRecords;
    int count = 0;
    while (st.step() == SQLITE_ROW) {
        const qint64 seq = st.colInt64(0);
        const QString eventId = st.colText(1);
        const QString type = st.colText(2);
        const QString streamId = st.colText(3);
        const QString payload = secrets::Redactor::instance().redact(st.colText(4));
        const qint64 tsNs = st.colInt64(5) * 1000000LL;
        const QString hash = st.colText(6);

        QJsonArray attrs;
        auto addAttr = [&](const QString &k, const QString &v) {
            QJsonObject val;
            val.insert(QStringLiteral("stringValue"), v);
            QJsonObject a;
            a.insert(QStringLiteral("key"), k);
            a.insert(QStringLiteral("value"), val);
            attrs.append(a);
        };
        addAttr(QStringLiteral("zabot.seq"), QString::number(seq));
        addAttr(QStringLiteral("zabot.event_id"), eventId);
        addAttr(QStringLiteral("zabot.type"), type);
        addAttr(QStringLiteral("zabot.stream_id"), streamId);
        addAttr(QStringLiteral("zabot.hash"), hash);

        QJsonObject body;
        body.insert(QStringLiteral("stringValue"), payload);
        QJsonObject rec;
        rec.insert(QStringLiteral("timeUnixNano"), QString::number(tsNs));
        rec.insert(QStringLiteral("severityText"), QStringLiteral("INFO"));
        rec.insert(QStringLiteral("body"), body);
        rec.insert(QStringLiteral("attributes"), attrs);
        logRecords.append(rec);
        ++count;
    }

    QJsonObject scope;
    scope.insert(QStringLiteral("name"), QStringLiteral("zabot.audit"));
    QJsonObject scopeLog;
    scopeLog.insert(QStringLiteral("scope"), scope);
    scopeLog.insert(QStringLiteral("logRecords"), logRecords);

    QJsonObject svcVal;
    svcVal.insert(QStringLiteral("stringValue"), QStringLiteral("zabotd"));
    QJsonObject svcAttr;
    svcAttr.insert(QStringLiteral("key"), QStringLiteral("service.name"));
    svcAttr.insert(QStringLiteral("value"), svcVal);
    QJsonObject resource;
    resource.insert(QStringLiteral("attributes"), QJsonArray{ svcAttr });

    QJsonObject resLog;
    resLog.insert(QStringLiteral("resource"), resource);
    resLog.insert(QStringLiteral("scopeLogs"), QJsonArray{ scopeLog });

    QJsonObject root;
    root.insert(QStringLiteral("resourceLogs"), QJsonArray{ resLog });
    f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    f.close();
    if (exportedCount) *exportedCount = count;
    return true;
}

bool AuditLog::exportJournald(const store::Database &db, int limit,
                              qint64 sinceSeq, int *sentCount, QString *error)
{
#ifndef ZABOT_HAVE_SYSTEMD
    Q_UNUSED(db);
    Q_UNUSED(limit);
    Q_UNUSED(sinceSeq);
    if (sentCount) *sentCount = 0;
    if (error) *error = i18n::tr("audit.journald_unavailable");
    return false;
#else
    store::Statement st(db,
                        "SELECT seq, event_id, type, stream_id, payload_json, COALESCE(hash,'') "
                        "FROM ev_events WHERE seq > ?1 ORDER BY seq ASC LIMIT ?2;",
                        error);
    if (!st.valid())
        return false;
    st.bindInt64(1, sinceSeq);
    st.bindInt64(2, limit > 0 ? limit : 100);

    int sent = 0;
    while (st.step() == SQLITE_ROW) {
        const QByteArray msg = QStringLiteral("MESSAGE=%1 [%2] seq=%3")
                                   .arg(st.colText(2), st.colText(3), QString::number(st.colInt64(0)))
                                   .toUtf8();
        const QByteArray eid = QByteArray("ZABOT_EVENT_ID=") + st.colText(1).toUtf8();
        const QByteArray etype = QByteArray("ZABOT_TYPE=") + st.colText(2).toUtf8();
        const QByteArray hash = QByteArray("ZABOT_HASH=") + st.colText(5).toUtf8();
        const QByteArray payload = QByteArray("ZABOT_PAYLOAD=") +
                                   secrets::Redactor::instance().redact(st.colText(4)).toUtf8();
        const int rc = sd_journal_send("%s", msg.constData(),
                                       "%s", eid.constData(),
                                       "%s", etype.constData(),
                                       "%s", hash.constData(),
                                       "%s", payload.constData(),
                                       nullptr);
        if (rc == 0)
            ++sent;
    }
    if (sentCount) *sentCount = sent;
    return true;
#endif
}

} // namespace zabot::audit
