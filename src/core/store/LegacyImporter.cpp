#include "LegacyImporter.h"

#include "BlobStore.h"
#include "../i18n/Translator.h"
#include "../secrets/SecretVault.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>

#include <sqlite3.h>
#include <unistd.h>

namespace zabot::store {

namespace {

bool tableExists(const Database &db, const QString &tableName)
{
    Statement st(db, "SELECT 1 FROM sqlite_master WHERE type='table' AND name=?1 LIMIT 1;");
    if (!st.valid())
        return false;
    st.bindText(1, tableName);
    return st.step() == SQLITE_ROW;
}

bool openReadOnlyStrict(Database &db, const QString &dbPath, QString *error)
{
    if (db.open(dbPath, true, false, error)) {
        Statement probe(db, "SELECT name FROM sqlite_master LIMIT 1;");
        if (probe.valid()) {
            const int rc = probe.step();
            if (rc == SQLITE_ROW || rc == SQLITE_DONE)
                return true;
        }
        db.close();
    }
    // Fallback for read-only directories (chmod 0555) where SQLite cannot create -shm for WAL reads.
    const QString uri = QStringLiteral("file:%1?mode=ro&immutable=1").arg(dbPath);
    QString uriErr;
    if (db.open(uri, true, false, &uriErr)) {
        Statement probe(db, "SELECT name FROM sqlite_master LIMIT 1;");
        if (probe.valid()) {
            const int rc = probe.step();
            if (rc == SQLITE_ROW || rc == SQLITE_DONE)
                return true;
        }
        db.close();
    }
    if (error && error->isEmpty())
        *error = uriErr;
    return false;
}

} // namespace

bool LegacyImporter::isLegacyProcessRunning()
{
    QDir proc(QStringLiteral("/proc"));
    const qint64 selfPid = ::getpid();
    const QStringList entries = proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &e : entries) {
        bool ok = false;
        const qint64 pid = e.toLongLong(&ok);
        if (!ok || pid == selfPid)
            continue;
        QFile comm(QStringLiteral("/proc/%1/comm").arg(e));
        if (comm.open(QIODevice::ReadOnly)) {
            const QString name = QString::fromUtf8(comm.readAll()).trimmed();
            if (name == QLatin1String("zabot"))
                return true;
        }
    }
    return false;
}

