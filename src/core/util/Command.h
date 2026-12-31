#pragma once

#include <QByteArray>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

namespace zabot::util {

struct CommandResult {
    bool started = false;
    bool timedOut = false;
    int exitCode = -1;
    QByteArray out;
    QByteArray err;
    bool ok() const { return started && !timedOut && exitCode == 0; }
    QString text() const { return QString::fromUtf8(out).trimmed(); }
    // Short reason for the owner (PT-BR prefix, tail of stderr).
    QString failure() const;
};

// Runs a program and waits for it. Only for worker threads (util::runInWorker): it blocks (INV-04).
CommandResult runCommand(const QString &program, const QStringList &args, const QString &cwd,
                         const QProcessEnvironment &env = QProcessEnvironment::systemEnvironment(),
                         int timeoutMs = 120000, const QByteArray &input = {});

// The same for git, with the engine's settings and environment.
CommandResult git(const QString &cwd, const QStringList &args, int timeoutMs = 120000);
CommandResult git(const QString &cwd, const QStringList &args, const QProcessEnvironment &env, int timeoutMs = 120000);

} // namespace zabot::util
