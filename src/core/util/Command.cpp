#include "Command.h"

#include "../goals/Git.h"

#include <QProcess>

namespace zabot::util {

QString CommandResult::failure() const
{
    if (!started)
        return QStringLiteral("não foi possível iniciar o programa");
    if (timedOut)
        return QStringLiteral("tempo esgotado");
    const QString tail = QString::fromUtf8((err.trimmed().isEmpty() ? out : err).right(1200)).trimmed();
    return tail.isEmpty() ? QStringLiteral("terminou com código %1").arg(exitCode) : tail;
}

CommandResult runCommand(const QString &program, const QStringList &args, const QString &cwd,
                         const QProcessEnvironment &env, int timeoutMs, const QByteArray &input)
{
    CommandResult r;
    QProcess p;
    p.setProgram(program);
    p.setArguments(args);
    p.setProcessEnvironment(env);
    if (!cwd.isEmpty())
        p.setWorkingDirectory(cwd);
    p.start();
    if (!p.waitForStarted(10000))
        return r;
    r.started = true;
    if (!input.isEmpty())
        p.write(input);
    p.closeWriteChannel();
    if (!p.waitForFinished(timeoutMs)) {
        r.timedOut = true;
        p.terminate();
        if (!p.waitForFinished(3000)) {
            p.kill();
            p.waitForFinished(3000);
        }
    }
    r.out = p.readAllStandardOutput();
    r.err = p.readAllStandardError();
    r.exitCode = p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
    return r;
}

CommandResult git(const QString &cwd, const QStringList &args, const QProcessEnvironment &env, int timeoutMs)
{
    return runCommand(QStringLiteral("git"), goals::git::hardened(args), cwd, env, timeoutMs);
}

CommandResult git(const QString &cwd, const QStringList &args, int timeoutMs)
{
    return git(cwd, args, goals::git::environment(), timeoutMs);
}

} // namespace zabot::util
