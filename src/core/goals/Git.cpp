#include "Git.h"

namespace zabot::goals::git {

QProcessEnvironment environment()
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));
    env.insert(QStringLiteral("GIT_EDITOR"), QStringLiteral("true"));
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    env.remove(QStringLiteral("GIT_DIR"));
    env.remove(QStringLiteral("GIT_WORK_TREE"));
    env.remove(QStringLiteral("GIT_INDEX_FILE"));
    return env;
}

QStringList hardened(const QStringList &args)
{
    // The worktree is written by agents: none of its config may run programs in the engine's git.
    // Change detection (protected paths, commits) must not depend on the owner's settings either: with
    // core.trustctime=false or core.checkStat=minimal, a file rewritten with its old size and mtime looks unchanged.
    QStringList out{ QStringLiteral("-c"), QStringLiteral("core.fsmonitor=false"),
                     QStringLiteral("-c"), QStringLiteral("core.hooksPath=/dev/null"),
                     QStringLiteral("-c"), QStringLiteral("protocol.file.allow=never"),
                     QStringLiteral("-c"), QStringLiteral("core.trustctime=true"),
                     QStringLiteral("-c"), QStringLiteral("core.checkStat=default"),
                     QStringLiteral("-c"), QStringLiteral("core.ignoreStat=false") };
    QStringList rest = args;
    if (!rest.isEmpty() && rest.first() == QLatin1String("diff"))
        rest.insert(1, QStringLiteral("--no-ext-diff")), rest.insert(2, QStringLiteral("--no-textconv"));
    return out + rest;
}

ProcessTask *run(QObject *context, const QString &cwd, const QStringList &args, ProcessTask::Done done, int timeoutMs)
{
    ProcessTask::Options o;
    o.program = QStringLiteral("git");
    o.args = hardened(args);
    o.cwd = cwd;
    o.timeoutMs = timeoutMs;
    o.env = environment();
    o.tailLimit = 4 * 1024 * 1024;
    return ProcessTask::start(context, o, std::move(done));
}

namespace {
void step(QObject *context, const QString &cwd, std::shared_ptr<QList<QStringList>> steps, int index,
          std::function<void(bool, const QString &)> done)
{
    if (index >= steps->size()) {
        done(true, QString());
        return;
    }
    const QStringList args = steps->at(index);
    run(context, cwd, args, [context, cwd, steps, index, done, args](const ProcessResult &r) {
        if (!r.ok()) {
            done(false, QStringLiteral("git %1: %2 — %3")
                            .arg(args.join(' '), r.describe(), QString::fromUtf8(r.output.right(600)).trimmed()));
            return;
        }
        step(context, cwd, steps, index + 1, done);
    });
}
} // namespace

void sequence(QObject *context, const QString &cwd, const QList<QStringList> &steps,
              std::function<void(bool ok, const QString &err)> done)
{
    step(context, cwd, std::make_shared<QList<QStringList>>(steps), 0, std::move(done));
}

QStringList commitArgs(const QString &message)
{
    return { QStringLiteral("-c"), QStringLiteral("user.name=zabot-goal"),
             QStringLiteral("-c"), QStringLiteral("user.email=goal@zabot.invalid"),
             QStringLiteral("-c"), QStringLiteral("commit.gpgsign=false"),
             QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("--no-verify"),
             QStringLiteral("-m"), message };
}

QStringList commitTreeArgs(const QString &tree, const QString &parent, const QString &message)
{
    return { QStringLiteral("-c"), QStringLiteral("user.name=zabot-goal"),
             QStringLiteral("-c"), QStringLiteral("user.email=goal@zabot.invalid"),
             QStringLiteral("-c"), QStringLiteral("commit.gpgsign=false"),
             QStringLiteral("commit-tree"), QStringLiteral("--no-gpg-sign"), tree,
             QStringLiteral("-p"), parent, QStringLiteral("-m"), message };
}

QStringList splitZ(const QByteArray &output)
{
    QStringList out;
    for (const QByteArray &part : output.split('\0')) {
        if (!part.isEmpty())
            out << QString::fromUtf8(part);
    }
    return out;
}

} // namespace zabot::goals::git
