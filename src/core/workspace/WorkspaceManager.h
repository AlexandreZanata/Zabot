#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>

namespace zabot::workspace {

struct WorktreeInfo {
    QString path;
    QString branch;      // full ref, e.g. refs/heads/zabot/run/<run>/<task>
    QString baseRev;
};

struct MergeResult {
    enum class Status { Merged, Conflict, CasConflict, Error };
    Status status = Status::Error;
    QString newCommit;
    QString message;
};

// Hardened git worktree, checkpoint, and CAS three-way merge services (ADR-0008).
// All commands run asynchronously through zabot::goals::git (INV-04, hardened flags).
class WorktreeManager
{
public:
    static void resolveRepo(QObject *ctx, const QString &path,
                            std::function<void(bool ok, const QString &repoRoot, const QString &headRev, const QString &err)> done);

    static void ensureWorktree(QObject *ctx, const QString &repoRoot, const QString &worktreePath,
                               const QString &branchName, const QString &baseRev,
                               std::function<void(bool ok, const WorktreeInfo &info, const QString &err)> done);

    static void removeWorktree(QObject *ctx, const QString &repoRoot, const QString &worktreePath,
                               std::function<void(bool ok, const QString &err)> done);

    static void verifyGitLink(const QString &repoRoot, const QString &worktreePath, bool *repaired = nullptr);

    static void commitAll(QObject *ctx, const QString &worktreePath, const QString &message,
                          std::function<void(bool ok, bool hasChanges, const QString &commit, const QString &err)> done);

    static void diffStat(QObject *ctx, const QString &repoRoot, const QString &baseRev, const QString &headRev,
                         std::function<void(bool ok, const QString &stat)> done);

    static void diffText(QObject *ctx, const QString &repoRoot, const QString &baseRev, const QString &headRev,
                         int maxBytes, std::function<void(bool ok, const QString &diff)> done);
};

// Per-turn checkpoints without touching the user's git index (ADR-0008).
class CheckpointService
{
public:
    static void createCheckpoint(QObject *ctx, const QString &worktreePath, const QString &ref,
                                 const QString &message,
                                 std::function<void(bool ok, const QString &commit, const QString &err)> done);

    static void restoreCheckpoint(QObject *ctx, const QString &worktreePath, const QString &refOrCommit,
                                  std::function<void(bool ok, const QString &err)> done);
};

// Three-way merge on git objects with CAS update-ref (ADR-0008).
class MergeService
{
public:
    static void mergeCas(QObject *ctx, const QString &repoRoot, const QString &targetRef,
                         const QString &expectedTargetRev, const QString &baseRev,
                         const QString &sourceCommit, const QString &message,
                         std::function<void(const MergeResult &result)> done);
};

} // namespace zabot::workspace
