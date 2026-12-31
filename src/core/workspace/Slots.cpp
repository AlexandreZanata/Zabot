#include "Slots.h"

#include "Cleanup.h"
#include "FolderSync.h"
#include "WorkspaceManager.h"

#include "../goals/Git.h"
#include "../util/Command.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QThread>

#include <cerrno>
#include <limits>

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace zabot::workspace {

using util::CommandResult;
using util::git;

namespace {

QString metaPath(const QString &slot) { return slot + QStringLiteral(".json"); }
QString lockPath(const QString &slot) { return slot + QStringLiteral(".lock"); }

QJsonObject readMeta(const QString &slot)
{
    QFile f(metaPath(slot));
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}

void writeMeta(const QString &slot, const QJsonObject &o)
{
    QSaveFile f(metaPath(slot));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
        f.commit();
    }
}

std::shared_ptr<SlotLock> tryLock(const QString &path)
{
    const int fd = ::open(path.toUtf8().constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0)
        return nullptr;
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
        ::close(fd);
        return nullptr;
    }
    return std::make_shared<SlotLock>(fd);
}

std::shared_ptr<SlotLock> lockExclusive(const QString &path)
{
    const int fd = ::open(path.toUtf8().constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0)
        return nullptr;
    while (::flock(fd, LOCK_EX) != 0) {
        if (errno == EINTR)
            continue;
        ::close(fd);
        return nullptr;
    }
    return std::make_shared<SlotLock>(fd);
}

QString repoWorktreesLock(const QString &slotDir)
{
    return slotDir + QStringLiteral("/.worktrees.lock");
}

bool isWorktree(const QString &path) { return QFileInfo(path + QStringLiteral("/.git")).isFile(); }

// Keeps in a ref whatever the slot has that `savedRev` does not. Returns false when it could not be kept.
bool rescue(const QString &path, const QString &savedRev, QString *ref, QString *error)
{
    const CommandResult head = git(path, { QStringLiteral("rev-parse"), QStringLiteral("HEAD") });
    const CommandResult st = git(path, { QStringLiteral("status"), QStringLiteral("--porcelain"), QStringLiteral("--untracked-files=all") });
    if (!head.ok() || !st.ok()) {
        *error = (head.ok() ? st : head).failure();
        return false;
    }
    bool work = false;
    for (const QByteArray &line : st.out.split('\n'))
        work = work || (!line.isEmpty() && !(line.startsWith("??") && isRebuildable(QString::fromUtf8(line.mid(3)))));
    if (!work && head.text() == savedRev)
        return true;
    // Files left after a commit that already has them (the work was committed without moving HEAD) need no rescue.
    if (!savedRev.isEmpty()) {
        const Snapshot now = snapshotFolder(path, QString(), QStringLiteral("zabot: slot check"), std::numeric_limits<qint64>::max());
        if (now.ok && now.tree == git(path, { QStringLiteral("rev-parse"), savedRev + QStringLiteral("^{tree}") }).text())
            return true;
    }
    *ref = QStringLiteral("refs/zabot/rescue/%1-%2").arg(QFileInfo(path).fileName()).arg(QDateTime::currentMSecsSinceEpoch());
    const Snapshot s = snapshotFolder(path, *ref, QStringLiteral("zabot: work found in a temporary folder"),
                                      std::numeric_limits<qint64>::max());
    if (!s.ok)
        *error = s.error;
    return s.ok;
}

QString waitUntilUnused(const QString &path)
{
    QString user = processUsing(path);
    for (int i = 0; i < 50 && !user.isEmpty(); ++i) {
        QThread::msleep(100);
        user = processUsing(path);
    }
    return user;
}

} // namespace

SlotLock::~SlotLock() { ::close(m_fd); }

QString slotFolder(const QString &root, const QString &repoRoot)
{
    const QString common = QDir(repoRoot).absoluteFilePath(
            git(repoRoot, { QStringLiteral("rev-parse"), QStringLiteral("--git-common-dir") }).text());
    QString name = QFileInfo(repoRoot).fileName().toLower();
    name.replace(QRegularExpression(QStringLiteral("[^a-z0-9._-]+")), QStringLiteral("-"));
    const QString hash = QString::fromLatin1(
            QCryptographicHash::hash(QFileInfo(common).canonicalFilePath().toUtf8(), QCryptographicHash::Sha256).toHex().left(8));
    return root + QLatin1Char('/') + name.left(40) + QLatin1Char('-') + hash;
}

