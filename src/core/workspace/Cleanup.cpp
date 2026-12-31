#include "Cleanup.h"

#include "../goals/Git.h"
#include "../util/Command.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QStorageInfo>

#include <algorithm>
#include <functional>
#include <sys/stat.h>
#include <unistd.h>

namespace zabot::workspace {

using util::CommandResult;
using util::git;

qint64 folderBytes(const QString &path, qint64 *newestMs)
{
    qint64 total = 0;
    qint64 newest = 0;
    QSet<quint64> seen; // hard links count once
    QDirIterator it(path, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        struct stat st;
        if (::lstat(it.next().toUtf8().constData(), &st) != 0)
            continue;
        newest = qMax(newest, qint64(st.st_mtim.tv_sec) * 1000);
        if (st.st_nlink > 1 && !S_ISDIR(st.st_mode)) {
            if (seen.contains(st.st_ino))
                continue;
            seen.insert(st.st_ino);
        }
        total += qint64(st.st_blocks) * 512;
    }
    if (newestMs)
        *newestMs = newest;
    return total;
}

qint64 freeBytes(const QString &path)
{
    const QStorageInfo info(path);
    return info.isValid() ? info.bytesAvailable() : -1;
}

QString processUsing(const QString &path)
{
    const QString root = QFileInfo(path).canonicalFilePath();
    if (root.isEmpty())
        return QString();
    auto inside = [&root](const QString &p) { return p == root || p.startsWith(root + QLatin1Char('/')); };
    auto target = [](const QString &link) {
        char buf[4096];
        const ssize_t n = ::readlink(link.toUtf8().constData(), buf, sizeof(buf));
        return n > 0 ? QString::fromUtf8(buf, qsizetype(n)) : QString();
    };
    for (const QString &pid : QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!pid.at(0).isDigit())
            continue;
        const QString base = QStringLiteral("/proc/") + pid;
        bool uses = inside(target(base + QStringLiteral("/cwd")));
        if (!uses) {
            const QStringList fds = QDir(base + QStringLiteral("/fd")).entryList(QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot);
            uses = std::any_of(fds.cbegin(), fds.cend(), [&](const QString &fd) { return inside(target(base + QStringLiteral("/fd/") + fd)); });
        }
        if (uses) {
            QFile comm(base + QStringLiteral("/comm"));
            const QString name = comm.open(QIODevice::ReadOnly) ? QString::fromUtf8(comm.readAll()).trimmed() : QString();
            return QStringLiteral("%1 (%2)").arg(name, pid);
        }
    }
    return QString();
}

bool isRebuildable(const QString &relativePath)
{
    static const QSet<QString> folders{
        QStringLiteral("node_modules"), QStringLiteral("target"), QStringLiteral("build"), QStringLiteral("dist"),
        QStringLiteral("out"), QStringLiteral("__pycache__"), QStringLiteral(".venv"), QStringLiteral("venv"),
        QStringLiteral(".next"), QStringLiteral(".nuxt"), QStringLiteral(".turbo"), QStringLiteral(".cache"),
        QStringLiteral(".parcel-cache"), QStringLiteral(".svelte-kit"), QStringLiteral(".gradle"), QStringLiteral(".kotlin"),
        QStringLiteral(".dart_tool"), QStringLiteral("Pods"), QStringLiteral("DerivedData"), QStringLiteral(".pytest_cache"),
        QStringLiteral(".mypy_cache"), QStringLiteral(".ruff_cache"), QStringLiteral(".tox"), QStringLiteral("coverage"),
        QStringLiteral(".nyc_output"), QStringLiteral("cmake-build-debug"), QStringLiteral("cmake-build-release")
    };
    static const QStringList suffixes{ QStringLiteral(".pyc"), QStringLiteral(".pyo"), QStringLiteral(".o"), QStringLiteral(".obj"),
                                       QStringLiteral(".class"), QStringLiteral(".tsbuildinfo"), QStringLiteral(".DS_Store") };
    const QStringList parts = relativePath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (int i = 0; i < parts.size(); ++i) {
        const bool isFolder = i + 1 < parts.size() || relativePath.endsWith(QLatin1Char('/'));
        if (isFolder && folders.contains(parts.at(i)))
            return true;
    }
    return std::any_of(suffixes.cbegin(), suffixes.cend(), [&](const QString &s) { return relativePath.endsWith(s); });
}

QStringList accessArguments(const RemoteAccess &access)
{
    QStringList a;
    if (access.allowLocal)
        a << QStringLiteral("-c") << QStringLiteral("protocol.file.allow=always");
    if (!access.token.isEmpty()) {
        // The token travels in the environment of this one git process: never in a file, a URL or the process list.
        a << QStringLiteral("-c") << QStringLiteral("credential.helper=")
          << QStringLiteral("-c")
          << QStringLiteral("credential.https://github.com.helper=!f() { test \"$1\" = get && echo username=x-access-token && "
                            "echo \"password=$ZABOT_GIT_TOKEN\"; }; f");
    }
    return a;
}

