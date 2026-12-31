#pragma once

#include <QJsonArray>
#include <QString>
#include <QStringList>

namespace zabot::workspace {

// Operations on a folder that may be the owner's own checkout (ADR-0023). None of them changes the branch, the index
// or the stash of the folder. All of them block: call them from a worker thread.

struct Snapshot {
    bool ok = false;
    QString commit;       // parent: HEAD at that moment
    QString tree;
    QString head;
    QStringList skipped;  // untracked files above the size limit, not in the snapshot
    QString error;
};
// A commit with every tracked and untracked (not ignored) file of the folder, kept alive by `ref`.
Snapshot snapshotFolder(const QString &folder, const QString &ref, const QString &message,
                        qint64 maxUntrackedBytes = 50LL * 1024 * 1024);

struct FolderChange {
    bool ok = false;
    bool conflict = false;
    QString commit;       // snapshot of the folder after the change
    QStringList files;
    QString error;
};
// Brings to the folder what changed between `base` and `source`, on top of what the folder has now.
FolderChange mergeIntoFolder(const QString &folder, const QString &base, const QString &source, const QString &ref,
                             const QString &message);
// Makes the files equal to `target`. The state before it is kept in `safetyRef`.
FolderChange returnFolderTo(const QString &folder, const QString &target, const QString &safetyRef);

struct DeliveryCommit {
    bool ok = false;
    bool conflict = false;   // the work touches the same lines as changes the owner had not committed
    bool nothing = false;
    QString commit;
    QString snapshot;
    QStringList files;
    QStringList skipped;
    int unpublished = 0;     // commits of the owner below this one that no known remote branch has
    QString error;
};
// The session's work (`base` -> folder now) as one commit on top of `parent`, without the changes that were in the
// folder before the session.
DeliveryCommit buildDelivery(const QString &folder, const QString &base, const QString &parent, const QString &message,
                             const QString &refPrefix, bool includeEverything = false);

// Files changed between two commits: [{path, status, added, removed}].
QJsonArray changedFiles(const QString &folder, const QString &from, const QString &to);
QString diffOf(const QString &folder, const QString &from, const QString &to, const QString &path = QString(),
               int maxBytes = 400000);

} // namespace zabot::workspace
