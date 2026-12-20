#pragma once

#include "Database.h"

#include <QString>

namespace zabot::store {

// Per-module expand/contract SQLite migrator with automatic pre-migration online backup (INV-11).
class Migrator
{
public:
    static bool migrate(Database &db, const QString &backupDir, int *appliedCount = nullptr, QString *error = nullptr);
    static int moduleVersion(const Database &db, const QString &module);
};

} // namespace zabot::store
