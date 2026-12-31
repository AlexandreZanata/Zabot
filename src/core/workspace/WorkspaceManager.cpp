#include "WorkspaceManager.h"

#include "../goals/Git.h"
#include "../goals/ProcessTask.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTemporaryFile>

namespace zabot::workspace {

namespace {

using goals::ProcessResult;
using goals::ProcessTask;

void runGitWithEnv(QObject *ctx, const QString &cwd, const QStringList &args, const QProcessEnvironment &env,
                   std::function<void(const ProcessResult &)> done)
{
    ProcessTask::Options o;
    o.program = QStringLiteral("git");
    o.args = QStringList{ QStringLiteral("-c"), QStringLiteral("core.hooksPath=/dev/null"),
                          QStringLiteral("-c"), QStringLiteral("core.fsmonitor=false"),
                          QStringLiteral("-c"), QStringLiteral("protocol.file.allow=never"),
                          QStringLiteral("-c"), QStringLiteral("core.trustctime=true"),
                          QStringLiteral("-c"), QStringLiteral("core.checkStat=default"),
                          QStringLiteral("-c"), QStringLiteral("core.ignoreStat=false") }
            + args;
    o.cwd = cwd;
    o.timeoutMs = 120000;
    o.env = env;
    ProcessTask::start(ctx, o, std::move(done));
}

} // namespace

void WorktreeManager::resolveRepo(QObject *ctx, const QString &path,
                                  std::function<void(bool, const QString &, const QString &, const QString &)> done)
{
    goals::git::run(ctx, path, { QStringLiteral("rev-parse"), QStringLiteral("--show-toplevel") },
                    [ctx, path, done](const ProcessResult &r) {
        if (!r.ok()) {
            done(false, QString(), QString(), QStringLiteral("O diretório não é um repositório git válido: %1").arg(path));
            return;
        }
        const QString root = QString::fromUtf8(r.output).trimmed();
        goals::git::run(ctx, root, { QStringLiteral("rev-parse"), QStringLiteral("HEAD") },
                        [root, done](const ProcessResult &rh) {
            if (!rh.ok()) {
                done(false, root, QString(), QStringLiteral("O repositório não possui commit HEAD."));
                return;
            }
            done(true, root, QString::fromUtf8(rh.output).trimmed(), QString());
        });
    });
}

void WorktreeManager::verifyGitLink(const QString &repoRoot, const QString &worktreePath, bool *repaired)
{
    if (repaired)
        *repaired = false;
    const QString wtName = QFileInfo(worktreePath).fileName();
    const QString expectedDir = QDir::cleanPath(repoRoot + QStringLiteral("/.git/worktrees/") + wtName);
    if (!QFileInfo::exists(expectedDir))
        return;
    const QString gitFile = worktreePath + QStringLiteral("/.git");
    const QString expectedText = QStringLiteral("gitdir: %1\n").arg(expectedDir);
    QFile f(gitFile);
    if (f.open(QIODevice::ReadOnly)) {
        const QString current = QString::fromUtf8(f.readAll());
        f.close();
        if (current.trimmed() == expectedText.trimmed())
            return;
    }
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(expectedText.toUtf8());
        f.close();
        if (repaired)
            *repaired = true;
    }
}

