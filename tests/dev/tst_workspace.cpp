#include "TestRepo.h"

#include "../../src/core/workspace/Cleanup.h"
#include "../../src/core/workspace/FolderSync.h"
#include "../../src/core/workspace/Slots.h"

#include <QProcess>

#include <thread>
#include <utility>
#include <vector>

using namespace zabot::workspace;

// Disposable workspaces (ADR-0023), against real git repositories in temporary folders.
class TstWorkspace : public QObject
{
    Q_OBJECT
private slots:
    void snapshotLeavesTheFolderAlone();
    void snapshotSeesChangesHiddenFromOwnerIndex();
    void mergeKeepsTheOwnersEdits();
    void undoGivesTheFolderBack();
    void deliveryLeavesTheOwnersOldChangesOut();
    void slotsAreReusedAndNothingIsLost();
    void parallelSlotCreationIsSerialized();
    void releasedSlotDoesNotNeedRescue();
    void interruptedRemovalEnds();
    void slotNeedsFreeSpace();
    void removalChecks_data();
    void removalChecks();
    void removalPutsUnknownFilesInHolding();
    void retiredFoldersLoseNothing();
    void remoteCheckAsksTheRemote();
    void scanChangesNothing();
    void cachesGoOldestFirst();
};

namespace {
const RemoteAccess kLocal{ QString(), true };
}

void TstWorkspace::snapshotLeavesTheFolderAlone()
{
    TestRepo r;
    r.write("a.txt", "changed\n");
    r.write("staged.txt", "staged\n");
    r.git({ "add", "staged.txt" });
    r.write("new.txt", "new\n");
    r.write(".env", "SECRET=1\n");
    r.write("huge.bin", QByteArray(4096, 'x'));
    const QString before = r.git({ "status", "--porcelain" });
    const Snapshot s = snapshotFolder(r.path, "refs/zabot/test/one", "snapshot", 1024);
    QVERIFY2(s.ok, qPrintable(s.error));
    QCOMPARE(r.git({ "status", "--porcelain" }), before);
    QCOMPARE(r.git({ "branch", "--list" }), QStringLiteral("* main"));
    QCOMPARE(r.git({ "show", s.commit + ":new.txt" }), QStringLiteral("new"));
    QCOMPARE(r.git({ "show", s.commit + ":staged.txt" }), QStringLiteral("staged"));
    QCOMPARE(s.skipped, QStringList{ "huge.bin" });
    const QString files = r.git({ "ls-tree", "-r", "--name-only", s.commit });
    QVERIFY(!files.contains(".env"));
    QVERIFY(!files.contains("huge.bin"));
}

void TstWorkspace::snapshotSeesChangesHiddenFromOwnerIndex()
{
    TestRepo r;
    r.git({ "update-index", "--assume-unchanged", "a.txt" });
    r.write("a.txt", "ONE\ntwo\nthree\nfour\nfive\nsix\nseven\neight\n");
    const Snapshot s = snapshotFolder(r.path, "refs/zabot/test/one", "snapshot", 1024);
    QVERIFY2(s.ok, qPrintable(s.error));
    QCOMPARE(r.git({ "show", s.commit + ":a.txt" }),
             QStringLiteral("ONE\ntwo\nthree\nfour\nfive\nsix\nseven\neight"));
}

