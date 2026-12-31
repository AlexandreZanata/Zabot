#include "../../src/core/InProcessCore.h"
#include "../../src/core/accounts/AccountEnv.h"
#include "../../src/core/dev/Delivery.h"
#include "../../src/core/dev/DevStore.h"
#include "../../src/core/dev/Github.h"
#include "../../src/core/dev/MemoryClient.h"
#include "../../src/core/goals/Sandbox.h"
#include "TestRepo.h"

#include <QCoreApplication>
#include <QDirIterator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QStandardPaths>

using namespace zabot;

// Dev mode from the outside, through the methods that the screen uses, with fake agents, `gh`, MCP server and memory
// (ADR-0022 to ADR-0026). Everything lives in temporary folders (INV-15).

namespace {

const QString kToken = QStringLiteral("ghp_") + QString(36, QLatin1Char('Z'));

QString json(const QJsonArray &a) { return QString::fromUtf8(QJsonDocument(a).toJson(QJsonDocument::Compact)); }
QString orders(const QJsonArray &steps) { return QStringLiteral("!do ") + json(steps); }
// Not a QJsonArray: with a single step, its constructor would copy instead of nesting.
QString order(std::initializer_list<QJsonArray> steps)
{
    QJsonArray all;
    for (const QJsonArray &step : steps)
        all.append(step);
    return orders(all);
}

struct Answer {
    bool ok = false;
    QJsonObject r;
    QString error;
};

} // namespace

// One Zabot with its own home folder, programs and repository.
// The same agent in the two roles that a team must have.
QJsonArray crew(QJsonObject who, QJsonArray more = {})
{
    for (const char *role : { "orchestrator", "heavy" }) {
        who.insert("role", role);
        more.append(who);
    }
    return more;
}

struct Bench {
    QTemporaryDir dir;
    TestRepo repo;
    QString home = dir.filePath(QStringLiteral("home"));
    QString bin = home + QStringLiteral("/.local/bin");
    QString data = dir.filePath(QStringLiteral("data"));
    QByteArray oldHome = qgetenv("HOME"), oldPath = qgetenv("PATH");
    std::unique_ptr<core::InProcessCore> core;
    QStringList events;
    QString project;

