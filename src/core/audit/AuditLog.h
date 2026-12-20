#pragma once

#include "../store/BlobStore.h"
#include "../store/Database.h"

#include <QString>

namespace zabot::audit {

struct AuditVerifyResult {
    bool ok = false;
    qint64 checkedCount = 0;
    qint64 lastSeq = 0;
    QString lastHash;
    qint64 brokenSeq = -1;
    QString expectedHash;
    QString actualHash;
    QString message;
};

struct PurgeResult {
    bool ok = false;
    int snapshotsDeleted = 0;
    int metricsDeleted = 0;
    int outboxDeleted = 0;
    int eventsDeleted = 0;
    int blobsDeleted = 0;
    qint64 anchorSeq = 0;
    QString error;
};

// Immutable SHA-256 audit log verifier, retention/purge manager, and SIEM/OTLP exporter (ADR-0016).
class AuditLog
{
public:
    static AuditVerifyResult verifyChain(const store::Database &db);
    static PurgeResult purgeOlderThanDays(store::Database &db, store::BlobStore &blobs, int days,
                                          bool purgeEvents = false,
                                          const QString &reason = QStringLiteral("retention"));

    static bool exportJsonl(const store::Database &db, const QString &outPath,
                            qint64 sinceSeq = 0, int *exportedCount = nullptr, QString *error = nullptr);
    static bool exportOtlpJson(const store::Database &db, const QString &outPath,
                               qint64 sinceSeq = 0, int *exportedCount = nullptr, QString *error = nullptr);
    static bool exportJournald(const store::Database &db, int limit = 100,
                               qint64 sinceSeq = 0, int *sentCount = nullptr, QString *error = nullptr);
};

} // namespace zabot::audit
