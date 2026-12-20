#include "BlobStore.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSet>

#include <sqlite3.h>

namespace zabot::store {

BlobStore::BlobStore(const QString &dataDir)
    : m_blobsDir(dataDir + QStringLiteral("/blobs"))
{
    QDir().mkpath(m_blobsDir);
}

QString BlobStore::blobPath(const QString &sha256) const
{
    if (sha256.size() < 4)
        return QString();
    return m_blobsDir + QLatin1Char('/') + sha256.left(2) + QLatin1Char('/')
            + sha256.mid(2, 2) + QLatin1Char('/') + sha256;
}

QString BlobStore::put(const QByteArray &data, Database *db, const QString &ownerKind, const QString &ownerId)
{
    const QString sha = QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
    const QString path = blobPath(sha);
    QDir().mkpath(QFileInfo(path).absolutePath());
    if (!QFileInfo::exists(path)) {
        QSaveFile f(path);
        if (f.open(QIODevice::WriteOnly)) {
            f.write(data);
            f.commit();
        }
    }
    if (db && db->isOpen() && !db->isReadOnly()) {
        Statement s1(*db, "INSERT OR IGNORE INTO ev_blobs(sha256, size_bytes, encoding, created_at_ms) VALUES(?1, ?2, 'raw', ?3);");
        if (s1.valid()) {
            s1.bindText(1, sha);
            s1.bindInt64(2, data.size());
            s1.bindInt64(3, QDateTime::currentMSecsSinceEpoch());
            s1.step();
        }
        if (!ownerKind.isEmpty() && !ownerId.isEmpty()) {
            Statement s2(*db, "INSERT OR IGNORE INTO ev_blob_refs(sha256, owner_kind, owner_id) VALUES(?1, ?2, ?3);");
            if (s2.valid()) {
                s2.bindText(1, sha);
                s2.bindText(2, ownerKind);
                s2.bindText(3, ownerId);
                s2.step();
            }
        }
    }
    return sha;
}

QByteArray BlobStore::get(const QString &sha256, int maxBytes, bool *truncated) const
{
    QFile f(blobPath(sha256));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QByteArray all = f.readAll();
    if (maxBytes > 0 && all.size() > maxBytes) {
        if (truncated) *truncated = true;
        return all.left(maxBytes);
    }
    if (truncated) *truncated = false;
    return all;
}

bool BlobStore::exists(const QString &sha256) const
{
    const QString p = blobPath(sha256);
    return !p.isEmpty() && QFileInfo::exists(p);
}

int BlobStore::garbageCollect(Database &db, qint64 olderThanMs) const
{
    QStringList orphanHashes;
    const char *sql = olderThanMs > 0
            ? "SELECT sha256 FROM ev_blobs WHERE created_at_ms < ?1 AND sha256 NOT IN (SELECT DISTINCT sha256 FROM ev_blob_refs);"
            : "SELECT sha256 FROM ev_blobs WHERE sha256 NOT IN (SELECT DISTINCT sha256 FROM ev_blob_refs);";
    Statement st(db, sql);
    if (!st.valid())
        return 0;
    if (olderThanMs > 0)
        st.bindInt64(1, olderThanMs);
    while (st.step() == SQLITE_ROW)
        orphanHashes << st.colText(0);

    int removed = 0;
    for (const QString &sha : orphanHashes) {
        const QString p = blobPath(sha);
        if (!p.isEmpty() && QFileInfo::exists(p))
            QFile::remove(p);
        Statement del(db, "DELETE FROM ev_blobs WHERE sha256 = ?1;");
        if (del.valid()) {
            del.bindText(1, sha);
            if (del.step() == SQLITE_DONE)
                ++removed;
        }
    }
    return removed;
}

} // namespace zabot::store