    Bench()
    {
        for (const QString &d : { home, bin, data })
            QDir().mkpath(d);
        program("fake_dev_agent.py", "opencode");
        program("fake_dev_agent.py", "gemini");
        program("fake_dev_agent.py", "agy");
        program("fake_gh.py", "gh");
        program("fake_memory.py", "ai-memory");
        text(bin + "/token", kToken);
        qputenv("HOME", home.toUtf8());
        qputenv("PATH", bin.toUtf8() + ":/usr/local/bin:/usr/bin:/bin"); // not the developer's own shims
        qputenv("ZABOT_ALLOW_PLAINTEXT_VAULT", "1");
        qputenv("ZABOT_RUNTIMES_DIR", home.toUtf8());
        qunsetenv("ZABOT_TEST_MEMORY_PROGRAM");
        qunsetenv("ZABOT_TEST_GITHUB_MCP_URL");
        for (const char *v : { "XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "XDG_STATE_HOME" })
            qunsetenv(v);
        open();
    }
    ~Bench()
    {
        if (QTest::currentTestFailed()) // what the sessions said, for whoever reads the log
            qWarning("%s", qPrintable(QString::fromUtf8(QJsonDocument(sql("SELECT session_id, role, text FROM dv_messages")).toJson()).right(4000)));
        if (QTest::currentTestFailed()) {
            QDirIterator logs(data + "/dev/sessions", { "*.log" }, QDir::Files, QDirIterator::Subdirectories);
            while (logs.hasNext())
                qWarning("%s", qPrintable(readFile(logs.next()).right(1500)));
        }
        core.reset();
        qputenv("HOME", oldHome);
        qputenv("PATH", oldPath);
    }
    void program(const char *source, const char *name) const
    {
        const QString to = bin + '/' + name;
        QFile::copy(QStringLiteral(ZABOT_SOURCE_DIR "/tests/fakes/") + source, to);
        QFile::setPermissions(to, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    }
    static void text(const QString &path, const QString &t)
    {
        QFile f(path);
        QVERIFY2(f.open(QIODevice::WriteOnly | QIODevice::Truncate), qPrintable(path));
        f.write(t.toUtf8());
    }
    static QString readFile(const QString &path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    }
    void open()
    {
        core.reset();
        core = std::make_unique<core::InProcessCore>();
        QString error;
        QVERIFY2(core->init(data, QString(), dir.filePath(QStringLiteral("no-policy")), &error), qPrintable(error));
        QObject::connect(core.get(), &core::CoreApi::eventReceived, core.get(), [this](const QJsonObject &e) { events << e.value("type").toString(); });
    }
    Answer ask(const QString &method, const QJsonObject &p = {}, int ms = 30000) const
    {
        Answer a;
        bool done = false;
        core->call(method, p, [&](bool ok, const QJsonObject &r, int, const QString &e) { a = { ok, r, e }; done = true; });
        if (!QTest::qWaitFor([&]() { return done; }, ms))
            a.error = method + QStringLiteral(": no answer");
        return a;
    }
    void addProject(bool allowWrite = true)
    {
        const Answer a = ask("projects/add", { { "path", repo.path }, { "allow_write", allowWrite } });
        QVERIFY2(a.ok, qPrintable(a.error));
        project = a.r.value("project_id").toString();
        QVERIFY(!project.isEmpty());
        // The tests' remote is a folder, which the owner points to.
        QVERIFY(ask("projects/update", { { "project_id", project }, { "remote_url", repo.remote } }).ok);
    }
    void team(const QJsonArray &entries = crew({ { "agent", "opencode" } })) const
    {
        const Answer a = ask("team/set", { { "scope", "global" }, { "entries", entries } });
        QVERIFY2(a.ok, qPrintable(a.error));
    }
    QString session(const QString &mode = QStringLiteral("project")) const
    {
        return ask("sessions/open", { { "project_id", project }, { "mode", mode } }).r.value("session_id").toString();
    }
    QJsonObject get(const QString &id) const { return ask("sessions/get", { { "session_id", id } }).r; }
    QString state(const QString &id) const { return get(id).value("session").toObject().value("state").toString(); }
    QJsonObject row(const QString &id) const { return get(id).value("session").toObject(); }
    bool settled(const QString &id, int ms = 40000) const
    {
        return QTest::qWaitFor([&]() { const QString now = state(id); return now == "idle" || now == "waiting" || now == "held"; }, ms);
    }
    // Sends and waits for the end of the turn. The answer is the last message.
    QString say(const QString &id, const QString &what) const
    {
        const Answer a = ask("sessions/send", { { "session_id", id }, { "text", what } });
        if (!a.ok)
            return a.error;
        if (!settled(id))
            return QStringLiteral("(the turn did not end)");
        return last(id);
    }
    QString last(const QString &id, const QString &role = QString()) const
    {
        QString found;
        for (const QJsonValue &m : get(id).value("messages").toArray()) {
            if (role.isEmpty() || m.toObject().value("role").toString() == role)
                found = m.toObject().value("text").toString();
        }
        return found;
    }
    QStringList branches() const { return repo.git({ "for-each-ref", "--format=%(refname:short)", "refs/heads" }).split('\n', Qt::SkipEmptyParts); }
    int slotFolders() const
    {
        int n = 0;
        for (const QString &r : QDir(data + "/workspaces").entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            n += int(QDir(data + "/workspaces/" + r).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size());
        return n;
    }
    QJsonArray sql(const QString &query) const
    {
        store::Database db;
        QString e;
        if (!db.open(data + "/zabot.db", true, false, &e))
            return {};
        dev::DevStore reader(core->writer());
        return reader.rows(query);
    }
};

class TstSession : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void projectsAreCheckedBeforeTheyAreAdded();
    void worksInTheProjectFolder();
    void conversationContinues();
    void withoutPermissionItWorksInACopy();
    void twoSessionsAtTheSameTime();
    void readOnlySessionChangesNothing();
    void deliversFromTheProjectFolder();
    void deliversFromACopyAndDeletesIt();
    void deliveryGoesOnAfterAStop();
    void everyCheckKeepsTheFolder();
    void twentyTasksLeaveNothingBehind();
    void agentAsksToDeliver();
    void githubIsPinnedToTheProject();
    void githubServer();
    void memoryIsSharedAndClean();
    void realMemory();
    void restartKeepsTheWork();
    void spacesSeparateLogins();
    void antigravityNeedsASpace();
    void modelsOfEachAgent();
    void choicesReachTheAgent();
    void agentsFindTheNameServers();
    void teamNeedsTwoRoles();
    void olderDatabaseKeepsItsTeam();
    void diskScanAndClean();
};

void TstSession::initTestCase()
{
    if (!goals::sandbox::available())
        QSKIP("bwrap is not available");
    if (QStandardPaths::findExecutable("python3").isEmpty())
        QSKIP("python3 is not available");
}

void TstSession::projectsAreCheckedBeforeTheyAreAdded()
{
    Bench b;
    QDir().mkpath(b.home + "/.ssh/keys");
    for (const QString &bad : { b.home, b.dir.path(), QStringLiteral("/"), b.data, b.home + "/.ssh/keys", b.home + "/missing" })
        QVERIFY2(!b.ask("projects/add", { { "path", bad }, { "init", true } }).ok, qPrintable(bad));

    const QString plain = b.home + "/plain";
    QDir().mkpath(plain);
    Answer a = b.ask("projects/add", { { "path", plain } });
    QVERIFY(!a.ok);
    QVERIFY(a.r.value("needs_init").toBool());
    QVERIFY(!QFileInfo::exists(plain + "/.git"));
    a = b.ask("projects/add", { { "path", plain }, { "init", true } });
    QVERIFY2(a.ok, qPrintable(a.error));

    // A folder inside a repository is the repository; twice is still one project.
    b.repo.write("sub/x.txt", "x");
    QCOMPARE(b.ask("projects/add", { { "path", b.repo.path + "/sub" } }).r.value("root_path").toString(), QFileInfo(b.repo.path).canonicalFilePath());
    QVERIFY(b.ask("projects/add", { { "path", b.repo.path } }).ok);
    QCOMPARE(b.ask("projects/list").r.value("projects").toArray().size(), 2);

    // Removing takes it from the list only.
    const QString id = b.ask("projects/add", { { "path", plain } }).r.value("project_id").toString();
    QVERIFY(b.ask("projects/remove", { { "project_id", id } }).ok);
    QCOMPARE(b.ask("projects/list").r.value("projects").toArray().size(), 1);
    QVERIFY(QFileInfo::exists(plain + "/.git"));
    // On GitHub only: no folder yet.
    a = b.ask("projects/add", { { "github_repo", "acme/shop" } });
    QCOMPARE(a.r.value("state").toString(), QStringLiteral("remote"));
}

void TstSession::worksInTheProjectFolder()
{
    Bench b;
    b.addProject();
    const QString id = b.session();
    // Without a team it says what is missing.
    QVERIFY(b.say(id, "oi").contains("equipe"));
    b.team();
    b.repo.write("a.txt", "one\ntwo\nthree\nfour\nfive\nsix\nseven\nowner's eight\n"); // not committed
    const QByteArray index = b.repo.git({ "status", "--porcelain" }).toUtf8();
    QCOMPARE(b.say(id, order({ QJsonArray{ "write", "novo.txt", "novo\n" }, QJsonArray{ "say", "pronto" } })), QStringLiteral("pronto"));
    QCOMPARE(b.repo.read("novo.txt"), QByteArray("novo\n"));
    QCOMPARE(b.repo.read("a.txt").right(14), QByteArray("owner's eight\n"));
    QCOMPARE(b.branches(), QStringList{ "main" });
    QCOMPARE(b.slotFolders(), 0);
    QVERIFY(!index.isEmpty());

    // Only the agent's file counts as a change of the session.
    QJsonArray files = b.ask("sessions/changes", { { "session_id", id } }).r.value("files").toArray();
    QCOMPARE(files.size(), 1);
    QCOMPARE(files.first().toObject().value("path").toString(), QStringLiteral("novo.txt"));
    QVERIFY(b.ask("sessions/diff", { { "session_id", id }, { "path", "novo.txt" } }).r.value("diff").toString().contains("+novo"));

    // .git is out of reach, and so is the rest of the home folder.
    const QString out = b.say(id, order({ QJsonArray{ "sh", "echo x >> .git/config; echo x > ../fora.txt; ls ~ | wc -l" } }));
    QVERIFY2(!QFileInfo::exists(b.repo.dir.filePath("fora.txt")), qPrintable(out));
    QVERIFY(!b.repo.read(".git/config").contains("\nx\n"));

    QVERIFY(b.ask("sessions/undo", { { "session_id", id }, { "turn", 0 } }).ok);
    QVERIFY(!QFileInfo::exists(b.repo.path + "/novo.txt"));
    QCOMPARE(b.repo.read("a.txt").right(14), QByteArray("owner's eight\n"));
}

void TstSession::conversationContinues()
{
    Bench b;
    b.addProject();
    b.team();
    const QString id = b.session();
    QCOMPARE(b.say(id, "Trocar o texto do botão"), QStringLiteral("ok"));
    QCOMPARE(b.row(id).value("title").toString(), QStringLiteral("Trocar o texto do botão"));
    QCOMPARE(b.say(id, "e agora?"), QStringLiteral("ok"));
    QCOMPARE(b.row(id).value("turns").toInt(), 2);
    const QJsonObject used = b.ask("sessions/get", { { "session_id", id } }).r.value("usage").toArray().first().toObject();
    QCOMPARE(used.value("agent").toString(), QStringLiteral("opencode"));
    QCOMPARE(used.value("turns").toInt(), 2);
    QCOMPARE(used.value("tokens").toInt(), 240);

    // Written during the turn: it joins the conversation, nothing is lost.
    QVERIFY(b.ask("sessions/send", { { "session_id", id }, { "text", order({ QJsonArray{ "sleep", 0.5 }, QJsonArray{ "say", "primeiro" } }) } }).ok);
    QVERIFY(b.ask("sessions/send", { { "session_id", id }, { "text", order({ QJsonArray{ "say", "segundo" } }) } }).ok);
    QTRY_COMPARE_WITH_TIMEOUT(b.last(id, "assistant"), QStringLiteral("segundo"), 20000);
    QVERIFY(b.settled(id));

    // Stop ends the turn and keeps the session.
    QVERIFY(b.ask("sessions/send", { { "session_id", id }, { "text", order({ QJsonArray{ "hang" } }) } }).ok);
    QTRY_COMPARE_WITH_TIMEOUT(b.state(id), QStringLiteral("working"), 10000);
    QTest::qWait(300);
    QVERIFY(b.ask("sessions/stop", { { "session_id", id } }).ok);
    QVERIFY(b.settled(id, 20000));
    QCOMPARE(b.say(id, "continua"), QStringLiteral("ok"));

    // Another run of Zabot: the agent is new and reads what was said.
    b.open();
    const QString seen = b.say(id, order({ QJsonArray{ "prompt" } }));
    QVERIFY2(seen.contains("Trocar o texto do botão"), qPrintable(seen.right(1500)));
}

void TstSession::withoutPermissionItWorksInACopy()
{
    Bench b;
    b.addProject(false);
    b.team();
    const QString id = b.session();
    b.say(id, order({ QJsonArray{ "write", "novo.txt", "novo\n" } }));
    QVERIFY(!QFileInfo::exists(b.repo.path + "/novo.txt"));
    QCOMPARE(b.row(id).value("folder_kind").toString(), QStringLiteral("temporary"));
    QCOMPARE(b.ask("sessions/changes", { { "session_id", id } }).r.value("files").toArray().size(), 1);
    // Closing asks before it throws work away, and the last state stays in a ref.
    const Answer a = b.ask("sessions/close", { { "session_id", id } });
    QVERIFY(!a.ok && a.r.value("needs_discard").toBool());
    const Answer closed = b.ask("sessions/close", { { "session_id", id }, { "discard", true } });
    QVERIFY2(closed.ok, qPrintable(closed.error));
    QCOMPARE(b.slotFolders(), 0);
    QCOMPARE(b.repo.git({ "show", closed.r.value("kept_in").toString() + "/closed:novo.txt" }), QStringLiteral("novo"));
}

void TstSession::twoSessionsAtTheSameTime()
{
    Bench b;
    b.addProject();
    b.team();
    const QString one = b.session(), two = b.session();
    const QJsonArray slow{ QJsonArray{ "write", "um.txt", "1" }, QJsonArray{ "sleep", 1.5 }, QJsonArray{ "say", "fim um" } };
    QVERIFY(b.ask("sessions/send", { { "session_id", one }, { "text", orders(slow) } }).ok);
    QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(b.repo.path + "/um.txt"), 20000);
    QCOMPARE(b.say(two, order({ QJsonArray{ "write", "dois.txt", "2" }, QJsonArray{ "say", "fim dois" } })), QStringLiteral("fim dois"));
    QCOMPARE(b.state(one), QStringLiteral("working")); // the second one did not wait
    QCOMPARE(b.row(two).value("folder_kind").toString(), QStringLiteral("temporary"));
    QVERIFY(!QFileInfo::exists(b.repo.path + "/dois.txt"));
    QVERIFY(b.settled(one));
    QCOMPARE(b.last(one, "assistant"), QStringLiteral("fim um"));
    // A session that ends without changes frees the project folder for the next one.
    QCOMPARE(b.row(one).value("folder_kind").toString(), QStringLiteral("project"));
}

void TstSession::readOnlySessionChangesNothing()
{
    Bench b;
    b.addProject();
    b.team();
    const QString id = b.session("readonly");
    const QString out = b.say(id, order({ QJsonArray{ "write", "novo.txt", "x" }, QJsonArray{ "sh", "cat b.txt; echo y > b.txt" } }));
    QVERIFY2(out.contains("não escrevi novo.txt"), qPrintable(out));
    QVERIFY(out.contains("b\n"));
    QCOMPARE(b.repo.read("b.txt"), QByteArray("b\n"));
}

void TstSession::deliversFromTheProjectFolder()
{
    Bench b;
    b.addProject();
    b.team();
    b.repo.write("a.txt", "one\ntwo\nthree\nfour\nfive\nsix\nseven\nowner's eight\n");
    const QString head = b.repo.git({ "rev-parse", "HEAD" });
    const QString id = b.session();
    b.say(id, order({ QJsonArray{ "write", "novo.txt", "novo\n" }, QJsonArray{ "sh", "sed -i s/one/ONE/ a.txt" } }));
    const Answer a = b.ask("sessions/deliver", { { "session_id", id }, { "title", "Botão novo" }, { "summary", "Troca o botão." } });
    QVERIFY2(a.ok, qPrintable(a.error));
    const QString branch = a.r.value("branch").toString(), commit = a.r.value("commit").toString();
    QVERIFY(branch.startsWith("zabot/botao-novo-"));
    QVERIFY(b.settled(id));

    // On the remote: the agent's work without the owner's pending line.
    QCOMPARE(b.repo.git({ "rev-parse", branch }, b.repo.remote), commit);
    const QString delivered = b.repo.git({ "show", commit + ":a.txt" }, b.repo.remote);
    QVERIFY(delivered.startsWith("ONE") && delivered.endsWith("eight") && !delivered.contains("owner"));
    // Here: nothing moved, no branch was made, and the owner's line is still pending.
    QCOMPARE(b.repo.git({ "rev-parse", "HEAD" }), head);
    QCOMPARE(b.branches(), QStringList{ "main" });
    QVERIFY(b.repo.read("a.txt").contains("owner's eight"));

    const QJsonObject receipt = b.ask("disk/status").r.value("receipts").toArray().first().toObject();
    QCOMPARE(receipt.value("commit_sha").toString(), commit);
    QVERIFY(receipt.value("cleaned_at_ms").toDouble() > 0);
    // Without the memory installed, the page is a file that will be imported later.
    const QString page = Bench::readFile(receipt.value("memory_page").toString());
    QVERIFY2(page.contains("Botão novo") && page.contains(commit) && page.contains("novo.txt"), qPrintable(page));
    QTRY_VERIFY(b.events.contains("workspaces.cleaned"));
    QVERIFY(b.events.indexOf("workspaces.delivered") < b.events.indexOf("workspaces.receipt_written"));
    QVERIFY(b.events.indexOf("workspaces.receipt_written") < b.events.indexOf("workspaces.cleaned"));

    // More work in the same session goes to the same branch, on top of the first.
    b.say(id, order({ QJsonArray{ "write", "outro.txt", "mais\n" } }));
    const Answer again = b.ask("sessions/deliver", { { "session_id", id }, { "title", "Mais" } });
    QVERIFY2(again.ok, qPrintable(again.error));
    QCOMPARE(again.r.value("branch").toString(), branch);
    QCOMPARE(again.r.value("unpublished").toInt(), 0); // the first delivery is not a commit "of the owner"
    QCOMPARE(b.repo.git({ "rev-parse", branch + "^" }, b.repo.remote), commit);
    QVERIFY(b.settled(id));
    QVERIFY(!b.ask("sessions/deliver", { { "session_id", id } }).ok); // nothing new
}

void TstSession::deliversFromACopyAndDeletesIt()
{
    Bench b;
    qputenv("ZABOT_TEST_MEMORY_PROGRAM", (b.bin + "/ai-memory").toUtf8());
    b.open();
    b.addProject();
    b.team(crew({ { "agent", "opencode" } }, { QJsonObject{ { "role", "memory" }, { "agent", "gemini" } } }));
    const QString id = b.session("temporary");
    // `.env` is ignored by git and is not build output: it must not disappear with the folder.
    b.say(id, order({ QJsonArray{ "write", "novo.txt", "novo\n" }, QJsonArray{ "write", ".env", "LOCAL=1\n" }, QJsonArray{ "write", "node_modules/x/y.js", "0" } }));
    QCOMPARE(b.slotFolders(), 1);
    const Answer a = b.ask("sessions/deliver", { { "session_id", id }, { "title", "Pela cópia" } });
    QVERIFY2(a.ok, qPrintable(a.error));
    QVERIFY(b.settled(id));
    QCOMPARE(b.slotFolders(), 0);
    QCOMPARE(b.repo.git({ "worktree", "list", "--porcelain" }).count("worktree "), 1);
    QCOMPARE(b.branches(), QStringList{ "main" });
    QVERIFY(!QFileInfo::exists(b.repo.path + "/novo.txt"));
    QCOMPARE(b.repo.git({ "show", a.r.value("commit").toString() + ":novo.txt" }, b.repo.remote), QStringLiteral("novo"));
    // The page came from the agent with the memory role, and names the commit.
    const QJsonObject receipt = b.ask("disk/status").r.value("receipts").toArray().first().toObject();
    const QJsonObject page = b.ask("memory/read", { { "project_id", b.project }, { "path", receipt.value("memory_page") } }).r;
    QVERIFY2(page.value("body").toString().contains("Registro do agente"), qPrintable(QJsonDocument(page).toJson()));
    QVERIFY(page.value("body").toString().contains(a.r.value("commit").toString()));
    QVERIFY(receipt.value("freed_bytes").toDouble() > 0);
    // The unknown ignored file waits in the holding area.
    QString found;
    QDirIterator it(b.data + "/holding", { ".env" }, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext())
        found = Bench::readFile(it.next());
    QCOMPARE(found, QStringLiteral("LOCAL=1\n"));

    // The same session goes on, on top of what it delivered.
    QVERIFY(b.say(id, order({ QJsonArray{ "sh", "cat novo.txt" } })).contains("novo"));

    // The receipt opens the work again after the session is closed and git has forgotten the commit here.
    QVERIFY(b.ask("sessions/close", { { "session_id", id }, { "discard", true } }).ok);
    QCOMPARE(b.slotFolders(), 0);
    const QString commit = a.r.value("commit").toString();
    const auto forgotten = [&]() { // again until the workspace, removed in the background, no longer points to the commit
        b.repo.git({ "worktree", "prune", "--expire=now" });
        for (const QString &ref : b.repo.git({ "for-each-ref", "--format=%(refname)", "refs/zabot", "refs/remotes/origin/zabot" }).split('\n', Qt::SkipEmptyParts))
            b.repo.git({ "update-ref", "-d", ref });
        b.repo.git({ "reflog", "expire", "--expire=now", "--expire-unreachable=now", "--all" });
        b.repo.git({ "repack", "-a", "-d", "-q" });
        b.repo.git({ "prune" });
        return b.repo.git({ "cat-file", "-t", commit }) != "commit";
    };
    const bool gone = QTest::qWaitFor(forgotten, 15000);
    QVERIFY2(gone, qPrintable(QStringLiteral("commit=%1 still exists\nversion=%2\nrefs=%3\nworktrees=%4\nrev-list=%5\npacks=%6")
                                      .arg(commit,
                                           b.repo.git({ "--version" }),
                                           b.repo.git({ "for-each-ref" }),
                                           b.repo.git({ "worktree", "list", "--porcelain" }),
                                           b.repo.git({ "rev-list", "--all", "--reflog", "--oneline" }),
                                           QDir(b.repo.path + "/.git/objects/pack").entryList(QDir::Files).join(','))));
    const Answer again = b.ask("sessions/reopen", { { "receipt_id", receipt.value("receipt_id") } });
    QVERIFY2(again.ok, qPrintable(again.error));
    const QString next = again.r.value("session_id").toString();
    QVERIFY(next != id);
    QVERIFY(b.say(next, order({ QJsonArray{ "sh", "cat novo.txt" }, QJsonArray{ "write", "novo.txt", "outro\n" } })).contains("novo"));
    const Answer more = b.ask("sessions/deliver", { { "session_id", next }, { "title", "Continuação" } });
    QVERIFY2(more.ok, qPrintable(more.error));
    QCOMPARE(more.r.value("branch").toString(), a.r.value("branch").toString());
    QCOMPARE(b.repo.git({ "rev-parse", more.r.value("commit").toString() + "^" }, b.repo.remote), commit);
    QVERIFY(b.settled(next));
}

// Zabot stops right after GitHub took the commit, before noting it down. The next delivery goes on from that commit.
void TstSession::deliveryGoesOnAfterAStop()
{
    Bench b;
    b.addProject();
    b.team();
    for (const bool workedOn : { false, true }) {
        const QString id = b.session("temporary");
        b.say(id, order({ QJsonArray{ "write", "obra.txt", workedOn ? "um\n" : "só um\n" } })); // two equal commits would be one
        const QJsonObject r = b.sql("SELECT folder, base_snapshot, base_head FROM dv_sessions WHERE session_id = '" + id + "'").first().toObject();
        dev::DeliveryRequest rq;
        rq.folder = r.value("folder").toString();
        rq.temporaryFolder = true;
        rq.base = r.value("base_snapshot").toString();
        rq.previousCommit = r.value("base_head").toString();
        rq.refPrefix = "refs/zabot/dev/" + id;
        rq.title = "Primeiro título";
        rq.branch = dev::branchName(rq.title, id.right(6));
        rq.remote = b.repo.remote;
        rq.allowLocalRemote = true;
        const dev::DeliveryResult first = dev::deliver(rq);
        QVERIFY2(first.ok, qPrintable(first.error));

        if (workedOn) // the same line again: no conflict with what was already sent
            b.say(id, order({ QJsonArray{ "write", "obra.txt", "dois\n" } }));
        const Answer a = b.ask("sessions/deliver", { { "session_id", id }, { "title", "Outro título" } });
        QVERIFY2(a.ok, qPrintable(a.error));
        QCOMPARE(a.r.value("branch").toString(), rq.branch);
        QCOMPARE(a.r.value("files").toArray(), QJsonArray{ "obra.txt" });
        const QString commit = a.r.value("commit").toString();
        QCOMPARE(commit == first.commit, !workedOn);
        if (workedOn)
            QCOMPARE(b.repo.git({ "rev-parse", commit + "^" }, b.repo.remote), first.commit);
        QCOMPARE(b.repo.git({ "show", rq.branch + ":obra.txt" }, b.repo.remote), workedOn ? QStringLiteral("dois") : QStringLiteral("só um"));
        QVERIFY(b.settled(id));
        QCOMPARE(b.state(id), QStringLiteral("idle"));
        QCOMPARE(b.slotFolders(), 0);
        const QJsonObject receipt = b.ask("disk/status").r.value("receipts").toArray().first().toObject();
        QCOMPARE(receipt.value("commit_sha").toString(), commit);
        QVERIFY(receipt.value("cleaned_at_ms").toDouble() > 0);
        // With nothing new after it, there is nothing to deliver.
        QVERIFY(!b.ask("sessions/deliver", { { "session_id", id } }).ok);
    }
}

void TstSession::everyCheckKeepsTheFolder()
{
    Bench b;
    qputenv("ZABOT_TEST_MEMORY_PROGRAM", (b.bin + "/ai-memory").toUtf8());
    b.open();
    b.addProject();
    b.team();
    const QString id = b.session("temporary");
    b.say(id, order({ QJsonArray{ "write", "novo.txt", "novo\n" } }));
    const QString folder = b.row(id).value("folder").toString();
    auto kept = [&]() { return QFileInfo::exists(folder + "/novo.txt"); };
    QVERIFY(kept());

    // 1. The push fails.
    QVERIFY(QDir().rename(b.repo.remote, b.repo.remote + ".away"));
    QVERIFY(!b.ask("sessions/deliver", { { "session_id", id } }).ok);
    QVERIFY(b.settled(id) && kept());
    QVERIFY(QDir().rename(b.repo.remote + ".away", b.repo.remote));

    // 2. The remote accepts and does not keep the commit.
    Bench::text(b.repo.remote + "/hooks/post-receive", "#!/bin/sh\nwhile read a b ref; do git update-ref -d $ref; done\n");
    QFile::setPermissions(b.repo.remote + "/hooks/post-receive", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    QVERIFY(!b.ask("sessions/deliver", { { "session_id", id } }).ok);
    QVERIFY(b.settled(id) && kept());
    QVERIFY(QFile::remove(b.repo.remote + "/hooks/post-receive"));

    // 3. The memory stores something else: the code is on the remote, and the folder waits.
    Bench::text(b.bin + "/mode", "lossy");
    QVERIFY(b.ask("sessions/deliver", { { "session_id", id }, { "title", "Espera" } }).ok);
    QTRY_COMPARE_WITH_TIMEOUT(b.state(id), QStringLiteral("held"), 20000);
    QVERIFY(kept());
    QCOMPARE(b.ask("disk/status").r.value("receipts").toArray().size(), 0);
    QCOMPARE(b.ask("disk/status").r.value("held").toArray().size(), 1);

    // 4. Zabot is closed there. With the memory back, the next start ends the delivery by itself.
    QVERIFY(QFile::remove(b.bin + "/mode"));
    b.open();
    QTRY_COMPARE_WITH_TIMEOUT(b.state(id), QStringLiteral("idle"), 25000);
    QCOMPARE(b.ask("disk/status").r.value("receipts").toArray().size(), 1);
    QVERIFY(!kept());

    // 5. Somebody uses the folder.
    b.say(id, order({ QJsonArray{ "write", "mais.txt", "mais\n" } }));
    const QString again = b.row(id).value("folder").toString();
    QProcess shell;
    shell.setWorkingDirectory(again);
    shell.start("sleep", { "60" });
    QVERIFY(shell.waitForStarted());
    QVERIFY(b.ask("sessions/deliver", { { "session_id", id }, { "title", "Em uso" } }).ok);
    QVERIFY(b.settled(id));
    QVERIFY(QFileInfo::exists(again + "/mais.txt"));
    QVERIFY2(b.row(id).value("state_reason").toString().contains("sleep"), qPrintable(b.row(id).value("state_reason").toString()));
    QCOMPARE(b.state(id), QStringLiteral("held"));
    // Free again: the next start (or the look of every minute) finishes with the same receipt.
    shell.kill();
    shell.waitForFinished();
    b.open();
    QVERIFY2(QTest::qWaitFor([&]() { return !QFileInfo::exists(again); }, 8000), qPrintable(QJsonDocument(b.row(id)).toJson() + QJsonDocument(b.ask("disk/status").r).toJson()));
    QTRY_COMPARE_WITH_TIMEOUT(b.state(id), QStringLiteral("idle"), 5000);
    QCOMPARE(b.sql("SELECT * FROM ws_receipts WHERE cleaned_at_ms IS NULL").size(), 0);
    QCOMPARE(b.sql("SELECT * FROM ws_receipts").size(), 2);
}

void TstSession::twentyTasksLeaveNothingBehind()
{
    Bench b;
    b.addProject();
    b.team(crew({ { "agent", "opencode" } }, { QJsonObject{ { "role", "implement" }, { "agent", "gemini" } } }));
    const QString id = b.session();
    QJsonArray steps;
    for (int n = 0; n < 20; ++n) {
        const QString work = order({ QJsonArray{ "write", QString("tarefa-%1.txt").arg(n), QString::number(n) }, QJsonArray{ "say", "feito" } });
        steps << QJsonArray{ "tool", "task_create", QJsonObject{ { "title", QString("Tarefa %1").arg(n) }, { "role", "implement" }, { "prompt", work }, { "idempotency_key", QString("tarefa-%1-unica").arg(n) } } };
    }
    int most = 0;
    QVERIFY(b.ask("sessions/send", { { "session_id", id }, { "text", orders(steps) } }).ok);
    QVERIFY(QTest::qWaitFor([&]() {
        most = qMax(most, b.slotFolders());
        const QString now = b.state(id);
        return now == "idle" && QDir(b.repo.path).entryList({ "tarefa-*.txt" }).size() == 20;
    }, 60000));
    QVERIFY2(most <= 2, qPrintable(QString::number(most)));
    QCOMPARE(b.branches(), QStringList{ "main" });
    QVERIFY(b.repo.git({ "worktree", "list", "--porcelain" }).count("worktree ") <= 3);
    QCOMPARE(b.ask("sessions/changes", { { "session_id", id } }).r.value("files").toArray().size(), 20);
}

void TstSession::agentAsksToDeliver()
{
    Bench b;
    b.addProject();
    b.team();
    const QString id = b.session();
    const QString out = b.say(id, order({ QJsonArray{ "write", "novo.txt", "novo\n" }, QJsonArray{ "tool", "deliver", QJsonObject{ { "title", "Do agente" }, { "summary", "x" } } } }));
    QVERIFY2(out.contains("[deliver ok]"), qPrintable(out));
    QCOMPARE(b.state(id), QStringLiteral("waiting"));
    QVERIFY(b.repo.git({ "for-each-ref", "refs/heads/zabot" }, b.repo.remote).isEmpty()); // nothing left without the owner
    const QJsonObject asked = b.get(id).value("approvals").toArray().first().toObject();
    QVERIFY(b.ask("approvals/decide", { { "approval_id", asked.value("approval_id") }, { "approve", true } }).ok);
    QTRY_VERIFY_WITH_TIMEOUT(b.repo.git({ "for-each-ref", "refs/heads/zabot" }, b.repo.remote).contains("do-agente"), 20000);
    QVERIFY(b.settled(id));
    QVERIFY(!b.ask("approvals/decide", { { "approval_id", asked.value("approval_id") }, { "approve", true } }).ok); // only once
}

void TstSession::githubIsPinnedToTheProject()
{
    using dev::github::Access;
    auto access = [](const QStringList &args) { return dev::github::classifyCommand(args, "acme/shop").access; };
    QCOMPARE(access({ "pr", "list" }), Access::Read);
    QCOMPARE(access({ "issue", "comment", "3", "--body", "- item um" }), Access::Write);
    QCOMPARE(access({ "issue", "comment", "3", "-R", "other/repo", "--body", "x" }), Access::Always);
    QCOMPARE(access({ "pr", "view", "https://github.com/other/repo/pull/1" }), Access::Always);
    QCOMPARE(access({ "pr", "merge", "3" }), Access::Always);
    QCOMPARE(access({ "repo", "delete", "acme/shop", "--yes" }), Access::Always);
    QCOMPARE(access({ "api", "repos/acme/shop/issues" }), Access::Read);
    QCOMPARE(access({ "api", "repos/acme/shop/issues", "-f", "title=x" }), Access::Always);
    QCOMPARE(access({ "api", "user/repos" }), Access::Always);
    QCOMPARE(access({ "search", "code", "senha" }), Access::Always);
    for (const QStringList &never : { QStringList{ "auth", "token" }, { "secret", "list" }, { "pr", "create", "-F", "/etc/passwd" }, { "pr", "create", "-dF", "/etc/passwd" },
                                      { "pr", "create", "-dF/home/x/my notes" }, { "pr", "list", "-dR", "other/repo" }, { "api", "repos/acme/shop/issues", "-F", "body=@/etc/passwd" },
                                      { "extension", "install", "x/y" }, { "pr", "view", "https://evil.example/a/b/pull/1" } })
        QVERIFY2(access(never) == Access::Refused, qPrintable(never.join(' ')));

    Bench b;
    b.addProject();
    b.team();
    QVERIFY(b.ask("projects/update", { { "project_id", b.project }, { "github_repo", "acme/shop" }, { "github_account", "dona" } }).ok);
    const QString id = b.session();
    // Reading is free, the token that a command prints is hidden, and the agent has no token anywhere it can look.
    QString out = b.say(id, order({ QJsonArray{ "sh", "gh issue list; env; cat /proc/self/environ | tr '\\0' '\\n'; gh auth token" } }));
    QVERIFY2(out.contains("Botão quebrado"), qPrintable(out));
    QVERIFY(!out.contains(kToken));
    QVERIFY(!QString::fromUtf8(QJsonDocument(b.sql("SELECT * FROM dv_messages")).toJson()).contains(kToken));
    QDirIterator logs(b.data, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (logs.hasNext()) {
        const QString file = logs.next();
        QVERIFY2(!Bench::readFile(file).contains(kToken), qPrintable(file));
    }

    // Writing waits for the owner, and `&& next` does not run meanwhile.
    out = b.say(id, order({ QJsonArray{ "sh", "gh issue comment 12 --body oi && echo SEGUIU" } }));
    QVERIFY2(out.contains("[sh 75]") && !out.contains("SEGUIU"), qPrintable(out));
    QVERIFY(!Bench::readFile(b.bin + "/gh.log").contains("comment"));
    b.say(id, order({ QJsonArray{ "sh", "gh issue comment 12 --body oi" } }));
    QCOMPARE(b.get(id).value("approvals").toArray().size(), 1); // the same request again is the same card
    QVERIFY(b.get(id).value("approvals").toArray().first().toObject().value("can_remember").toInt());
    QString approval = b.get(id).value("approvals").toArray().first().toObject().value("approval_id").toString();
    QVERIFY(b.ask("approvals/decide", { { "approval_id", approval }, { "approve", true }, { "remember", true } }).ok);
    QTRY_VERIFY_WITH_TIMEOUT(Bench::readFile(b.bin + "/gh.log").contains("comment"), 15000);
    // The result reaches the agent as a message, and its answer to that is a turn of its own.
    QTRY_COMPARE_WITH_TIMEOUT(b.last(id, "assistant"), QStringLiteral("ok"), 15000);
    QVERIFY(b.settled(id));
    // Remembered for this repository only.
    out = b.say(id, order({ QJsonArray{ "sh", "gh issue comment 12 --body de-novo" }, QJsonArray{ "sh", "gh issue comment 1 -R other/repo --body fora" } }));
    QVERIFY2(out.contains("[sh 0]") && out.contains("[sh 75]"), qPrintable(out));
    QVERIFY(!Bench::readFile(b.bin + "/gh.log").contains("other/repo"));
    approval = b.get(id).value("approvals").toArray().first().toObject().value("approval_id").toString();
    QVERIFY(!b.get(id).value("approvals").toArray().first().toObject().value("can_remember").toInt());
    QVERIFY(b.ask("approvals/decide", { { "approval_id", approval }, { "approve", false } }).ok);
    QVERIFY(QTest::qWaitFor([&]() { return b.state(id) == "idle"; }, 20000));
    QVERIFY(!Bench::readFile(b.bin + "/gh.log").contains("other/repo"));

    const QJsonArray found = b.ask("github/repositories", { { "account", "dona" }, { "query", "loja" } }).r.value("repositories").toArray();
    QCOMPARE(found.size(), 1);
    QCOMPARE(b.ask("github/accounts").r.value("accounts").toArray().size(), 2);
}

void TstSession::githubServer()
{
    Bench b;
    const QString log = b.dir.filePath("mcp.log");
    QProcess server;
    server.start("python3", { "-I", ZABOT_SOURCE_DIR "/tests/fakes/fake_github_mcp.py", kToken, log });
    QVERIFY(server.waitForStarted() && server.waitForReadyRead(10000));
    qputenv("ZABOT_TEST_GITHUB_MCP_URL", "http://127.0.0.1:" + server.readLine().trimmed() + "/mcp/");
    b.addProject();
    b.team();
    QVERIFY(b.ask("projects/update", { { "project_id", b.project }, { "github_repo", "acme/shop" } }).ok);
    const QString id = b.session();
    auto call = [](const char *name, const QJsonObject &arguments) { return QJsonArray{ "tool", "github_call", QJsonObject{ { "name", name }, { "arguments", arguments } } }; };
    const QString out = b.say(id, order({ QJsonArray{ "tool", "github_find", QJsonObject{ { "query", "issues list" } } }, call("list_issues", {}),
                                          call("search_issues", { { "query", "botão" } }), call("list_issues", { { "owner", "other" }, { "repo", "repo" } }),
                                          call("add_issue_comment", { { "body", "x" } }), call("merge_pull_request", {}), call("nada", {}) }));
    QVERIFY2(out.contains("inputSchema"), qPrintable(out));
    QVERIFY(out.contains("mcp list_issues {\"owner\": \"acme\", \"repo\": \"shop\"}"));
    QVERIFY(out.contains("repo:acme/shop"));
    QVERIFY(out.contains("[github_call falhou]")); // the unknown tool
    QCOMPARE(b.get(id).value("approvals").toArray().size(), 3); // elsewhere, comment, merge
    const QString seen = Bench::readFile(log);
    QVERIFY(!seen.contains("other") && !seen.contains("add_issue_comment") && !seen.contains("merge_pull_request"));
    QVERIFY(seen.contains("\"s-1\"") && seen.contains("pull_requests"));
    server.kill();
    server.waitForFinished();
}

void TstSession::memoryIsSharedAndClean()
{
    Bench b;
    qputenv("ZABOT_TEST_MEMORY_PROGRAM", (b.bin + "/ai-memory").toUtf8());
    b.open();
    b.addProject();
    b.team();
    const QString one = b.session();
    const QString secret = QStringLiteral("ghp_") + QString(36, QLatin1Char('Q'));
    QString out = b.say(one, order({ QJsonArray{ "tool", "memory_note", QJsonObject{ { "kind", "decision" }, { "title", "Cor do botão" },
                                                                                     { "text", "O botão é azul porque a marca pediu. chave " + secret } } } }));
    QVERIFY2(out.contains("[memory_note ok] Guardado em `decisions/cor-do-botao.md`"), qPrintable(out));
    QVERIFY(!Bench::readFile(b.data + "/memory/data/pages.json").contains(secret));

    // Another session, another agent: the page arrives with the first message, and can be searched and read.
    const QString two = b.session("temporary");
    QVERIFY(b.ask("team/set", { { "scope", "session" }, { "scope_id", two }, { "entries", crew({ { "agent", "gemini" } }) } }).ok);
    out = b.say(two, "qual a cor do botão?\n" + order({ QJsonArray{ "prompt" }, QJsonArray{ "tool", "memory_search", QJsonObject{ { "query", "cor do botão" } } },
                                                         QJsonArray{ "tool", "memory_read", QJsonObject{ { "path", "decisions/cor-do-botao.md" } } } }));
    QVERIFY2(out.contains("<memoria>") && out.contains("azul"), qPrintable(out.left(3000)));
    QVERIFY(out.contains("[memory_search ok]") && out.contains("[memory_read ok]"));
    // Another project does not see it.
    const Answer other = b.ask("memory/search", { { "project_id", "p-other" }, { "query", "botão" } });
    QVERIFY(other.r.value("hits").toArray().isEmpty());

    // With the memory down, a session still works and a note waits in line.
    b.say(two, order({ QJsonArray{ "sh", "true" } }));
    b.core.reset();
    Bench::text(b.bin + "/mode", "down");
    b.open();
    out = b.say(one, order({ QJsonArray{ "tool", "memory_note", QJsonObject{ { "kind", "fact" }, { "title", "Porta" }, { "text", "O servidor usa a porta 8080." } } } }));
    QVERIFY2(out.contains("espera na fila"), qPrintable(out));
    QCOMPARE(b.sql("SELECT * FROM me_outbox").size(), 1);
    QVERIFY(QFile::remove(b.bin + "/mode"));
    b.open();
    QTRY_VERIFY_WITH_TIMEOUT(b.sql("SELECT * FROM me_outbox").isEmpty(), 20000);
    QVERIFY(Bench::readFile(b.data + "/memory/data/pages.json").contains("8080"));
}

// The real ai-memory, when the pinned archive is on this computer: ZABOT_TEST_AI_MEMORY_ARCHIVE=<file>.
void TstSession::realMemory()
{
    const QString archive = qEnvironmentVariable("ZABOT_TEST_AI_MEMORY_ARCHIVE");
    if (archive.isEmpty())
        QSKIP("ZABOT_TEST_AI_MEMORY_ARCHIVE is not set");
    Bench b;
    Bench::text(b.dir.filePath("wrong.tar.gz"), "not the archive");
    QVERIFY(!b.ask("memory/install", { { "file", b.dir.filePath("wrong.tar.gz") } }).ok);
    QVERIFY(!b.ask("memory/status").r.value("installed").toBool());
    // A page written before the installation is imported by it.
    b.addProject();
    QVERIFY(b.ask("memory/write", { { "project_id", b.project }, { "path", "facts/antes.md" }, { "body", "# Antes\n\nEscrita sem a memória instalada." } }).ok);
    const Answer a = b.ask("memory/install", { { "file", archive } }, 60000);
    QVERIFY2(a.ok, qPrintable(a.error));
    QTRY_VERIFY_WITH_TIMEOUT(b.sql("SELECT * FROM me_outbox").isEmpty(), 20000);
    QVERIFY(b.ask("memory/read", { { "project_id", b.project }, { "path", "facts/antes.md" } }).r.value("body").toString().contains("Escrita sem"));
    QVERIFY(b.ask("memory/write", { { "project_id", b.project }, { "path", "decisions/fila.md" }, { "body", "# Fila de envio\n\nUsamos uma fila porque o servidor cai à noite." } }).ok);
    const QJsonArray hits = b.ask("memory/search", { { "project_id", b.project }, { "query", "por que existe uma fila de envio?" } }).r.value("hits").toArray();
    QVERIFY(!hits.isEmpty());
    QCOMPARE(hits.first().toObject().value("path").toString(), QStringLiteral("decisions/fila.md"));
    QVERIFY(b.ask("memory/recent", { { "project_id", b.project } }).r.value("pages").toArray().size() >= 2);
    QVERIFY(b.ask("memory/remove", { { "project_id", b.project }, { "path", "decisions/fila.md" } }).ok);
    QVERIFY(b.ask("memory/search", { { "project_id", b.project }, { "query", "fila" } }).r.value("hits").toArray().isEmpty());
}

void TstSession::restartKeepsTheWork()
{
    Bench b;
    b.addProject();
    b.team();
    const QString id = b.session("temporary");
    b.say(id, order({ QJsonArray{ "write", "um.txt", "1\n" } }));
    QVERIFY(b.ask("sessions/send", { { "session_id", id }, { "text", order({ QJsonArray{ "write", "dois.txt", "2\n" }, QJsonArray{ "hang" } }) } }).ok);
    const QString folder = b.row(id).value("folder").toString();
    QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(folder + "/dois.txt"), 20000);
    b.open(); // in the middle of the turn
    QCOMPARE(b.state(id), QStringLiteral("idle"));
    // The copy is opened again on the last checkpoint; what the interrupted turn wrote is kept in a ref.
    const QString out = b.say(id, order({ QJsonArray{ "sh", "ls" } }));
    QVERIFY2(out.contains("um.txt"), qPrintable(out));
    QVERIFY(QFileInfo::exists(b.row(id).value("folder").toString() + "/dois.txt")
            || b.repo.git({ "log", "--all", "--name-only", "--format=" }).contains("dois.txt"));
    const Answer a = b.ask("sessions/deliver", { { "session_id", id }, { "title", "Depois de cair" } });
    QVERIFY2(a.ok, qPrintable(a.error));
    QVERIFY(b.settled(id));
    QCOMPARE(b.repo.git({ "show", a.r.value("commit").toString() + ":um.txt" }, b.repo.remote), QStringLiteral("1"));
}

void TstSession::spacesSeparateLogins()
{
    Bench b;
    b.addProject();
    QString spaces[2];
    for (int i = 0; i < 2; ++i) {
        spaces[i] = b.ask("spaces/create", { { "name", i ? "Trabalho" : "Pessoal" } }).r.value("space_id").toString();
        const Answer a = b.ask("spaces/add_account", { { "space_id", spaces[i] }, { "agent", "gemini" } });
        QVERIFY2(a.ok, qPrintable(a.error));
    }
    QVERIFY(!b.ask("spaces/create", { { "name", "Pessoal" } }).ok);
    QVERIFY(!b.ask("spaces/add_account", { { "space_id", spaces[0] }, { "agent", "gemini" } }).ok);
    QVERIFY(!b.ask("spaces/add_account", { { "space_id", spaces[0] }, { "agent", "opencode" } }).ok); // one login per computer

    // Two sessions at once, each with the same agent in another login.
    QString ids[2];
    for (int i = 0; i < 2; ++i) {
        ids[i] = b.session(i ? "temporary" : "project");
        const QJsonArray who = crew({ { "agent", "gemini" }, { "space_id", spaces[i] } });
        QVERIFY(b.ask("team/set", { { "scope", "session" }, { "scope_id", ids[i] }, { "entries", who } }).ok);
    }
    const QString work = order({ QJsonArray{ "sh", "echo login-$PPID > $GEMINI_CLI_HOME/login; sleep 0.5; echo dir=$GEMINI_CLI_HOME; ls " + b.data + "/spaces" } });
    for (const QString &id : ids)
        QVERIFY(b.ask("sessions/send", { { "session_id", id }, { "text", work } }).ok);
    for (const QString &id : ids)
        QVERIFY(b.settled(id));
    for (int i = 0; i < 2; ++i) {
        const QString out = b.last(ids[i], "assistant");
        QVERIFY2(out.contains("dir=" + b.data + "/spaces/" + spaces[i]), qPrintable(out));
        QVERIFY2(!out.section("dir=", 1).contains(spaces[1 - i]), qPrintable(out)); // the other login is not even visible
        QVERIFY(QFileInfo::exists(b.data + "/spaces/" + spaces[i] + "/gemini/login"));
    }
    // A login that zabot 0.6.x has becomes a space where it is, without copying it.
    const QString old = QDir::homePath() + "/.local/share/zabot/accounts/gemini/acc_1";
    QVERIFY(QDir().mkpath(old));
    QCOMPARE(b.ask("spaces/list").r.value("found").toArray().size(), 0); // an empty folder is not a login
    Bench::text(old + "/login", "old");
    const QJsonObject found = b.ask("spaces/list").r.value("found").toArray().first().toObject();
    QCOMPARE(found.value("dir").toString(), old);
    const QString third = b.ask("spaces/create", { { "name", "Anterior" } }).r.value("space_id").toString();
    QVERIFY(b.ask("spaces/add_account", { { "space_id", third }, { "agent", "gemini" }, { "dir", old } }).ok);
    QCOMPARE(b.ask("spaces/list").r.value("found").toArray().size(), 0);
    QVERIFY(b.ask("spaces/remove", { { "space_id", third } }).ok);
    QVERIFY(QFileInfo::exists(old + "/login"));

    // A space in use is not removed, and the folder with the login stays when it is.
    QVERIFY(!b.ask("spaces/remove", { { "space_id", spaces[0] } }).ok);
    QVERIFY(b.ask("team/set", { { "scope", "session" }, { "scope_id", ids[0] }, { "entries", QJsonArray() } }).ok);
    QVERIFY(b.ask("spaces/remove", { { "space_id", spaces[0] } }).ok);
    QVERIFY(QFileInfo::exists(b.data + "/spaces/" + spaces[0] + "/gemini/login"));
}

void TstSession::antigravityNeedsASpace()
{
    Bench b;
    b.addProject();
    b.team(crew({ { "agent", "antigravity" } }));
    QVERIFY(b.say(b.session(), "oi").contains("espaço"));
    for (const char *need : { "dbus-run-session", "gnome-keyring-daemon", "secret-tool", "dbus-send" }) {
        if (QStandardPaths::findExecutable(need).isEmpty())
            QSKIP("the private keyring needs dbus, gnome-keyring and secret-tool");
    }
    // Two spaces, two homes, two keyrings, inside the sandbox.
    for (const char *name : { "um", "dois" }) {
        const QString space = b.ask("spaces/create", { { "name", name } }).r.value("space_id").toString();
        const Answer a = b.ask("spaces/add_account", { { "space_id", space }, { "agent", "antigravity" } });
        QVERIFY2(a.ok, qPrintable(a.error));
        const QString id = b.session("readonly");
        QVERIFY(b.ask("team/set", { { "scope", "session" }, { "scope_id", id },
                                    { "entries", crew({ { "agent", "antigravity" }, { "space_id", space } }) } }).ok);
        const QString out = b.say(id, order({ QJsonArray{ "sh", QString("secret-tool lookup service zabot-test user u || echo vazio; echo -n senha-%1 | secret-tool store --label x service zabot-test user u; "
                                                                        "secret-tool lookup service zabot-test user u; echo; echo home=$HOME key=[$ZABOT_KEYRING_KEY]").arg(name) } }));
        QVERIFY2(out.contains("vazio") && out.contains(QString("senha-") + name), qPrintable(out));
        QVERIFY2(out.contains("home=" + b.data + "/spaces/" + space) && out.contains("key=[]"), qPrintable(out));
        QVERIFY(QFileInfo::exists(b.data + "/spaces/" + space + "/antigravity/.local/share/keyrings/login.keyring"));
    }
}

QStringList idsOf(const QJsonValue &list)
{
    QStringList ids;
    for (const QJsonValue &v : list.toArray())
        ids << v.toObject().value("id").toString();
    return ids;
}

void TstSession::modelsOfEachAgent()
{
    Bench b;
    const Answer a = b.ask("agents/models", { { "agent", "opencode" } });
    QVERIFY2(a.ok, qPrintable(a.error));
    const QJsonArray models = a.r.value("models").toArray();
    // The first one is "nobody chose"; a model that this account may not use is left out.
    QCOMPARE(idsOf(models), (QStringList{ "", "fake-1", "fake-2" }));
    QCOMPARE(models.at(0).toObject().value("title").toString(), QStringLiteral("Fake 9"));
    // Each model has its own efforts, and ultracode only where the agent offers it.
    QCOMPARE(idsOf(models.at(0).toObject().value("efforts")), QStringList{ "low" });
    QCOMPARE(idsOf(models.at(1).toObject().value("efforts")), QStringList());
    QCOMPARE(idsOf(models.at(2).toObject().value("efforts")), (QStringList{ "low", "max" }));
    QCOMPARE(models.at(1).toObject().value("ultracode").toBool(), false);
    QCOMPARE(models.at(2).toObject().value("ultracode").toBool(), true);

    // An agent that lists its models apart, in the login of a space: kept for that login only.
    const QString space = b.ask("spaces/create", { { "name", "Trabalho" } }).r.value("space_id").toString();
    QVERIFY(b.ask("spaces/add_account", { { "space_id", space }, { "agent", "gemini" } }).ok);
    QCOMPARE(idsOf(b.ask("agents/models", { { "agent", "gemini" }, { "space_id", space } }).r.value("models")), (QStringList{ "", "auto", "fake-pro" }));
    b.open(); // and it is still there after a restart
    for (const QJsonValue &v : b.ask("agents/list").r.value("agents").toArray()) {
        const QJsonObject offers = v.toObject().value("offers").toObject();
        const QString agent = v.toObject().value("agent").toString();
        QCOMPARE(offers.keys(), agent == "opencode" ? QStringList{ "" } : agent == "gemini" ? QStringList{ space } : QStringList());
        if (agent == "opencode")
            QCOMPARE(offers.value("").toObject().value("models").toArray(), models);
    }
    QVERIFY(!b.ask("agents/models", { { "agent", "antigravity" } }).ok); // its login is in the keyring: it needs a space
}

void TstSession::choicesReachTheAgent()
{
    Bench b;
    b.addProject();
    const auto config = [&](const QJsonObject &who) {
        const QString id = b.session("readonly");
        b.team(crew(who));
        return b.say(id, order({ QJsonArray{ "config" } }));
    };
    QString out = config({ { "agent", "opencode" }, { "model", "fake-2" }, { "effort", "max" }, { "ultracode", true } });
    QVERIFY2(out.contains(R"({"effort": "max", "model": "fake-2", "ultracode": "on"})"), qPrintable(out));
    out = config({ { "agent", "opencode" }, { "model", "fake-2" }, { "effort", "low" } });
    QVERIFY2(out.contains(R"({"effort": "low", "model": "fake-2", "ultracode": "off"})"), qPrintable(out));
    // A model without ultracode just works without it.
    out = config({ { "agent", "opencode" }, { "model", "fake-1" }, { "effort", "max" }, { "ultracode", true } });
    QVERIFY2(out.contains(R"({"effort": "default", "model": "fake-1", "ultracode": "off"})"), qPrintable(out));
    out = config({ { "agent", "gemini" }, { "model", "fake-pro" } });
    QVERIFY2(out.contains(R"("model": "fake-pro")"), qPrintable(out));
}

// Codex reads the list of name servers by itself: without it there is no network, although everything else works.
void TstSession::agentsFindTheNameServers()
{
    if (!QFileInfo(QStringLiteral("/etc/resolv.conf")).isReadable())
        QSKIP("this computer has no /etc/resolv.conf");
    Bench b;
    b.addProject();
    b.team();
    const QString out = b.say(b.session("readonly"), order({ QJsonArray{ "sh", "cat /etc/resolv.conf > /dev/null && echo achou" } }));
    QVERIFY2(out.contains("[sh 0] achou"), qPrintable(out));
}

void TstSession::teamNeedsTwoRoles()
{
    Bench b;
    b.addProject();
    const QString id = b.session("readonly");
    const auto only = [](const char *role) { return QJsonArray{ QJsonObject{ { "role", role }, { "agent", "opencode" } } }; };
    QString out = b.say(id, "oi");
    QVERIFY2(out.contains("quem comanda e quem faz o trabalho pesado"), qPrintable(out));
    b.team(only("orchestrator")); // saved as it is: the owner fills the team in steps
    QCOMPARE(b.ask("team/get").r.value("entries").toArray().size(), 1);
    out = b.say(id, "oi");
    QVERIFY2(out.contains("quem faz o trabalho pesado") && !out.contains("quem comanda"), qPrintable(out));
    b.team(only("heavy"));
    out = b.say(id, "oi");
    QVERIFY2(out.contains("quem comanda") && !out.contains("trabalho pesado"), qPrintable(out));
    // The two are enough: light work and review fall to who does the heavy work.
    b.team();
    out = b.say(id, order({ QJsonArray{ "tool", "task_create", QJsonObject{ { "title", "Leve" }, { "role", "implement" }, { "prompt", "oi" }, { "idempotency_key", "leve-unica-1" } } } }));
    QCOMPARE(out, QStringLiteral("ok")); // the commander read the result of the task, so somebody did it
    QVERIFY(json(b.get(id).value("messages").toArray()).contains("Tarefa criada"));
    QCOMPARE(b.ask("team/get").r.value("entries").toArray().size(), 2);
}

void TstSession::olderDatabaseKeepsItsTeam()
{
    Bench b;
    b.team();
    b.core.reset();
    {   // the database as the version before ultracode left it
        store::Database db;
        QString e;
        QVERIFY2(db.open(b.data + "/zabot.db", false, false, &e), qPrintable(e));
        QVERIFY2(db.exec("ALTER TABLE dv_teams DROP COLUMN ultracode;", &e), qPrintable(e));
        QVERIFY2(db.exec("DELETE FROM ev_migrations WHERE module = 'dev' AND version > 1;", &e), qPrintable(e));
    }
    b.open();
    const QJsonArray entries = b.ask("team/get").r.value("entries").toArray();
    QCOMPARE(entries.size(), 2);
    QCOMPARE(entries.first().toObject().value("ultracode").toInt(-1), 0);
    QVERIFY(!QDir(b.data + "/backups").entryList({ "pre-migration-*.db" }).isEmpty());
}

void TstSession::diskScanAndClean()
{
    Bench b;
    b.addProject();
    // Worktrees of another tool: one safe on the remote, one with a commit that is only here, one with unsaved work.
    const QString root = b.home + "/.claude/worktrees";
    QDir().mkpath(root);
    for (const char *name : { "salvo", "local", "sujo" })
        b.repo.git({ "worktree", "add", "-q", "--detach", root + '/' + name });
    b.repo.git({ "commit", "-q", "--allow-empty", "-m", "only here" }, root + "/local");
    b.repo.write("rascunho.txt", "x", root + "/sujo");
    const Answer scan = b.ask("disk/scan");
    QHash<QString, bool> removable;
    for (const QJsonValue &v : scan.r.value("items").toArray())
        removable.insert(QFileInfo(v.toObject().value("path").toString()).fileName(), v.toObject().value("removable").toBool());
    QCOMPARE(removable.value("salvo"), true);
    QCOMPARE(removable.value("local"), false);
    QCOMPARE(removable.value("sujo"), false);
    for (const char *name : { "salvo", "local", "sujo" })
        QVERIFY(QFileInfo::exists(root + '/' + name));

    // Asked to delete all, it still deletes only the safe one. The project itself is never deleted.
    const Answer clean = b.ask("disk/clean", { { "paths", QJsonArray{ root + "/salvo", root + "/local", root + "/sujo", b.repo.path } } });
    QVERIFY(clean.ok);
    QVERIFY2(!QFileInfo::exists(root + "/salvo"), qPrintable(QJsonDocument(clean.r).toJson()));
    QVERIFY(QFileInfo::exists(root + "/local") && QFileInfo::exists(root + "/sujo/rascunho.txt") && QFileInfo::exists(b.repo.path + "/a.txt"));
    QCOMPARE(b.ask("disk/status").r.value("limit_bytes").toDouble(), 15e9);
    QVERIFY(!b.ask("dev_settings/set", { { "disk.limit_gb", "muito" } }).ok);
    QVERIFY(b.ask("dev_settings/set", { { "disk.limit_gb", 20 } }).ok);
}

// `--part 2/3` runs every third test from the second on: they do not depend on each other, and ctest runs the parts side by side.
int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    TstSession test;
    QStringList args = app.arguments();
    if (const qsizetype at = args.indexOf(QStringLiteral("--part")); at > 0) {
        const QStringList part = args.value(at + 1).split(QLatin1Char('/'));
        const int mine = part.value(0).toInt(), all = part.value(1).toInt();
        args.remove(at, 2);
        if (mine < 1 || mine > all)
            qFatal("--part needs k/n");
        int n = 0;
        const QMetaObject *type = test.metaObject();
        for (int i = type->methodOffset(); i < type->methodCount(); ++i) {
            const QByteArray name = type->method(i).name();
            if (type->method(i).methodType() == QMetaMethod::Slot && !name.endsWith("TestCase") && n++ % all == mine - 1)
                args << QString::fromLatin1(name);
        }
    }
    return QTest::qExec(&test, args);
}
#include "tst_session.moc"