void WorktreeManager::commitAll(QObject *ctx, const QString &worktreePath, const QString &message,
                                std::function<void(bool, bool, const QString &, const QString &)> done)
{
    goals::git::run(ctx, worktreePath, { QStringLiteral("status"), QStringLiteral("--porcelain"), QStringLiteral("--untracked-files=all") },
                    [ctx, worktreePath, message, done](const ProcessResult &rs) {
        if (!rs.ok()) {
            done(false, false, QString(), QString::fromUtf8(rs.output).trimmed());
            return;
        }
        if (rs.output.trimmed().isEmpty()) {
            goals::git::run(ctx, worktreePath, { QStringLiteral("rev-parse"), QStringLiteral("HEAD") },
                            [done](const ProcessResult &rh) {
                done(rh.ok(), false, QString::fromUtf8(rh.output).trimmed(),
                     rh.ok() ? QString() : QString::fromUtf8(rh.output).trimmed());
            });
            return;
        }
        goals::git::sequence(ctx, worktreePath,
                             { { QStringLiteral("add"), QStringLiteral("-A"), QStringLiteral("--"), QStringLiteral(".") },
                               { QStringLiteral("rm"), QStringLiteral("--cached"), QStringLiteral("-r"), QStringLiteral("-f"),
                                 QStringLiteral("--ignore-unmatch"), QStringLiteral("--"),
                                 QStringLiteral("__pycache__"), QStringLiteral("*/__pycache__"),
                                 QStringLiteral("*.pyc"), QStringLiteral("*.pyo") } },
                             [ctx, worktreePath, message, done](bool ok, const QString &err) {
            if (!ok) {
                done(false, true, QString(), err);
                return;
            }
            goals::git::run(ctx, worktreePath, { QStringLiteral("diff"), QStringLiteral("--cached"),
                                                 QStringLiteral("--name-only") },
                            [ctx, worktreePath, message, done](const ProcessResult &staged) {
                if (!staged.ok()) {
                    done(false, true, QString(), QString::fromUtf8(staged.output).trimmed());
                    return;
                }
                auto reportHead = [ctx, worktreePath, done](bool hasChanges) {
                    goals::git::run(ctx, worktreePath, { QStringLiteral("rev-parse"), QStringLiteral("HEAD") },
                                    [done, hasChanges](const ProcessResult &rh) {
                        done(rh.ok(), hasChanges, QString::fromUtf8(rh.output).trimmed(),
                             rh.ok() ? QString() : QString::fromUtf8(rh.output).trimmed());
                    });
                };
                if (QByteArray(staged.output).trimmed().isEmpty()) {
                    reportHead(false);
                    return;
                }
                goals::git::run(ctx, worktreePath, goals::git::commitArgs(message),
                                [ctx, worktreePath, done, reportHead](const ProcessResult &rc) {
                    if (!rc.ok()) {
                        done(false, true, QString(), QString::fromUtf8(rc.output).trimmed());
                        return;
                    }
                    reportHead(true);
                });
            });
        });
    });
}

void WorktreeManager::diffStat(QObject *ctx, const QString &repoRoot, const QString &baseRev, const QString &headRev,
                               std::function<void(bool, const QString &)> done)
{
    goals::git::run(ctx, repoRoot,
                    { QStringLiteral("diff"), QStringLiteral("--no-ext-diff"), QStringLiteral("--no-textconv"),
                      QStringLiteral("--stat"), baseRev + QStringLiteral("..") + headRev },
                    [done](const ProcessResult &r) {
        done(r.ok(), QString::fromUtf8(r.output).trimmed());
    });
}

void WorktreeManager::diffText(QObject *ctx, const QString &repoRoot, const QString &baseRev, const QString &headRev,
                               int maxBytes, std::function<void(bool, const QString &)> done)
{
    goals::git::run(ctx, repoRoot,
                    { QStringLiteral("diff"), QStringLiteral("--no-ext-diff"), QStringLiteral("--no-textconv"),
                      baseRev + QStringLiteral("..") + headRev },
                    [maxBytes, done](const ProcessResult &r) {
        QByteArray out = r.output;
        if (maxBytes > 0 && out.size() > maxBytes)
            out = out.left(maxBytes) + "\n...(truncado)\n";
        done(r.ok(), QString::fromUtf8(out));
    });
}

void CheckpointService::createCheckpoint(QObject *ctx, const QString &worktreePath, const QString &ref,
                                         const QString &message,
                                         std::function<void(bool, const QString &, const QString &)> done)
{
    // Temporary GIT_INDEX_FILE: captures the working tree without touching the user's index.
    auto tmpDir = std::make_shared<QTemporaryDir>();
    if (!tmpDir->isValid()) {
        done(false, QString(), QStringLiteral("Não foi possível criar diretório temporário de checkpoint."));
        return;
    }
    const QString indexPath = tmpDir->path() + QStringLiteral("/index");
    QProcessEnvironment env = goals::git::environment();
    env.insert(QStringLiteral("GIT_INDEX_FILE"), indexPath);

    runGitWithEnv(ctx, worktreePath, { QStringLiteral("read-tree"), QStringLiteral("HEAD") }, env,
                  [ctx, worktreePath, ref, message, env, tmpDir, done](const ProcessResult &rr) {
        if (!rr.ok()) {
            done(false, QString(), QString::fromUtf8(rr.output).trimmed());
            return;
        }
        runGitWithEnv(ctx, worktreePath, { QStringLiteral("add"), QStringLiteral("-A") }, env,
                      [ctx, worktreePath, ref, message, env, tmpDir, done](const ProcessResult &ra) {
            if (!ra.ok()) {
                done(false, QString(), QString::fromUtf8(ra.output).trimmed());
                return;
            }
            runGitWithEnv(ctx, worktreePath, { QStringLiteral("write-tree") }, env,
                          [ctx, worktreePath, ref, message, env, tmpDir, done](const ProcessResult &wt) {
                if (!wt.ok()) {
                    done(false, QString(), QString::fromUtf8(wt.output).trimmed());
                    return;
                }
                const QString tree = QString::fromUtf8(wt.output).trimmed();
                goals::git::run(ctx, worktreePath, { QStringLiteral("rev-parse"), QStringLiteral("HEAD") },
                                [ctx, worktreePath, ref, message, tree, tmpDir, done](const ProcessResult &rh) {
                    if (!rh.ok()) {
                        done(false, QString(), QString::fromUtf8(rh.output).trimmed());
                        return;
                    }
                    const QString parent = QString::fromUtf8(rh.output).trimmed();
                    goals::git::run(ctx, worktreePath, goals::git::commitTreeArgs(tree, parent, message),
                                    [ctx, worktreePath, ref, tmpDir, done](const ProcessResult &rc) {
                        if (!rc.ok()) {
                            done(false, QString(), QString::fromUtf8(rc.output).trimmed());
                            return;
                        }
                        const QString commit = QString::fromUtf8(rc.output).trimmed();
                        goals::git::run(ctx, worktreePath, { QStringLiteral("update-ref"), ref, commit },
                                        [commit, tmpDir, done](const ProcessResult &ru) {
                            done(ru.ok(), commit, ru.ok() ? QString() : QString::fromUtf8(ru.output).trimmed());
                        });
                    });
                });
            });
        });
    });
}

