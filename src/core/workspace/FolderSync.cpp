#include "FolderSync.h"

#include "../goals/Git.h"
#include "../util/Command.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QTemporaryDir>

namespace zabot::workspace {

using util::CommandResult;
using util::git;

namespace {

// Applies the difference between two trees to the files of the folder. `git apply` checks everything before writing.
bool applyDifference(const QString &folder, const QString &from, const QString &to, QString *error)
{
    QTemporaryDir tmp;
    const QString patch = tmp.filePath(QStringLiteral("change.patch"));
    const CommandResult d = git(folder, { QStringLiteral("diff"), QStringLiteral("--binary"), QStringLiteral("--full-index"),
                                          QStringLiteral("--no-renames"), QStringLiteral("--no-color"),
                                          QStringLiteral("--ignore-submodules=all"),
                                          QStringLiteral("--output=%1").arg(patch), from, to });
    if (!d.ok()) {
        *error = d.failure();
        return false;
    }
    if (QFileInfo(patch).size() == 0)
        return true;
    const CommandResult a = git(folder, { QStringLiteral("apply"), QStringLiteral("--binary"),
                                          QStringLiteral("--whitespace=nowarn"), patch });
    if (!a.ok())
        *error = a.failure();
    return a.ok();
}

QStringList namesBetween(const QString &folder, const QString &from, const QString &to)
{
    return goals::git::splitZ(git(folder, { QStringLiteral("diff"), QStringLiteral("--name-only"), QStringLiteral("-z"),
                                            QStringLiteral("--no-renames"), from, to }).out);
}

} // namespace

Snapshot snapshotFolder(const QString &folder, const QString &ref, const QString &message, qint64 maxUntrackedBytes)
{
    Snapshot s;
    const CommandResult top = git(folder, { QStringLiteral("rev-parse"), QStringLiteral("--show-toplevel") });
    if (!top.ok()) {
        s.error = QStringLiteral("A pasta não é um repositório git: %1").arg(folder);
        return s;
    }
    const QString root = top.text();
    const CommandResult head = git(root, { QStringLiteral("rev-parse"), QStringLiteral("--verify"), QStringLiteral("HEAD^{commit}") });
    if (!head.ok()) {
        s.error = QStringLiteral("O repositório ainda não tem nenhum commit.");
        return s;
    }
    s.head = head.text();

    // A private index: the owner's index is only copied, because its file times make `add` fast.
    QTemporaryDir tmp;
    const QString index = tmp.filePath(QStringLiteral("index"));
    const QString own = QDir(root).absoluteFilePath(
            git(root, { QStringLiteral("rev-parse"), QStringLiteral("--git-path"), QStringLiteral("index") }).text());
    QProcessEnvironment env = goals::git::environment();
    env.insert(QStringLiteral("GIT_INDEX_FILE"), index);
    if (!QFile::copy(own, index)) {
        const CommandResult rt = git(root, { QStringLiteral("read-tree"), QStringLiteral("HEAD") }, env);
        if (!rt.ok()) {
            s.error = rt.failure();
            return s;
        }
    }
    QStringList add{ QStringLiteral("add"), QStringLiteral("-A"), QStringLiteral("--"), QStringLiteral(".") };
    const QStringList untracked = goals::git::splitZ(
            git(root, { QStringLiteral("ls-files"), QStringLiteral("-o"), QStringLiteral("--exclude-standard"), QStringLiteral("-z") }).out);
    for (const QString &f : untracked) {
        if (QFileInfo(root + QLatin1Char('/') + f).size() > maxUntrackedBytes) {
            s.skipped << f;
            add << QStringLiteral(":(top,exclude,literal)%1").arg(f);
        }
    }
    const CommandResult ra = git(root, add, env, 600000);
    if (!ra.ok()) {
        s.error = ra.failure();
        return s;
    }
    const CommandResult wt = git(root, { QStringLiteral("write-tree") }, env);
    if (!wt.ok()) {
        s.error = wt.failure();
        return s;
    }
    s.tree = wt.text();
    const CommandResult ct = git(root, goals::git::commitTreeArgs(s.tree, s.head, message));
    if (!ct.ok()) {
        s.error = ct.failure();
        return s;
    }
    s.commit = ct.text();
    if (!ref.isEmpty()) {
        const CommandResult ur = git(root, { QStringLiteral("update-ref"), ref, s.commit });
        if (!ur.ok()) {
            s.error = ur.failure();
            return s;
        }
    }
    s.ok = true;
    return s;
}

FolderChange mergeIntoFolder(const QString &folder, const QString &base, const QString &source, const QString &ref,
                             const QString &message)
{
    FolderChange r;
    // The folder may change between the snapshot and the apply (its own writer is still working): try again then.
    for (int attempt = 0; attempt < 3; ++attempt) {
        const Snapshot now = snapshotFolder(folder, QString(), message);
        if (!now.ok) {
            r.error = now.error;
            return r;
        }
        const CommandResult m = git(folder, { QStringLiteral("merge-tree"), QStringLiteral("--write-tree"),
                                              QStringLiteral("--merge-base=%1").arg(base), now.commit, source });
        if (!m.ok()) {
            r.conflict = m.started && m.exitCode == 1;
            r.error = r.conflict ? QString::fromUtf8(m.out).section(QStringLiteral("\n\n"), 1).trimmed().left(2000) : m.failure();
            return r;
        }
        const QString tree = QString::fromUtf8(m.out).section(QLatin1Char('\n'), 0, 0).trimmed();
        r.files = namesBetween(folder, now.commit, tree);
        if (applyDifference(folder, now.commit, tree, &r.error)) {
            const Snapshot after = snapshotFolder(folder, ref, message);
            r.ok = after.ok;
            r.commit = after.commit;
            r.error = after.error;
            return r;
        }
    }
    return r;
}

FolderChange returnFolderTo(const QString &folder, const QString &target, const QString &safetyRef)
{
    FolderChange r;
    const Snapshot now = snapshotFolder(folder, safetyRef, QStringLiteral("zabot: before undo"));
    if (!now.ok) {
        r.error = now.error;
        return r;
    }
    r.files = namesBetween(folder, now.commit, target);
    r.ok = applyDifference(folder, now.commit, target, &r.error);
    r.commit = now.commit;
    return r;
}

DeliveryCommit buildDelivery(const QString &folder, const QString &base, const QString &parent, const QString &message,
                             const QString &refPrefix, bool includeEverything)
{
    DeliveryCommit r;
    const Snapshot now = snapshotFolder(folder, refPrefix + QStringLiteral("/delivery-files"), QStringLiteral("zabot: files at delivery"));
    if (!now.ok) {
        r.error = now.error;
        return r;
    }
    r.snapshot = now.commit;
    r.skipped = now.skipped;
    QString tree = now.tree;
    if (!includeEverything) {
        const CommandResult m = git(folder, { QStringLiteral("merge-tree"), QStringLiteral("--write-tree"),
                                              QStringLiteral("--merge-base=%1").arg(base), parent, now.commit });
        if (!m.ok()) {
            r.conflict = m.started && m.exitCode == 1;
            r.error = r.conflict ? QString::fromUtf8(m.out).section(QStringLiteral("\n\n"), 1).trimmed().left(2000) : m.failure();
            return r;
        }
        tree = QString::fromUtf8(m.out).section(QLatin1Char('\n'), 0, 0).trimmed();
    }
    r.files = namesBetween(folder, parent, tree);
    if (r.files.isEmpty()) {
        r.nothing = true;
        r.error = QStringLiteral("Não há alterações para entregar.");
        return r;
    }
    // The commit is the owner's: their identity, or a neutral one when git has none configured.
    const QStringList args{ QStringLiteral("commit-tree"), tree, QStringLiteral("-p"), parent, QStringLiteral("-m"), message };
    CommandResult c = git(folder, args);
    if (!c.ok())
        c = git(folder, QStringList{ QStringLiteral("-c"), QStringLiteral("user.name=Zabot"), QStringLiteral("-c"),
                                     QStringLiteral("user.email=zabot@localhost.invalid") } + args);
    if (!c.ok()) {
        r.error = c.failure();
        return r;
    }
    r.commit = c.text();
    // Written before the push, all at once: a commit that reached GitHub is known here even if Zabot stops right after.
    const QString sent = refPrefix + QStringLiteral("/sent/") + r.commit;
    const QString refs = QStringLiteral("update %1/delivery %2\nupdate %3/files %4\nupdate %3/base %5\n")
                                 .arg(refPrefix, r.commit, sent, now.commit, base);
    const CommandResult ur = util::runCommand(QStringLiteral("git"), { QStringLiteral("update-ref"), QStringLiteral("--stdin") }, folder,
                                              QProcessEnvironment::systemEnvironment(), 60000, refs.toUtf8());
    if (!ur.ok()) {
        r.error = ur.failure();
        return r;
    }
    r.unpublished = git(folder, { QStringLiteral("rev-list"), QStringLiteral("--count"), parent, QStringLiteral("--not"),
                                  QStringLiteral("--remotes") }).text().toInt();
    r.ok = true;
    return r;
}

QJsonArray changedFiles(const QString &folder, const QString &from, const QString &to)
{
    QHash<QString, QString> status;
    const QStringList st = goals::git::splitZ(git(folder, { QStringLiteral("diff"), QStringLiteral("--name-status"), QStringLiteral("-z"),
                                                            QStringLiteral("--no-renames"), from, to }).out);
    for (int i = 0; i + 1 < st.size(); i += 2)
        status.insert(st.at(i + 1), st.at(i));
    QJsonArray out;
    const QStringList num = goals::git::splitZ(git(folder, { QStringLiteral("diff"), QStringLiteral("--numstat"), QStringLiteral("-z"),
                                                             QStringLiteral("--no-renames"), from, to }).out);
    for (const QString &line : num) {
        const QString path = line.section(QLatin1Char('\t'), 2);
        out.append(QJsonObject{ { "path", path }, { "status", status.value(path) },
                                { "added", line.section(QLatin1Char('\t'), 0, 0).toInt() },
                                { "removed", line.section(QLatin1Char('\t'), 1, 1).toInt() },
                                { "binary", line.startsWith(QLatin1Char('-')) } });
    }
    return out;
}

QString diffOf(const QString &folder, const QString &from, const QString &to, const QString &path, int maxBytes)
{
    QStringList args{ QStringLiteral("diff"), QStringLiteral("--no-color"), QStringLiteral("--no-renames"), from, to };
    if (!path.isEmpty())
        args << QStringLiteral("--") << QStringLiteral(":(top,literal)%1").arg(path);
    QByteArray out = git(folder, args).out;
    if (out.size() > maxBytes)
        out = out.left(maxBytes) + "\n...(cortado)\n";
    return QString::fromUtf8(out);
}

} // namespace zabot::workspace