QProcessEnvironment accessEnvironment(const RemoteAccess &access)
{
    QProcessEnvironment env = goals::git::environment();
    env.insert(QStringLiteral("GIT_SSH_COMMAND"), QStringLiteral("ssh -oBatchMode=yes"));
    if (!access.token.isEmpty())
        env.insert(QStringLiteral("ZABOT_GIT_TOKEN"), access.token);
    return env;
}

PushResult pushCommit(const QString &repo, const QString &url, const QString &commit, const QString &branch,
                      const RemoteAccess &access)
{
    const CommandResult r = git(repo, accessArguments(access)
                                + QStringList{ QStringLiteral("push"), QStringLiteral("--porcelain"), url,
                                               QStringLiteral("%1:refs/heads/%2").arg(commit, branch) },
                                accessEnvironment(access), 600000);
    PushResult p;
    p.ok = r.ok();
    if (!p.ok)
        p.error = r.failure();
    return p;
}

bool remoteHasCommit(const QString &repo, const QString &url, const QString &commit, const RemoteAccess &access,
                     QString *branch, QString *error)
{
    const CommandResult r = git(repo, accessArguments(access) + QStringList{ QStringLiteral("ls-remote"), QStringLiteral("--heads"), url },
                                accessEnvironment(access), 60000);
    if (!r.ok()) {
        if (error)
            *error = r.failure();
        return false;
    }
    QList<QPair<QString, QString>> tips;
    for (const QByteArray &line : r.out.split('\n')) {
        const QList<QByteArray> c = line.split('\t');
        if (c.size() == 2)
            tips.append({ QString::fromLatin1(c.at(0)), QString::fromUtf8(c.at(1)).trimmed().remove(QStringLiteral("refs/heads/")) });
    }
    auto found = [branch](const QString &name) {
        if (branch)
            *branch = name;
        return true;
    };
    for (const auto &t : tips) {
        if (t.first == commit)
            return found(t.second);
    }
    for (const auto &t : tips) {
        if (git(repo, { QStringLiteral("cat-file"), QStringLiteral("-e"), t.first + QStringLiteral("^{commit}") }).ok()
            && git(repo, { QStringLiteral("merge-base"), QStringLiteral("--is-ancestor"), commit, t.first }).ok())
            return found(t.second);
    }
    if (error)
        *error = QStringLiteral("nenhum branch do GitHub contém o commit");
    return false;
}

FolderState inspectWorktree(const QString &path)
{
    FolderState s;
    const CommandResult dirs = git(path, { QStringLiteral("rev-parse"), QStringLiteral("--path-format=absolute"), QStringLiteral("--git-dir"),
                                           QStringLiteral("--git-common-dir"), QStringLiteral("--show-toplevel") });
    const QStringList d = dirs.text().split(QLatin1Char('\n'));
    if (!dirs.ok() || d.size() != 3 || QFileInfo(d.at(2)).canonicalFilePath() != QFileInfo(path).canonicalFilePath()) {
        s.error = QStringLiteral("não é a raiz de um worktree git");
        return s;
    }
    s.linked = d.at(0) != d.at(1);
    s.locked = QFileInfo::exists(d.at(0) + QStringLiteral("/locked"));
    s.repoRoot = QFileInfo(d.at(1)).fileName() == QLatin1String(".git") ? QFileInfo(d.at(1)).absolutePath() : d.at(1);
    s.head = git(path, { QStringLiteral("rev-parse"), QStringLiteral("HEAD") }).text();
    s.branch = git(path, { QStringLiteral("symbolic-ref"), QStringLiteral("-q"), QStringLiteral("--short"), QStringLiteral("HEAD") }).text();
    const CommandResult st = git(path, { QStringLiteral("status"), QStringLiteral("--porcelain=v1"), QStringLiteral("-z"),
                                         QStringLiteral("--no-renames"), QStringLiteral("--untracked-files=all"), QStringLiteral("--ignored=matching") });
    if (!st.ok()) {
        s.error = st.failure();
        return s;
    }
    for (const QString &line : goals::git::splitZ(st.out)) {
        const QString file = line.mid(3);
        if (!line.startsWith(QLatin1String("!!")))
            s.uncommitted << file;
        else if (!isRebuildable(file))
            s.unknownIgnored << file;
    }
    s.ok = true;
    return s;
}

namespace {

// Moves a file or folder; across disks it copies, compares and only then deletes the original.
} // namespace

