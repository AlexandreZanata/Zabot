#pragma once

#include "StoreWriter.h"

#include <QString>
#include <QStringList>

namespace zabot::store {

struct ImportReport {
    bool ok = false;
    int topics = 0;
    int messages = 0;
    int runs = 0;
    int blobs = 0;
    int skipped = 0;
    QStringList warnings;
    QString error;
};

// Strictly read-only importer for zabot 0.6.x data directories (INV-12).
// Never writes, creates WAL/SHM files, or modifies the legacy directory.
class LegacyImporter
{
public:
    static bool isLegacyProcessRunning();
    static ImportReport importFrom(const QString &legacyDir, StoreWriter &writer, const QString &destDataDir);
};

} // namespace zabot::store