void CheckpointService::restoreCheckpoint(QObject *ctx, const QString &worktreePath, const QString &refOrCommit,
                                          std::function<void(bool, const QString &)> done)
{
    goals::git::sequence(ctx, worktreePath,
                         { { QStringLiteral("reset"), QStringLiteral("--hard"), refOrCommit },
                           { QStringLiteral("clean"), QStringLiteral("-fd") } },
                         std::move(done));
}

void MergeService::mergeCas(QObject *ctx, const QString &repoRoot, const QString &targetRef,
                            const QString &expectedTargetRev, const QString &baseRev,
                            const QString &sourceCommit, const QString &message,
                            std::function<void(const MergeResult &)> done)
{
    QStringList mergeArgs{ QStringLiteral("merge-tree"), QStringLiteral("--write-tree") };
    if (!baseRev.isEmpty())
        mergeArgs << (QStringLiteral("--merge-base=") + baseRev);
    mergeArgs << expectedTargetRev << sourceCommit;

    goals::git::run(ctx, repoRoot, mergeArgs,
                    [ctx, repoRoot, targetRef, expectedTargetRev, sourceCommit, message, done](const ProcessResult &rm) {
        if (!rm.started || rm.timedOut || rm.cancelled) {
            done({ MergeResult::Status::Error, QString(), rm.describe() });
            return;
        }
        if (rm.exitCode != 0) {
            const QString out = QString::fromUtf8(rm.output).trimmed();
            if (rm.exitCode == 1)
                done({ MergeResult::Status::Conflict, QString(), out.left(2000) });
            else
                done({ MergeResult::Status::Error, QString(), out.left(2000) });
            return;
        }
        const QString tree = QString::fromUtf8(rm.output).section(QLatin1Char('\n'), 0, 0).trimmed();
        QStringList ctArgs{ QStringLiteral("-c"), QStringLiteral("user.name=Zabot"),
                            QStringLiteral("-c"), QStringLiteral("user.email=zabot@local"),
                            QStringLiteral("commit-tree"), tree,
                            QStringLiteral("-p"), expectedTargetRev,
                            QStringLiteral("-p"), sourceCommit,
                            QStringLiteral("-m"), message };
        goals::git::run(ctx, repoRoot, ctArgs,
                        [ctx, repoRoot, targetRef, expectedTargetRev, done](const ProcessResult &rc) {
            if (!rc.ok()) {
                done({ MergeResult::Status::Error, QString(), QString::fromUtf8(rc.output).trimmed() });
                return;
            }
            const QString newCommit = QString::fromUtf8(rc.output).trimmed();
            goals::git::run(ctx, repoRoot,
                            { QStringLiteral("update-ref"), targetRef, newCommit, expectedTargetRev },
                            [newCommit, done](const ProcessResult &ru) {
                if (ru.ok()) {
                    done({ MergeResult::Status::Merged, newCommit, QString() });
                    return;
                }
                const QString msg = QString::fromUtf8(ru.output).trimmed();
                if (msg.contains(QLatin1String("is at")) || msg.contains(QLatin1String("cannot lock ref")))
                    done({ MergeResult::Status::CasConflict, QString(), msg });
                else
                    done({ MergeResult::Status::Error, QString(), msg });
            });
        });
    });
}

} // namespace zabot::workspace
