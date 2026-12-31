#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

namespace zabot::workspace {

// Checks and removals of ADR-0023. Everything blocks: call it from a worker thread.

qint64 folderBytes(const QString &path, qint64 *newestMs = nullptr);
qint64 freeBytes(const QString &path);
// "name (pid)" of a process whose current folder or open files are inside `path`, or empty.
QString processUsing(const QString &path);
// Output that a build or an install makes again (node_modules, target, build…).
bool isRebuildable(const QString &relativePath);

struct RemoteAccess {
    QString token;            // empty = the owner's own git credentials
    bool allowLocal = false;  // the remote is a folder that the owner registered
};
struct PushResult {
    bool ok = false;
    QString error;
};
PushResult pushCommit(const QString &repo, const QString &url, const QString &commit, const QString &branch,
                      const RemoteAccess &access);
// Asks the remote now. True when some branch there is the commit or, as far as this clone knows, contains it.
bool remoteHasCommit(const QString &repo, const QString &url, const QString &commit, const RemoteAccess &access,
                     QString *branch = nullptr, QString *error = nullptr);
QStringList accessArguments(const RemoteAccess &access);
QProcessEnvironment accessEnvironment(const RemoteAccess &access);

// Renames, or copies, compares and only then deletes when the two are on different disks.
bool moveAway(const QString &from, const QString &to, QString *error);

struct FolderState {
    bool ok = false;
    QString error;
    QString repoRoot;          // main checkout
    QString head;
    QString branch;            // empty = detached
    bool linked = false;       // a linked worktree, never the main checkout
    bool locked = false;
    QStringList uncommitted;
    QStringList unknownIgnored; // ignored files that are not known build output
};
FolderState inspectWorktree(const QString &path);

struct Removal {
    bool ok = false;
    QString reason;            // why it stays
    qint64 freedBytes = 0;
    QStringList moved;         // files taken to the holding area
};
// Deletes a linked worktree whose commit is already safe elsewhere. Unknown ignored files go to `holdingDir` first, and
// `git worktree remove` runs without --force: git itself refuses when something would be lost.
Removal removeWorktree(const QString &path, const QString &holdingDir);

// Worktrees of other tools and of the given repositories. Changes nothing on the disk.
QJsonArray scanLeftovers(const QString &home, const QStringList &repositories, const QString &ownRoot);

// Build caches shared by every workspace, one folder per tool.
QMap<QString, QString> cacheEnvironment(const QString &cacheRoot);
// Deletes whole tool caches, oldest first, until the total is under the limit.
QStringList trimCaches(const QString &cacheRoot, qint64 bytesOverLimit);
// Deletes the holding areas older than `days`.
QStringList purgeHolding(const QString &holdingRoot, int days);

} // namespace zabot::workspace