ImportReport LegacyImporter::importFrom(const QString &legacyDir, StoreWriter &writer, const QString &destDataDir)
{
    ImportReport report;
    const QString cleanLegacy = QDir::cleanPath(legacyDir);
    if (!QDir(cleanLegacy).exists()) {
        report.error = i18n::tr("import.dir_missing", { cleanLegacy });
        return report;
    }

    if (isLegacyProcessRunning())
        report.warnings.append(i18n::tr("import.legacy_running_warning"));

    // Import SQLite tables read-only if zabot.db exists.
    const QString legacyDbPath = cleanLegacy + QStringLiteral("/zabot.db");
    if (QFileInfo::exists(legacyDbPath)) {
        Database src;
        QString openErr;
        if (!openReadOnlyStrict(src, legacyDbPath, &openErr)) {
            report.error = i18n::tr("import.open_ro_fail", { legacyDbPath, openErr });
            return report;
        }

        if (tableExists(src, QStringLiteral("bt_topics"))) {
            Statement sel(src, "SELECT topic_id, bot_id, title, updated_at_ms FROM bt_topics;");
            while (sel.valid() && sel.step() == SQLITE_ROW) {
                const QString id = sel.colText(0);
                const QString botId = sel.colText(1);
                const QString title = secrets::Redactor::instance().redact(sel.colText(2));
                const qint64 ts = sel.colInt64(3);
                bool inserted = false;
                writer.execWriteSync([&](Database &dst, QString *) {
                    Statement ins(dst, "INSERT OR IGNORE INTO bt_topics(topic_id, bot_id, title, updated_at_ms) VALUES(?1,?2,?3,?4);");
                    if (!ins.valid()) return false;
                    ins.bindText(1, id);
                    ins.bindText(2, botId);
                    ins.bindText(3, title);
                    ins.bindInt64(4, ts);
                    if (ins.step() != SQLITE_DONE) return false;
                    inserted = sqlite3_changes(dst.raw()) > 0;
                    return true;
                });
                if (inserted) ++report.topics; else ++report.skipped;
            }
        }

        if (tableExists(src, QStringLiteral("bt_chat"))) {
            Statement sel(src, "SELECT message_id, topic_id, role, text, created_at_ms FROM bt_chat;");
            while (sel.valid() && sel.step() == SQLITE_ROW) {
                const QString id = sel.colText(0);
                const QString topicId = sel.colText(1);
                const QString role = sel.colText(2);
                const QString text = secrets::Redactor::instance().redact(sel.colText(3));
                const qint64 ts = sel.colInt64(4);
                bool inserted = false;
                writer.execWriteSync([&](Database &dst, QString *) {
                    Statement ins(dst, "INSERT OR IGNORE INTO bt_chat(message_id, topic_id, role, text, created_at_ms) VALUES(?1,?2,?3,?4,?5);");
                    if (!ins.valid()) return false;
                    ins.bindText(1, id);
                    ins.bindText(2, topicId);
                    ins.bindText(3, role);
                    ins.bindText(4, text);
                    ins.bindInt64(5, ts);
                    if (ins.step() != SQLITE_DONE) return false;
                    inserted = sqlite3_changes(dst.raw()) > 0;
                    return true;
                });
                if (inserted) ++report.messages; else ++report.skipped;
            }
        }

        if (tableExists(src, QStringLiteral("bt_runs"))) {
            Statement sel(src, "SELECT bot_run_id, bot_id, COALESCE(routine_id,''), outcome, recorded_at_ms FROM bt_runs;");
            while (sel.valid() && sel.step() == SQLITE_ROW) {
                const QString id = sel.colText(0);
                const QString botId = sel.colText(1);
                const QString routineId = sel.colText(2);
                const QString outcome = secrets::Redactor::instance().redact(sel.colText(3));
                const qint64 ts = sel.colInt64(4);
                bool inserted = false;
                writer.execWriteSync([&](Database &dst, QString *) {
                    Statement ins(dst, "INSERT OR IGNORE INTO bt_runs(bot_run_id, bot_id, routine_id, outcome, recorded_at_ms) VALUES(?1,?2,?3,?4,?5);");
                    if (!ins.valid()) return false;
                    ins.bindText(1, id);
                    ins.bindText(2, botId);
                    ins.bindTextOrNull(3, routineId);
                    ins.bindText(4, outcome);
                    ins.bindInt64(5, ts);
                    if (ins.step() != SQLITE_DONE) return false;
                    inserted = sqlite3_changes(dst.raw()) > 0;
                    return true;
                });
                if (inserted) ++report.runs; else ++report.skipped;
            }
        }
    }

    // Copy flat blobs/<sha256> into fan-out BlobStore without touching source files.
    const QString legacyBlobsDir = cleanLegacy + QStringLiteral("/blobs");
    if (QDir(legacyBlobsDir).exists()) {
        BlobStore blobs(destDataDir);
        QDirIterator it(legacyBlobsDir, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString srcFile = it.next();
            QFile f(srcFile);
            if (!f.open(QIODevice::ReadOnly))
                continue;
            const QByteArray data = f.readAll();
            f.close();
            QString sha;
            writer.execWriteSync([&](Database &dst, QString *) {
                sha = blobs.put(data, &dst, QStringLiteral("legacy_import"), QFileInfo(srcFile).fileName());
                return !sha.isEmpty();
            });
            if (!sha.isEmpty())
                ++report.blobs;
        }
    }

    EventInput ev;
    ev.type = QStringLiteral("store.legacy_imported");
    ev.streamId = QStringLiteral("system");
    QJsonObject p;
    p.insert(QStringLiteral("topics"), report.topics);
    p.insert(QStringLiteral("messages"), report.messages);
    p.insert(QStringLiteral("runs"), report.runs);
    p.insert(QStringLiteral("blobs"), report.blobs);
    p.insert(QStringLiteral("skipped"), report.skipped);
    ev.payload = p;
    writer.appendEventSync(ev);

    report.ok = true;
    return report;
}

} // namespace zabot::store
