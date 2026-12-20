#include "SystemdScope.h"

#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>

namespace zabot::sandbox {

QString SystemdScope::systemdRunPath()
{
    static const QString path = QStandardPaths::findExecutable(QStringLiteral("systemd-run"));
    return path;
}

bool SystemdScope::available()
{
    if (systemdRunPath().isEmpty())
        return false;
    static int cached = -1;
    if (cached >= 0)
        return cached == 1;
    const QString systemctl = QStandardPaths::findExecutable(QStringLiteral("systemctl"));
    if (systemctl.isEmpty()) {
        cached = 0;
        return false;
    }
    const int rc = QProcess::execute(systemctl, { QStringLiteral("--user"), QStringLiteral("is-system-running"), QStringLiteral("--quiet") });
    // `is-system-running` returns 0 (running) or 1 (degraded); >1 or -2 indicates no user manager bus.
    cached = (rc == 0 || rc == 1) ? 1 : 0;
    return cached == 1;
}

bool SystemdScope::wrap(const ScopeLimits &limits, QString *program, QStringList *args)
{
    if (!program || !args || !available())
        return false;

    QStringList a{ QStringLiteral("--user"),
                   QStringLiteral("--scope"),
                   QStringLiteral("--quiet"),
                   QStringLiteral("--collect") };
    if (!limits.slice.isEmpty())
        a << QStringLiteral("--slice=%1").arg(limits.slice);
    if (!limits.unitName.isEmpty()) {
        QString safe = limits.unitName;
        safe.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_.@-]")), QStringLiteral("-"));
        a << QStringLiteral("--unit=%1").arg(safe);
    }
    if (!limits.memoryMax.isEmpty())
        a << QStringLiteral("-p") << QStringLiteral("MemoryMax=%1").arg(limits.memoryMax);
    if (limits.cpuWeight > 0)
        a << QStringLiteral("-p") << QStringLiteral("CPUWeight=%1").arg(limits.cpuWeight);
    if (limits.tasksMax > 0)
        a << QStringLiteral("-p") << QStringLiteral("TasksMax=%1").arg(limits.tasksMax);
    a << QStringLiteral("--") << *program;
    a += *args;
    *program = systemdRunPath();
    *args = a;
    return true;
}

bool SystemdScope::killScope(const QString &unitName)
{
    if (unitName.isEmpty())
        return false;
    const QString systemctl = QStandardPaths::findExecutable(QStringLiteral("systemctl"));
    if (systemctl.isEmpty())
        return false;
    const int rc = QProcess::execute(systemctl, { QStringLiteral("--user"), QStringLiteral("kill"),
                                                  QStringLiteral("--kill-who=all"), unitName });
    return rc == 0;
}

} // namespace zabot::sandbox