void TstWorkspace::mergeKeepsTheOwnersEdits()
{
    TestRepo r;
    const Snapshot base = snapshotFolder(r.path, QString(), "base");
    // The delegated work: line 8 of a.txt, a new file, b.txt gone.
    const QString side = r.dir.filePath("side");
    r.git({ "worktree", "add", "-q", "--detach", side, base.commit });
    r.write("a.txt", "one\ntwo\nthree\nfour\nfive\nsix\nseven\nEIGHT\n", side);
    r.write("dir/new.txt", "new\n", side);
    QVERIFY(QFile::remove(side + "/b.txt"));
    const Snapshot work = snapshotFolder(side, QString(), "work");
    // Meanwhile somebody edited line 1 in the folder.
    r.write("a.txt", "ONE\ntwo\nthree\nfour\nfive\nsix\nseven\neight\n");

    const FolderChange c = mergeIntoFolder(r.path, base.commit, work.commit, "refs/zabot/test/after", "merged");
    QVERIFY2(c.ok, qPrintable(c.error));
    QCOMPARE(r.read("a.txt"), QByteArray("ONE\ntwo\nthree\nfour\nfive\nsix\nseven\nEIGHT\n"));
    QCOMPARE(r.read("dir/new.txt"), QByteArray("new\n"));
    QVERIFY(!QFileInfo::exists(r.path + "/b.txt"));
    QCOMPARE(c.files.size(), 3);

    // The same line on both sides: nothing is written.
    r.write("a.txt", "mine\ntwo\nthree\nfour\nfive\nsix\nseven\neight\n");
    r.write("a.txt", "theirs\ntwo\nthree\nfour\nfive\nsix\nseven\neight\n", side);
    const Snapshot clash = snapshotFolder(side, QString(), "clash");
    const FolderChange bad = mergeIntoFolder(r.path, base.commit, clash.commit, QString(), "merged");
    QVERIFY(!bad.ok);
    QVERIFY(bad.conflict);
    QVERIFY(r.read("a.txt").startsWith("mine\n"));
}

void TstWorkspace::undoGivesTheFolderBack()
{
    TestRepo r;
    r.write("a.txt", "owner, not committed\n");
    r.write("own.txt", "owner\n");
    const Snapshot before = snapshotFolder(r.path, "refs/zabot/test/base", "before");
    r.write("a.txt", "agent\n");
    r.write("agent.txt", "agent\n");
    QVERIFY(QFile::remove(r.path + "/own.txt"));
    r.write(".env", "KEEP=1\n");
    const FolderChange u = returnFolderTo(r.path, before.commit, "refs/zabot/test/undone");
    QVERIFY2(u.ok, qPrintable(u.error));
    QCOMPARE(r.read("a.txt"), QByteArray("owner, not committed\n"));
    QCOMPARE(r.read("own.txt"), QByteArray("owner\n"));
    QVERIFY(!QFileInfo::exists(r.path + "/agent.txt"));
    QCOMPARE(r.read(".env"), QByteArray("KEEP=1\n"));
    // What was undone can come back.
    QCOMPARE(r.git({ "show", "refs/zabot/test/undone:agent.txt" }), QStringLiteral("agent"));
}

void TstWorkspace::deliveryLeavesTheOwnersOldChangesOut()
{
    TestRepo r;
    r.write("own.txt", "not finished, mine\n");
    r.write("a.txt", "ONE\ntwo\nthree\nfour\nfive\nsix\nseven\neight\n");
    const Snapshot base = snapshotFolder(r.path, "refs/zabot/test/base", "base");
    r.write("a.txt", "ONE\ntwo\nthree\nfour\nfive\nsix\nseven\nEIGHT\n");
    r.write("feature.txt", "feature\n");
    const DeliveryCommit d = buildDelivery(r.path, base.commit, base.head, "feat: feature", "refs/zabot/test");
    QVERIFY2(d.ok, qPrintable(d.error));
    QCOMPARE(d.files, (QStringList{ "a.txt", "feature.txt" }));
    QCOMPARE(r.git({ "show", d.commit + ":a.txt" }), QStringLiteral("one\ntwo\nthree\nfour\nfive\nsix\nseven\nEIGHT"));
    QCOMPARE(r.git({ "log", "-1", "--format=%an", d.commit }), QStringLiteral("Owner"));
    QCOMPARE(d.unpublished, 0);
    QCOMPARE(r.git({ "branch", "--list" }), QStringLiteral("* main"));

    // Work on the very line that the owner had changed cannot be separated.
    r.write("a.txt", "agent\ntwo\nthree\nfour\nfive\nsix\nseven\neight\n");
    const DeliveryCommit mixed = buildDelivery(r.path, base.commit, base.head, "feat", "refs/zabot/test");
    QVERIFY(!mixed.ok);
    QVERIFY(mixed.conflict);
    QVERIFY(buildDelivery(r.path, base.commit, base.head, "feat", "refs/zabot/test", true).ok);

    const Snapshot same = snapshotFolder(r.path, QString(), "same");
    QVERIFY(buildDelivery(r.path, same.commit, same.head, "feat", "refs/zabot/test").nothing);
}

