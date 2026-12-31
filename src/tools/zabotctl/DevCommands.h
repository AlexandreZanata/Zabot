#pragma once

#include <QStringList>

namespace zabot::ctl {

// `gh` of an agent: hands the command to the core over the hub socket (ADR-0025, item 3).
int runGhBridge(const QStringList &args);
// Opens the private keyring of an account space and replaces this process with the program (ADR-0026).
int runKeyringExec(QStringList args);
// project, session, team, space, memory, disk and dev (ADR-0022 to ADR-0026).
int runDevCommand(const QString &group, QStringList args);

} // namespace zabot::ctl
