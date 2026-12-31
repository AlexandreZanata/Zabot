#include "../../src/core/accounts/AccountEnv.h"
#include "../../src/core/accounts/AgentLaunch.h"
#include "../../src/core/Util.h"
#include "../../src/core/dev/DevStore.h"
#include "../../src/core/dev/Github.h"
#include "../../src/core/store/StoreWriter.h"
#include "../../src/core/util/Async.h"

#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QtTest/QtTest>

using namespace zabot;

// Dev mode (ADR-0022 to ADR-0026). Everything runs in temporary folders (INV-15).
class TstDev : public QObject
{
    Q_OBJECT
private slots:
    void accountOfALaunch();
    void agentCommands();
    void newestClaudeCode();
    void foldersOfThisZabot();
    void storeWritesEventAndRowsTogether();
    void workerAnswersInTheCallersThread();
    void realGithubServer();
};

void TstDev::accountOfALaunch()
{
    const QString root = QStringLiteral("/data/accounts");
    // Nothing chosen and no default: the computer's login, even when added accounts exist.
    QVERIFY(accounts::resolve({}, {}).isEmpty());
    // The computer's login never becomes a folder nor a variable, chosen or default.
    QVERIFY(accounts::resolve(accounts::systemAccount(), {}).isEmpty());
    QVERIFY(accounts::resolve({}, accounts::systemAccount()).isEmpty());
    // An explicit choice of the computer's login wins over another default.
    QVERIFY(accounts::resolve(accounts::systemAccount(), QStringLiteral("work")).isEmpty());
    QCOMPARE(accounts::resolve({}, QStringLiteral("work")), QStringLiteral("work"));
    QCOMPARE(accounts::resolve(QStringLiteral("home"), QStringLiteral("work")), QStringLiteral("home"));

    QVERIFY(accounts::environmentFor(QStringLiteral("claude-code"), root, {}).name.isEmpty());
    const accounts::Environment env = accounts::environmentFor(QStringLiteral("claude-code"), root, QStringLiteral("work"));
    QCOMPARE(env.name, QStringLiteral("CLAUDE_CONFIG_DIR"));
    QVERIFY(env.value.startsWith(root + QLatin1Char('/')));
    QVERIFY(env.value.contains(QStringLiteral("work")));
}

