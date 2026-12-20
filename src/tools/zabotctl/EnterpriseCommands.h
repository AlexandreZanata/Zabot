#pragma once

#include <QStringList>

namespace zabot::ctl {

// Enterprise CLI subcommands: daemon, audit, backup, restore, import-legacy, policy, secret, sandbox-test (ADR-0016).
int runDaemonCommand(QStringList args);
int runAuditCommand(QStringList args);
int runBackupCommand(QStringList args);
int runRestoreCommand(QStringList args);
int runImportLegacyCommand(QStringList args);
int runPolicyCommand(QStringList args);
int runSecretCommand(QStringList args);
int runSandboxTestCommand(QStringList args);

} // namespace zabot::ctl
