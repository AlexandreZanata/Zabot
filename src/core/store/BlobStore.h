#pragma once

#include "Database.h"

#include <QByteArray>
#include <QString>

namespace zabot::store {

// Content-addressed blob storage with ab/cd/<sha256> fan-out and mark-and-sweep GC (ADR-0007).
class BlobStore
{
public:
    explicit BlobStore(const QString &dataDir);

    QString blobPath(const QString &sha256) const;
    QString put(const QByteArray &data, Database *db = nullptr,
                const QString &ownerKind = QString(), const QString &ownerId = QString());
    QByteArray get(const QString &sha256, int maxBytes = 0, bool *truncated = nullptr) const;
    bool exists(const QString &sha256) const;

    // Removes unreferenced blobs (not present in ev_blob_refs) and returns the number purged.
    int garbageCollect(Database &db, qint64 olderThanMs = 0) const;

private:
    QString m_blobsDir;
};

} // namespace zabot::store