void TstDev::agentCommands()
{
    // The Antigravity CLI starts its ACP server with `agy acp`.
    QTemporaryDir bin;
    QVERIFY(bin.isValid());
    const QString agy = bin.filePath(QStringLiteral("agy"));
    QFile f(agy);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("#!/bin/sh\n");
    f.close();
    QVERIFY(f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    const QByteArray path = qgetenv("PATH");
    qputenv("PATH", bin.path().toUtf8() + ':' + path);
    const accounts::AgentLaunch launch = accounts::launchFor(QStringLiteral("antigravity"), bin.filePath(QStringLiteral("none")));
    qputenv("PATH", path);
    QVERIFY(launch.available());
    QCOMPARE(QFileInfo(launch.program).fileName(), QStringLiteral("agy"));
    QCOMPARE(launch.args, QStringList{ QStringLiteral("acp") });
}

// Without ZABOT_DATA_DIR everything goes to zabot-orq; the folder of zabot 0.6.x is only read (INV-12).
// The adapter runs the Claude Code of the computer when it is newer than its own: that one knows the newest models.
void TstDev::newestClaudeCode()
{
    QTemporaryDir dir;
    const QString bin = dir.filePath(QStringLiteral("bin")), versions = dir.filePath(QStringLiteral("versions")), runtimes = dir.filePath(QStringLiteral("runtimes"));
    const QString sdk = runtimes + QStringLiteral("/claude-code/0.1/node_modules/@anthropic-ai/claude-agent-sdk");
    for (const QString &d : { bin, versions, sdk })
        QVERIFY(QDir().mkpath(d));
    const auto write = [](const QString &path, const QByteArray &text) {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write(text) == text.size());
        QVERIFY(f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    };
    write(bin + "/node", "#!/bin/sh\n");
    write(runtimes + "/claude-code/0.1/index.js", "0");
    write(runtimes + "/lock.json", R"({"runtimes":[{"agent":"claude-code","version":"0.1","entry":"index.js"}]})");
    write(sdk + "/package.json", R"({"claudeCodeVersion":"2.1.300"})");
    const QByteArray path = qgetenv("PATH");
    const auto restore = qScopeGuard([&]() { qputenv("PATH", path); });
    qputenv("PATH", bin.toUtf8());
    qunsetenv("CLAUDE_CODE_EXECUTABLE");
    const auto chosen = [&](const char *version) {
        write(versions + '/' + version, "#!/bin/sh\n");
        QFile::remove(bin + "/claude");
        QFile::link(versions + '/' + version, bin + "/claude");
        const accounts::AgentLaunch launch = accounts::launchFor(QStringLiteral("claude-code"), runtimes);
        const bool own = launch.env.isEmpty();
        // The sandbox has to show it: both the link and the file behind it.
        if (!launch.available() || (!own && !(launch.readable.contains(bin) && launch.readable.contains(QFileInfo(versions).canonicalFilePath()))))
            return QStringLiteral("broken");
        return own ? QStringLiteral("own") : launch.env.value(QStringLiteral("CLAUDE_CODE_EXECUTABLE"));
    };
    QCOMPARE(chosen("2.1.354"), bin + "/claude");
    QCOMPARE(chosen("2.1.300"), QStringLiteral("own"));
    QCOMPARE(chosen("2.1.99"), QStringLiteral("own")); // older, although "99" sorts after "300" as text
    QCOMPARE(chosen("claude"), QStringLiteral("own")); // nothing says which version it is
}

void TstDev::foldersOfThisZabot()
{
    QTemporaryDir dir;
    const QByteArray home = qgetenv("HOME"), data = qgetenv("ZABOT_DATA_DIR"), runtimes = qgetenv("ZABOT_RUNTIMES_DIR");
    qputenv("HOME", dir.path().toUtf8());
    qunsetenv("ZABOT_DATA_DIR");
    qunsetenv("ZABOT_RUNTIMES_DIR");
    const QString own = dir.path() + QStringLiteral("/.local/share/zabot-orq"), old = dir.path() + QStringLiteral("/.local/share/zabot");
    QCOMPARE(coreDataDir(), own);
    QCOMPARE(dataDir(), own + QStringLiteral("/app"));
    QVERIFY(!QFileInfo::exists(old));
    QCOMPARE(accounts::defaultRuntimesDir(), old + QStringLiteral("/runtimes"));
    QVERIFY(QDir().mkpath(own + QStringLiteral("/app/runtimes")));
    QFile lock(own + QStringLiteral("/app/runtimes/lock.json"));
    QVERIFY(lock.open(QIODevice::WriteOnly));
    QCOMPARE(accounts::defaultRuntimesDir(), own + QStringLiteral("/app/runtimes"));
    qputenv("ZABOT_DATA_DIR", dir.path().toUtf8());
    QCOMPARE(dataDir(), dir.path());
    QCOMPARE(coreDataDir(), dir.path() + QStringLiteral("/orq"));
    qputenv("HOME", home);
    data.isEmpty() ? qunsetenv("ZABOT_DATA_DIR") : qputenv("ZABOT_DATA_DIR", data);
    if (!runtimes.isEmpty())
        qputenv("ZABOT_RUNTIMES_DIR", runtimes);
}

void TstDev::storeWritesEventAndRowsTogether()
{
    QTemporaryDir dir;
    store::StoreWriter writer;
    QString err;
    QVERIFY2(writer.open(dir.filePath(QStringLiteral("zabot.db")), dir.filePath(QStringLiteral("backups")), &err), qPrintable(err));
    dev::DevStore db(writer);

    const QString insert = QStringLiteral("INSERT INTO sp_spaces(space_id, name, created_at_ms) VALUES(?1, ?2, ?3)");
    QVERIFY2(db.record(QStringLiteral("spaces.space_created"), QStringLiteral("space:a"), { { "space_id", "a" } },
                       { { insert, { QStringLiteral("a"), QStringLiteral("Work"), qint64(1) } } }, &err), qPrintable(err));
    QCOMPARE(db.rows(QStringLiteral("SELECT * FROM sp_spaces")).size(), 1);
    QCOMPARE(db.row(QStringLiteral("SELECT name FROM sp_spaces WHERE space_id = ?1"), { QStringLiteral("a") }).value("name").toString(),
             QStringLiteral("Work"));

    // A statement that fails takes its event with it (INV-06).
    const qint64 before = writer.latestSeq();
    QVERIFY(!db.record(QStringLiteral("spaces.space_created"), QStringLiteral("space:b"), { { "space_id", "b" } },
                       { { insert, { QStringLiteral("b"), QStringLiteral("Work"), qint64(1) } } }, &err));
    QCOMPARE(writer.latestSeq(), before);
    QCOMPARE(db.rows(QStringLiteral("SELECT * FROM sp_spaces")).size(), 1);

    QVERIFY(db.setSetting(QStringLiteral("k"), 7));
    QVERIFY(db.setSetting(QStringLiteral("k"), 8));
    QCOMPARE(db.setting(QStringLiteral("k")).toInt(), 8);
    QCOMPARE(db.setting(QStringLiteral("missing"), QStringLiteral("x")).toString(), QStringLiteral("x"));
}

void TstDev::workerAnswersInTheCallersThread()
{
    QThread *worker = nullptr;
    QThread *answer = nullptr;
    util::runInWorker(this, [&worker]() { worker = QThread::currentThread(); return 5; },
                      [&answer](int v) { if (v == 5) answer = QThread::currentThread(); });
    QTRY_VERIFY(answer != nullptr);
    QCOMPARE(answer, QThread::currentThread());
    QVERIFY(worker != answer);

    // The caller is gone before the work ends: no answer and no crash.
    bool called = false;
    auto *gone = new QObject;
    util::runInWorker(gone, []() { QThread::msleep(50); return 1; }, [&called](int) { called = true; });
    delete gone;
    QTest::qWait(150);
    QVERIFY(!called);
}

// Read only, with the login of `gh` on this computer: which tools GitHub offers and how each one is treated.
void TstDev::realGithubServer()
{
    if (qEnvironmentVariableIsEmpty("ZABOT_TEST_REAL_GITHUB"))
        QSKIP("ZABOT_TEST_REAL_GITHUB is not set");
    const dev::github::Answer a = dev::github::mcpTools({});
    QVERIFY2(a.ok, qPrintable(a.error));
    QVERIFY(a.list.size() > 10);
    for (const QJsonValue &v : a.list) {
        QJsonObject arguments;
        const QString name = v.toObject().value("name").toString();
        const dev::github::Request r = dev::github::classifyTool(v.toObject(), &arguments, QStringLiteral("acme/shop"));
        qInfo("%s: %s", qPrintable(name), r.access == dev::github::Access::Read ? "read" : r.access == dev::github::Access::Write ? "asks" : "always asks");
        static const QRegularExpression changes(QStringLiteral("create|update|delete|merge|write|push|add|fork|rerun|cancel|run_"));
        QVERIFY2(r.access != dev::github::Access::Read || !changes.match(name).hasMatch(), qPrintable(name));
    }
}

QTEST_GUILESS_MAIN(TstDev)
#include "tst_dev.moc"
