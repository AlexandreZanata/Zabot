#pragma once

#include <QString>
#include <QStringList>

namespace zabot::sandbox {

struct ScopeLimits {
    QString slice = QStringLiteral("zabot-tasks.slice");
    QString unitName;      // Optional; auto-sanitized if provided.
    QString memoryMax;     // e.g. "2G"
    int cpuWeight = 0;     // e.g. 100
    int tasksMax = 0;      // e.g. 256
};

// Optional systemd --user scope wrapper for cgroups v2 CPU/RAM/PID limits and tree kill (ADR-0003, P-09).
class SystemdScope
{
public:
    static bool available();
    static QString systemdRunPath();

    // Wraps program/args with `systemd-run --user --scope` when available; leaves untouched otherwise.
    static bool wrap(const ScopeLimits &limits, QString *program, QStringList *args);

    // Kills an entire task scope tree via `systemctl --user kill --kill-who=all <unit>`.
    static bool killScope(const QString &unitName);
};

} // namespace zabot::sandbox