SlotAnswer takeSlot(const SlotRequest &rq)
{
    SlotAnswer a;
    const QString dir = slotFolder(rq.root, rq.repoRoot);
    if (!QDir().mkpath(dir)) {
        a.error = QStringLiteral("Não foi possível criar a pasta %1.").arg(dir);
        return a;
    }
    // A slot that already exists costs little; prefer it to a new one.
    QList<int> order;
    for (int n = 1; n <= qMax(1, rq.maxSlots); ++n)
        isWorktree(dir + QStringLiteral("/zabot-slot-%1").arg(n)) ? order.prepend(n) : order.append(n);
    a.busy = true;
    for (int n : order) {
        const QString path = dir + QStringLiteral("/zabot-slot-%1").arg(n);
        const std::shared_ptr<SlotLock> lock = tryLock(lockPath(path));
        if (!lock)
            continue;
        auto giveUp = [&](const QString &why) {
            a.error = why;
            a.busy = false;
            return a;
        };
        if (isWorktree(path)) {
            WorktreeManager::verifyGitLink(rq.repoRoot, path);
            const QString user = waitUntilUnused(path);
            if (!user.isEmpty())
                return giveUp(QStringLiteral("A pasta temporária ainda está em uso por %1.").arg(user));
            QString err;
            if (!rescue(path, readMeta(path).value("saved_rev").toString(), &a.rescuedRef, &err))
                return giveUp(QStringLiteral("Não foi possível guardar o que havia na pasta temporária: %1").arg(err));
            // Whatever was here is in a ref by now. New files go first: they could be in the way of the checkout.
            for (const QStringList &step : { QStringList{ QStringLiteral("reset"), QStringLiteral("-q"), QStringLiteral("--hard") },
                                             QStringList{ QStringLiteral("clean"), QStringLiteral("-ffdq") },
                                             QStringList{ QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("--detach"), rq.rev },
                                             QStringList{ QStringLiteral("clean"), QStringLiteral("-ffdq") } }) {
                const CommandResult r = git(path, step, 600000);
                if (!r.ok())
                    return giveUp(QStringLiteral("Não foi possível preparar a pasta temporária: %1").arg(r.failure()));
            }
        } else {
            const qint64 free = freeBytes(dir);
            if (free >= 0 && free < rq.minFreeBytes)
                return giveUp(QStringLiteral("Pouco espaço no disco (%1 GB livres). O Zabot não cria pastas novas com menos de %2 GB.")
                                      .arg(double(free) / 1e9, 0, 'f', 1).arg(double(rq.minFreeBytes) / 1e9, 0, 'f', 0));
            if (QFileInfo::exists(path) && !QDir(path).isEmpty()) {
                // Interrupted in the middle of a creation, or not made by Zabot: move it away, never delete it.
                if (!QDir().rename(path, path + QStringLiteral(".old-%1").arg(QDateTime::currentMSecsSinceEpoch())))
                    return giveUp(QStringLiteral("A pasta %1 já existe.").arg(path));
            }
            CommandResult r;
            {
                const std::shared_ptr<SlotLock> repoLock = lockExclusive(repoWorktreesLock(dir));
                if (!repoLock)
                    return giveUp(QStringLiteral("Não foi possível travar a criação de worktrees em %1.").arg(dir));
                git(rq.repoRoot, { QStringLiteral("worktree"), QStringLiteral("prune") });
                r = git(rq.repoRoot, { QStringLiteral("worktree"), QStringLiteral("add"), QStringLiteral("--detach"),
                                       path, rq.rev }, 600000);
            }
            if (!r.ok())
                return giveUp(QStringLiteral("Não foi possível criar a pasta temporária: %1").arg(r.failure()));
        }
        writeMeta(path, { { "repo_root", rq.repoRoot }, { "owner", rq.owner }, { "saved_rev", rq.rev },
                          { "taken_at_ms", QDateTime::currentMSecsSinceEpoch() } });
        a.slot = { path, n, lock };
        a.busy = false;
        return a;
    }
    return a;
}

void releaseSlot(Slot slot, const QString &savedRev)
{
    if (!slot.valid())
        return;
    QJsonObject meta = readMeta(slot.path);
    if (!savedRev.isEmpty())
        meta.insert(QStringLiteral("saved_rev"), savedRev);
    meta.insert(QStringLiteral("owner"), QString());
    meta.insert(QStringLiteral("released_at_ms"), QDateTime::currentMSecsSinceEpoch());
    writeMeta(slot.path, meta); // publish saved_rev/owner before the lock becomes available
    slot.lock.reset();
}