void TstWorkspace::slotsAreReusedAndNothingIsLost()
{
    TestRepo r;
    const QString root = r.dir.filePath("slots");
    SlotRequest rq{ root, r.path, r.git({ "rev-parse", "HEAD" }), "one", 2, 0 };
    SlotAnswer a = takeSlot(rq);
    QVERIFY2(a.slot.valid(), qPrintable(a.error));
    SlotAnswer b = takeSlot(rq);
    QVERIFY(b.slot.valid());
    QVERIFY(a.slot.path != b.slot.path);
    QVERIFY(takeSlot(rq).busy);
    QCOMPARE(r.git({ "branch", "--list" }), QStringLiteral("* main"));

    // Released with work that nobody saved: the next user of the slot finds it clean, and the work is in a ref.
    r.write("lost.txt", "do not lose me\n", a.slot.path);
    r.write("node_modules/x.js", "x\n", a.slot.path);
    const QString path = a.slot.path;
    releaseSlot(std::exchange(a.slot, {}), QString());
    a = takeSlot(rq);
    QCOMPARE(a.slot.path, path);
    QVERIFY(!a.rescuedRef.isEmpty());
    QCOMPARE(r.git({ "show", a.rescuedRef + ":lost.txt" }), QStringLiteral("do not lose me"));
    QVERIFY(!QFileInfo::exists(path + "/lost.txt"));
    QVERIFY(QFileInfo::exists(path + "/node_modules/x.js")); // rebuildable output makes the next task faster

    // Released after its content was committed elsewhere: nothing to rescue.
    r.write("done.txt", "done\n", path);
    const Snapshot saved = snapshotFolder(path, "refs/zabot/test/task", "task");
    releaseSlot(std::exchange(a.slot, {}), saved.commit);
    a = takeSlot(rq);
    QVERIFY2(a.rescuedRef.isEmpty(), qPrintable(a.rescuedRef));
    releaseSlot(std::exchange(a.slot, {}), QString());

    QString err;
    QCOMPARE(discardIdleSlot(b.slot.path, r.dir.filePath("holding"), &err), qint64(-1)); // still held
    releaseSlot(std::exchange(b.slot, {}), QString());
    QVERIFY2(discardIdleSlot(path, r.dir.filePath("holding"), &err) >= 0, qPrintable(err));
    QVERIFY(!QFileInfo::exists(path));
    QCOMPARE(listSlots(root).size(), 1);
}

// Zabot stops in the middle of the removal of a slot, or right after it: the next try gets to the end.
void TstWorkspace::releasedSlotDoesNotNeedRescue()
{
    TestRepo r;
    const QString root = r.dir.filePath("slots");
    const SlotRequest rq{ root, r.path, r.git({ "rev-parse", "HEAD" }), "one", 1, 0 };
    for (int i = 0; i < 20; ++i) {
        SlotAnswer a = takeSlot(rq);
        QVERIFY2(a.slot.valid(), qPrintable(a.error));
        const QString path = a.slot.path;
        r.write("done.txt", QByteArray("done-") + QByteArray::number(i) + "\n", path);
        const Snapshot saved = snapshotFolder(path, QStringLiteral("refs/zabot/test/released-%1").arg(i), "task");
        QVERIFY2(saved.ok, qPrintable(saved.error));
        SlotAnswer b;
        std::thread taker([&]() {
            for (int attempt = 0; attempt < 2000 && !b.slot.valid(); ++attempt) {
                SlotAnswer got = takeSlot(rq);
                if (got.slot.valid())
                    b = std::move(got);
                else
                    std::this_thread::yield();
            }
        });
        releaseSlot(std::exchange(a.slot, {}), saved.commit);
        taker.join();
        QVERIFY(b.slot.valid());
        QVERIFY2(b.rescuedRef.isEmpty(), qPrintable(b.rescuedRef));
        releaseSlot(std::exchange(b.slot, {}), QString());
    }
}

