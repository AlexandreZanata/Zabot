#pragma once

#include <QStringList>

namespace zabot::ctl {

// Enterprise CLI subcommands: daemon, audit, backup, restore, import-legacy, policy, secret, sandbox-test, scm (ADR-0016, ADR-0020).
int runDaemonCommand(QStringList args);
int runAuditCommand(QStringList args);
int runBackupCommand(QStringList args);
int runRestoreCommand(QStringList args);
int runImportLegacyCommand(QStringList args);
int runPolicyCommand(QStringList args);
int runSecretCommand(QStringList args);
int runSandboxTestCommand(QStringList args);
int runScmCommand(QStringList args);

} // namespace zabot::ctl