qint64 discardIdleSlot(const QString &path, const QString &holdingDir, QString *error)
{
    const std::shared_ptr<SlotLock> lock = tryLock(lockPath(path));
    if (!lock) {
        *error = QStringLiteral("a pasta está em uso");
        return -1;
    }
    waitUntilUnused(path);
    if (!isWorktree(path)) {
        // Zabot stopped in the middle of an earlier removal, or right after it. The removal only starts when the work is
        // safe; even so, what is left goes to the holding area.
        const QString repo = readMeta(path).value("repo_root").toString();
        if (QFileInfo::exists(path) && !moveAway(path, holdingDir + QLatin1Char('/') + QFileInfo(path).fileName(), error))
            return -1;
        if (!repo.isEmpty()) {
            const QString slotDir = QFileInfo(path).absolutePath();
            const std::shared_ptr<SlotLock> repoLock = lockExclusive(repoWorktreesLock(slotDir));
            if (repoLock)
                git(repo, { QStringLiteral("worktree"), QStringLiteral("prune") });
        }
        QFile::remove(metaPath(path));
        return 0;
    }
    const QString saved = readMeta(path).value("saved_rev").toString();
    WorktreeManager::verifyGitLink(readMeta(path).value("repo_root").toString(), path);
    qint64 freed = -1;
    QString ref;
    if (rescue(path, saved, &ref, error)) {
        // Everything is in git objects now; a clean state lets `git worktree remove` work without --force.
        git(path, { QStringLiteral("reset"), QStringLiteral("-q"), QStringLiteral("--hard") });
        git(path, { QStringLiteral("clean"), QStringLiteral("-ffdq") });
        const std::shared_ptr<SlotLock> repoLock = lockExclusive(repoWorktreesLock(QFileInfo(path).absolutePath()));
        Removal r = removeWorktree(path, holdingDir);
        if (!r.ok && r.reason.startsWith(QStringLiteral("em uso por "))) {
            waitUntilUnused(path);
            r = removeWorktree(path, holdingDir);
        }
        if (r.ok) {
            freed = r.freedBytes;
            QFile::remove(metaPath(path));
        } else {
            *error = r.reason;
        }
    }
    return freed;
}

Removal retireWorktree(const QString &path, const QString &holdingDir, QString *rescuedRef)
{
    Removal r;
    const FolderState state = inspectWorktree(path);
    if (!state.ok || !state.linked || state.locked) {
        r.reason = !state.ok ? state.error : !state.linked ? QStringLiteral("é a pasta principal do repositório")
                                                           : QStringLiteral("o worktree está travado pelo git");
        return r;
    }
    const QString user = waitUntilUnused(path);
    if (!user.isEmpty()) {
        r.reason = QStringLiteral("em uso por %1").arg(user);
        return r;
    }
    // A commit that no ref reaches would be lost together with the worktree's HEAD.
    const CommandResult refs = git(path, { QStringLiteral("for-each-ref"), QStringLiteral("--count=1"), QStringLiteral("--contains"), state.head });
    if (!refs.ok()) {
        r.reason = refs.failure();
        return r;
    }
    if (!rescue(path, refs.text().isEmpty() ? QString() : state.head, rescuedRef, &r.reason))
        return r;
    for (const QStringList &step : { QStringList{ QStringLiteral("reset"), QStringLiteral("-q"), QStringLiteral("--hard") },
                                     QStringList{ QStringLiteral("clean"), QStringLiteral("-ffdq") } }) {
        const CommandResult c = git(path, step, 600000);
        if (!c.ok()) {
            r.reason = c.failure();
            return r;
        }
    }
    return removeWorktree(path, holdingDir);
}

void holdBrokenSlots(const QString &root, const QString &holdingRoot)
{
    QDirIterator it(root, { QStringLiteral("zabot-slot-*.old-*") }, QDir::Dirs | QDir::NoSymLinks, QDirIterator::Subdirectories);
    QStringList found;
    while (it.hasNext())
        found << it.next();
    QString ignored;
    for (const QString &path : std::as_const(found)) {
        if (QFileInfo(path).path().count(QLatin1Char('/')) == QDir::cleanPath(root).count(QLatin1Char('/')) + 1)
            moveAway(path, QStringLiteral("%1/%2-%3").arg(holdingRoot).arg(QDateTime::currentMSecsSinceEpoch()).arg(QFileInfo(path).fileName()), &ignored);
    }
}

QJsonArray listSlots(const QString &root)
{
    QJsonArray out;
    for (const QFileInfo &repo : QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        for (const QFileInfo &s : QDir(repo.absoluteFilePath()).entryInfoList({ QStringLiteral("zabot-slot-*") }, QDir::Dirs | QDir::NoDotAndDotDot)) {
            const bool free = bool(tryLock(lockPath(s.absoluteFilePath())));
            const QJsonObject meta = readMeta(s.absoluteFilePath());
            out.append(QJsonObject{ { "path", s.absoluteFilePath() }, { "repo_root", meta.value("repo_root") },
                                    { "owner", meta.value("owner") }, { "in_use", !free },
                                    { "bytes", double(folderBytes(s.absoluteFilePath())) } });
        }
    }
    return out;
}

} // namespace zabot::workspace