void TstWorkspace::parallelSlotCreationIsSerialized()
{
    TestRepo r;
    const QString root = r.dir.filePath("slots");
    const QString head = r.git({ "rev-parse", "HEAD" });
    const int kThreads = 8;
    for (int round = 0; round < 5; ++round) {
        const QString rootRound = root + QStringLiteral("/r%1").arg(round);
        SlotRequest rq{ rootRound, r.path, head, "parallel", kThreads, 0 };
        std::vector<SlotAnswer> answers(kThreads);
        std::vector<std::thread> threads;
        threads.reserve(kThreads);
        for (int i = 0; i < kThreads; ++i)
            threads.emplace_back([&rq, &answers, i]() { answers[i] = takeSlot(rq); });
        for (std::thread &t : threads)
            t.join();
        int valid = 0;
        for (const SlotAnswer &a : answers) {
            if (a.slot.valid())
                ++valid;
            else
                qWarning("slot creation failed: %s", qPrintable(a.error));
        }
        QCOMPARE(valid, kThreads);
    }
}

void TstWorkspace::interruptedRemovalEnds()
{
    TestRepo r;
    const QString root = r.dir.filePath("workspaces"), holding = r.dir.filePath("holding");
    const SlotRequest rq{ root, r.path, r.git({ "rev-parse", "HEAD" }), "one", 2, 0 };
    for (const bool half : { false, true }) {
        SlotAnswer a = takeSlot(rq);
        QVERIFY2(a.slot.valid(), qPrintable(a.error));
        const QString path = a.slot.path;
        releaseSlot(std::exchange(a.slot, {}), QString());
        QVERIFY(QFile::remove(path + "/.git"));
        if (half)
            r.write("left.txt", "left\n", path);
        else
            QVERIFY(QDir(path).removeRecursively());
        QString err;
        QVERIFY2(discardIdleSlot(path, holding, &err) >= 0, qPrintable(err));
        QVERIFY(!QFileInfo::exists(path));
        QCOMPARE(listSlots(root).size(), 0);
        QCOMPARE(r.git({ "worktree", "list", "--porcelain" }).count("worktree "), 1);
        QCOMPARE(QFileInfo::exists(holding + "/zabot-slot-1/left.txt"), half);
    }
    // What takeSlot() finds in its way is set aside, and then leaves the workspaces folder.
    r.write("work.txt", "x\n", slotFolder(root, r.path) + "/zabot-slot-1");
    SlotAnswer a = takeSlot(rq);
    QVERIFY2(a.slot.valid(), qPrintable(a.error));
    QCOMPARE(listSlots(root).size(), 2);
    holdBrokenSlots(root, holding);
    QCOMPARE(listSlots(root).size(), 1);
    const QStringList kept = QDir(holding).entryList({ "*-zabot-slot-1.old-*" }, QDir::Dirs);
    QCOMPARE(kept.size(), 1);
    QCOMPARE(r.read("work.txt", holding + '/' + kept.first()), QByteArray("x\n"));
}

void TstWorkspace::slotNeedsFreeSpace()
{
    TestRepo r;
    const SlotAnswer a = takeSlot({ r.dir.filePath("slots"), r.path, "HEAD", "one", 2, std::numeric_limits<qint64>::max() });
    QVERIFY(!a.slot.valid());
    QVERIFY(!a.busy);
    QVERIFY(a.error.contains("espaço"));
}