bool moveAway(const QString &from, const QString &to, QString *error)
{
    QDir().mkpath(QFileInfo(to).absolutePath());
    if (::rename(from.toUtf8().constData(), to.toUtf8().constData()) == 0)
        return true;
    const CommandResult cp = util::runCommand(QStringLiteral("cp"), { QStringLiteral("-a"), QStringLiteral("--"), from, to }, QString());
    const CommandResult same = util::runCommand(QStringLiteral("diff"), { QStringLiteral("-rq"), QStringLiteral("--no-dereference"),
                                                                          QStringLiteral("--"), from, to }, QString());
    if (!cp.ok() || !same.ok()) {
        *error = QStringLiteral("não foi possível guardar %1").arg(from);
        return false;
    }
    const QFileInfo fi(from);
    return fi.isDir() && !fi.isSymLink() ? QDir(from).removeRecursively() : QFile::remove(from);
}

Removal removeWorktree(const QString &path, const QString &holdingDir)
{
    Removal r;
    const FolderState s = inspectWorktree(path);
    if (!s.ok) {
        r.reason = s.error;
        return r;
    }
    if (!s.linked) {
        r.reason = QStringLiteral("é a pasta principal do repositório");
        return r;
    }
    if (s.locked) {
        r.reason = QStringLiteral("o worktree está travado pelo git");
        return r;
    }
    if (!s.uncommitted.isEmpty()) {
        r.reason = QStringLiteral("há arquivos não salvos: %1").arg(s.uncommitted.mid(0, 5).join(QStringLiteral(", ")));
        return r;
    }
    const QString user = processUsing(path);
    if (!user.isEmpty()) {
        r.reason = QStringLiteral("em uso por %1").arg(user);
        return r;
    }
    const qint64 before = folderBytes(path);
    auto putBack = [&]() {
        QString ignored;
        for (const QString &rel : std::as_const(r.moved))
            moveAway(holdingDir + QLatin1Char('/') + rel, path + QLatin1Char('/') + rel, &ignored);
        r.moved.clear();
    };
    for (const QString &f : s.unknownIgnored) {
        QString rel = f;
        while (rel.endsWith(QLatin1Char('/')))
            rel.chop(1);
        if (!moveAway(path + QLatin1Char('/') + rel, holdingDir + QLatin1Char('/') + rel, &r.reason)) {
            putBack();
            return r;
        }
        r.moved << rel;
    }
    const CommandResult rm = git(s.repoRoot, { QStringLiteral("worktree"), QStringLiteral("remove"), path }, 600000);
    if (!rm.ok()) {
        r.reason = rm.failure();
        putBack();
        return r;
    }
    r.freedBytes = before - (r.moved.isEmpty() ? 0 : folderBytes(holdingDir));
    r.ok = true;
    return r;
}

QJsonArray scanLeftovers(const QString &home, const QStringList &repositories, const QString &ownRoot)
{
    // Where each tool keeps its worktrees.
    const QList<QPair<QString, QString>> places{
        { QStringLiteral("Codex"), home + QStringLiteral("/.codex/worktrees") },
        { QStringLiteral("OpenCode"), home + QStringLiteral("/.local/share/opencode/worktree") },
        { QStringLiteral("Cursor"), home + QStringLiteral("/.cursor/worktrees") },
        { QStringLiteral("Antigravity"), home + QStringLiteral("/.gemini/antigravity") },
        { QStringLiteral("Antigravity"), home + QStringLiteral("/.gemini/antigravity-cli") },
        { QStringLiteral("Claude Code"), home + QStringLiteral("/.claude/worktrees") }
    };
    QMap<QString, QString> found; // folder -> tool
    QStringList repos = repositories;
    std::function<void(const QString &, const QString &, int)> look = [&](const QString &dir, const QString &tool, int depth) {
        const QFileInfo dotGit(dir + QStringLiteral("/.git"));
        if (dotGit.isFile()) {
            found.insert(QFileInfo(dir).canonicalFilePath(), tool);
            const FolderState s = inspectWorktree(dir);
            if (s.ok && !repos.contains(s.repoRoot))
                repos << s.repoRoot;
            return;
        }
        if (depth <= 0 || dotGit.isDir())
            return;
        for (const QFileInfo &d : QDir(dir).entryInfoList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot | QDir::NoSymLinks))
            look(d.absoluteFilePath(), tool, depth - 1);
    };
    for (const auto &p : places) {
        if (QFileInfo(p.second).isDir())
            look(p.second, p.first, 4);
    }
    for (const QString &repo : std::as_const(repos)) {
        const QString list = QString::fromUtf8(git(repo, { QStringLiteral("worktree"), QStringLiteral("list"), QStringLiteral("--porcelain") }).out);
        for (const QString &line : list.split(QLatin1Char('\n'))) {
            if (!line.startsWith(QLatin1String("worktree ")))
                continue;
            const QString path = QFileInfo(line.mid(9)).canonicalFilePath();
            if (path.isEmpty() || found.contains(path))
                continue;
            found.insert(path, path.contains(QLatin1String("/.claude/worktrees/")) ? QStringLiteral("Claude Code") : QStringLiteral("git"));
        }
    }
    QJsonArray out;
    for (auto it = found.cbegin(); it != found.cend(); ++it) {
        if (it.key().startsWith(ownRoot + QLatin1Char('/')))
            continue;
        const FolderState s = inspectWorktree(it.key());
        if (s.ok && !s.linked)
            continue;
        QString reason = s.error;
        bool onRemote = false;
        if (s.ok) {
            onRemote = !git(it.key(), { QStringLiteral("for-each-ref"), QStringLiteral("--count=1"), QStringLiteral("--contains"), s.head,
                                        QStringLiteral("refs/remotes") }).out.trimmed().isEmpty();
            if (s.locked)
                reason = QStringLiteral("travado pelo git");
            else if (!s.uncommitted.isEmpty())
                reason = QStringLiteral("%1 arquivo(s) não salvo(s)").arg(s.uncommitted.size());
            else if (!onRemote)
                reason = QStringLiteral("o commit não está no GitHub");
            else if (const QString user = processUsing(it.key()); !user.isEmpty())
                reason = QStringLiteral("em uso por %1").arg(user);
        }
        qint64 newest = 0;
        const qint64 bytes = folderBytes(it.key(), &newest);
        out.append(QJsonObject{ { "path", it.key() }, { "tool", it.value() }, { "repository", s.repoRoot }, { "branch", s.branch },
                                { "commit", s.head }, { "bytes", double(bytes) }, { "last_used_ms", double(newest) },
                                { "uncommitted", s.uncommitted.size() }, { "on_remote", onRemote },
                                { "kept_files", QJsonArray::fromStringList(s.unknownIgnored) },
                                { "removable", reason.isEmpty() }, { "reason", reason } });
    }
    return out;
}

