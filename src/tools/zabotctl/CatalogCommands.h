#pragma once

#include <QStringList>

namespace zabot::ctl {

// Benchmark catalog ingestion and Auto model routing CLI commands (ADR-0017).
int runCatalogCommand(QStringList args);
int runAutoCommand(QStringList args);

} // namespace zabot::ctl