void TstWorkspace::removalChecks_data()
{
    QTest::addColumn<QString>("problem");
    for (const char *p : { "main", "uncommitted", "untracked", "locked", "in use" })
        QTest::newRow(p) << QString::fromLatin1(p);
}

void TstWorkspace::removalChecks()
{
    QFETCH(QString, problem);
    TestRepo r;
    QString wt = r.dir.filePath("wt");
    r.git({ "worktree", "add", "-q", "--detach", wt });
    QProcess user;
    if (problem == "main")
        wt = r.path;
    else if (problem == "uncommitted")
        r.write("a.txt", "changed\n", wt);
    else if (problem == "untracked")
        r.write("new.txt", "new\n", wt);
    else if (problem == "locked")
        r.git({ "worktree", "lock", wt });
    else {
        user.setWorkingDirectory(wt);
        user.start("sleep", { "30" });
        QVERIFY(user.waitForStarted());
    }
    const Removal bad = removeWorktree(wt, r.dir.filePath("holding"));
    QVERIFY(!bad.ok);
    QVERIFY(!bad.reason.isEmpty());
    QVERIFY(QFileInfo::exists(wt + "/a.txt"));
    if (user.state() != QProcess::NotRunning) {
        user.kill();
        user.waitForFinished();
        QVERIFY(removeWorktree(wt, r.dir.filePath("holding")).ok);
    }
}

void TstWorkspace::removalPutsUnknownFilesInHolding()
{
    TestRepo r;
    const QString wt = r.dir.filePath("wt");
    r.git({ "worktree", "add", "-q", "--detach", wt });
    r.write(".env", "KEY=1\n", wt);
    r.write("node_modules/x.js", QByteArray(100000, 'x'), wt);
    const Removal ok = removeWorktree(wt, r.dir.filePath("holding"));
    QVERIFY2(ok.ok, qPrintable(ok.reason));
    QVERIFY(!QFileInfo::exists(wt));
    QCOMPARE(ok.moved, QStringList{ ".env" });
    QCOMPARE(r.read("holding/.env", r.dir.path()), QByteArray("KEY=1\n"));
    QVERIFY(ok.freedBytes > 100000);
    QCOMPARE(r.git({ "worktree", "list" }).count('\n'), 0);
}

void TstWorkspace::retiredFoldersLoseNothing()
{
    TestRepo r;
    const QString wt = r.dir.filePath("wt");
    QString ref;
    // Clean and in a branch: nothing to save.
    r.git({ "worktree", "add", "-q", "--detach", wt });
    Removal done = retireWorktree(wt, r.dir.filePath("holding"), &ref);
    QVERIFY2(done.ok && ref.isEmpty(), qPrintable(done.reason + ref));
    // A commit that no ref has, plus a new file.
    r.git({ "worktree", "add", "-q", "--detach", wt });
    r.write("commit.txt", "1\n", wt);
    r.git({ "-C", wt, "add", "-A" });
    r.git({ "-C", wt, "-c", "user.name=a", "-c", "user.email=a@example.invalid", "commit", "-q", "-m", "x" });
    r.write("new.txt", "2\n", wt);
    done = retireWorktree(wt, r.dir.filePath("holding"), &ref);
    QVERIFY2(done.ok, qPrintable(done.reason));
    QVERIFY(!QFileInfo::exists(wt));
    QCOMPARE(r.git({ "show", ref + ":commit.txt" }).trimmed(), QStringLiteral("1"));
    QCOMPARE(r.git({ "show", ref + ":new.txt" }).trimmed(), QStringLiteral("2"));
    // The main checkout is never a candidate.
    QVERIFY(!retireWorktree(r.path, r.dir.filePath("holding"), &ref).ok);
    QVERIFY(QFileInfo::exists(r.path + "/.git"));
}