QMap<QString, QString> cacheEnvironment(const QString &cacheRoot)
{
    const QMap<QString, QString> tools{
        { QStringLiteral("GOCACHE"), QStringLiteral("go") }, { QStringLiteral("npm_config_cache"), QStringLiteral("npm") },
        { QStringLiteral("YARN_CACHE_FOLDER"), QStringLiteral("yarn") }, { QStringLiteral("npm_config_store_dir"), QStringLiteral("pnpm") },
        { QStringLiteral("BUN_INSTALL_CACHE_DIR"), QStringLiteral("bun") }, { QStringLiteral("PIP_CACHE_DIR"), QStringLiteral("pip") },
        { QStringLiteral("UV_CACHE_DIR"), QStringLiteral("uv") }, { QStringLiteral("CCACHE_DIR"), QStringLiteral("ccache") },
        { QStringLiteral("COMPOSER_CACHE_DIR"), QStringLiteral("composer") }
    };
    QMap<QString, QString> env;
    for (auto it = tools.cbegin(); it != tools.cend(); ++it)
        env.insert(it.key(), cacheRoot + QLatin1Char('/') + it.value());
    return env;
}

QStringList trimCaches(const QString &cacheRoot, qint64 bytesOverLimit)
{
    struct Cache { QString path; qint64 bytes; qint64 newest; };
    QList<Cache> caches;
    for (const QFileInfo &d : QDir(cacheRoot).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
        qint64 newest = 0;
        const qint64 bytes = folderBytes(d.absoluteFilePath(), &newest);
        if (bytes > 0)
            caches.append({ d.absoluteFilePath(), bytes, newest });
    }
    std::sort(caches.begin(), caches.end(), [](const Cache &a, const Cache &b) { return a.newest < b.newest; });
    QStringList removed;
    for (const Cache &c : std::as_const(caches)) {
        if (bytesOverLimit <= 0)
            break;
        if (!processUsing(c.path).isEmpty() || !QDir(c.path).removeRecursively())
            continue;
        bytesOverLimit -= c.bytes;
        removed << QFileInfo(c.path).fileName();
    }
    return removed;
}

QStringList purgeHolding(const QString &holdingRoot, int days)
{
    QStringList removed;
    const qint64 limit = QDateTime::currentMSecsSinceEpoch() - qint64(days) * 86400000;
    for (const QFileInfo &d : QDir(holdingRoot).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
        // The folder name starts with the time of the move: moved files keep their own old dates.
        bool ok = false;
        const qint64 when = d.fileName().section(QLatin1Char('-'), 0, 0).toLongLong(&ok);
        if (ok && when < limit && QDir(d.absoluteFilePath()).removeRecursively())
            removed << d.fileName();
    }
    return removed;
}

} // namespace zabot::workspace
