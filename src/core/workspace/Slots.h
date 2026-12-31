#pragma once

#include "Cleanup.h"

#include <QJsonArray>
#include <QString>

#include <memory>

namespace zabot::workspace {

// Reusable temporary checkouts (ADR-0023): <root>/<repository>/zabot-slot-N, detached, without a local branch.
// A slot belongs to whoever holds the lock of its .lock file; the kernel frees it if the process dies.
// Every function blocks: call them from a worker thread.

// Closing the last copy frees the slot, even when the owner forgets to release it.
class SlotLock
{
public:
    explicit SlotLock(int fd) : m_fd(fd) {}
    ~SlotLock();
    SlotLock(const SlotLock &) = delete;
    SlotLock &operator=(const SlotLock &) = delete;

private:
    int m_fd;
};

struct Slot {
    QString path;
    int number = 0;
    std::shared_ptr<SlotLock> lock;
    bool valid() const { return bool(lock); }
};

struct SlotRequest {
    QString root;        // <data>/workspaces
    QString repoRoot;
    QString rev;
    QString owner;       // session or task, only for the listing
    int maxSlots = 2;
    qint64 minFreeBytes = 5LL * 1024 * 1024 * 1024;
};

struct SlotAnswer {
    Slot slot;
    bool busy = false;   // all slots of the repository are taken: wait for one to be released
    QString rescuedRef;  // the slot had work that nobody had saved; it is in this ref now
    QString error;
};

QString slotFolder(const QString &root, const QString &repoRoot);
SlotAnswer takeSlot(const SlotRequest &request);
// Gives the slot back. `savedRev` is the commit that already holds its content; anything else is rescued.
void releaseSlot(Slot slot, const QString &savedRev);
// Folders that takeSlot() found in the way and set aside: they go to the holding area, which empties itself.
void holdBrokenSlots(const QString &root, const QString &holdingRoot);
// Removes a slot that nobody holds, when git agrees that nothing would be lost. Returns the freed bytes, or -1.
qint64 discardIdleSlot(const QString &path, const QString &holdingDir, QString *error);
QJsonArray listSlots(const QString &root);
// Removes a worktree that belongs to a run that ended. What no commit or ref has yet goes to `rescuedRef` first, unknown
// ignored files go to `holdingDir`, and nothing is forced: on any doubt the folder stays and `reason` says why.
Removal retireWorktree(const QString &path, const QString &holdingDir, QString *rescuedRef);

} // namespace zabot::workspace