void TstWorkspace::remoteCheckAsksTheRemote()
{
    TestRepo r;
    r.write("a.txt", "work\n");
    const Snapshot base = snapshotFolder(r.path, QString(), "x");
    const QString work = base.commit;
    QString branch, err;
    QVERIFY(!remoteHasCommit(r.path, r.remote, work, kLocal, &branch, &err));
    QVERIFY(!err.isEmpty());
    const PushResult p = pushCommit(r.path, r.remote, work, "zabot/work", kLocal);
    QVERIFY2(p.ok, qPrintable(p.error));
    QVERIFY(remoteHasCommit(r.path, r.remote, work, kLocal, &branch, &err));
    QCOMPARE(branch, QStringLiteral("zabot/work"));
    // An older commit is contained in the same branch.
    QVERIFY(remoteHasCommit(r.path, r.remote, r.git({ "rev-parse", "HEAD" }), kLocal));
    QCOMPARE(r.git({ "branch", "--list" }), QStringLiteral("* main"));
    // A folder is only a valid remote when the owner registered it, and a remote that does not answer confirms nothing.
    QVERIFY(!remoteHasCommit(r.path, r.remote, work, {}, nullptr, &err));
    QVERIFY(!remoteHasCommit(r.path, r.dir.filePath("gone.git"), work, kLocal, nullptr, &err));
}

void TstWorkspace::scanChangesNothing()
{
    TestRepo r;
    const QString home = r.dir.filePath("home");
    const QString safe = home + "/.codex/worktrees/1a2b/shop";
    const QString dirty = r.path + "/.claude/worktrees/fix";
    r.git({ "worktree", "add", "-q", "--detach", safe });
    r.git({ "worktree", "add", "-q", "-b", "fix", dirty });
    r.write("work.txt", "work\n", dirty);
    const QString before = r.git({ "worktree", "list" }) + r.git({ "for-each-ref" });
    const QJsonArray items = scanLeftovers(home, { r.path }, r.dir.filePath("slots"));
    QCOMPARE(items.size(), 2);
    for (const QJsonValue &v : items) {
        const QJsonObject o = v.toObject();
        if (o.value("path").toString().endsWith("/shop")) {
            QCOMPARE(o.value("tool").toString(), QStringLiteral("Codex"));
            QVERIFY2(o.value("removable").toBool(), qPrintable(o.value("reason").toString()));
        } else {
            QCOMPARE(o.value("tool").toString(), QStringLiteral("Claude Code"));
            QCOMPARE(o.value("branch").toString(), QStringLiteral("fix"));
            QVERIFY(!o.value("removable").toBool());
        }
        QVERIFY(o.value("bytes").toDouble() > 0);
    }
    QCOMPARE(r.git({ "worktree", "list" }) + r.git({ "for-each-ref" }), before);
    QCOMPARE(r.read("work.txt", dirty), QByteArray("work\n"));
}

void TstWorkspace::cachesGoOldestFirst()
{
    TestRepo r;
    const QString root = r.dir.filePath("cache");
    r.write("npm/x", QByteArray(200000, 'x'), root);
    r.write("go/x", QByteArray(200000, 'x'), root);
    const auto old = zabot::util::runCommand("find", { root + "/go", "-exec", "touch", "-d", "2020-01-01", "{}", "+" }, QString());
    QVERIFY(old.ok());
    QCOMPARE(trimCaches(root, 100000), QStringList{ "go" });
    QVERIFY(QFileInfo::exists(root + "/npm/x"));

    const QString holding = r.dir.filePath("holding");
    r.write("1000-old/.env", "x", holding);
    r.write(QStringLiteral("%1-new/.env").arg(QDateTime::currentMSecsSinceEpoch()), "x", holding);
    r.write("not-ours/.env", "x", holding);
    QCOMPARE(purgeHolding(holding, 7), QStringList{ "1000-old" });
    QCOMPARE(QDir(holding).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(), 2);
}

QTEST_GUILESS_MAIN(TstWorkspace)
#include "tst_workspace.moc"
