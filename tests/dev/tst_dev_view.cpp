// The objects of the dev screen (ADR-0022) on a real core in its own thread, with fake agents: what the lists show, and
// that two sessions that write at the same time do not hold the UI thread (SLO-07).

#include <QtTest>

#include "client/LocalCore.h"
#include "ui/dev/DevSessionModel.h"
#include "ui/dev/DevViewModel.h"

#include <QGuiApplication>
#include <QQmlEngine>
#include <QTemporaryDir>

using namespace zabot;
using ui::DevSessionModel;
using ui::DevViewModel;

namespace {

bool git(const QString &folder, const QStringList &args)
{
    return QProcess::execute(QStringLiteral("git"), QStringList{ QStringLiteral("-C"), folder, QStringLiteral("-c"), QStringLiteral("user.name=T"),
                                                                 QStringLiteral("-c"), QStringLiteral("user.email=t@example.invalid") } + args) == 0;
}

struct Screen {
    QTemporaryDir dir;
    QString bin = dir.filePath(QStringLiteral("home/.local/bin"));
    QString repo = dir.filePath(QStringLiteral("loja"));
    QQmlEngine engine;
    std::unique_ptr<client::LocalCore> core;
    std::unique_ptr<DevViewModel> dev;

    Screen()
    {
        QDir().mkpath(bin);
        QDir().mkpath(repo);
        const QList<QPair<QString, QString>> programs{ { QStringLiteral("fake_dev_agent.py"), QStringLiteral("opencode") },
                                                       { QStringLiteral("fake_gh.py"), QStringLiteral("gh") },
                                                       { QStringLiteral("fake_memory.py"), QStringLiteral("ai-memory") } };
        for (const auto &[from, to] : programs) {
            QFile::copy(QStringLiteral(ZABOT_SOURCE_DIR "/tests/fakes/") + from, bin + '/' + to);
            QFile::setPermissions(bin + '/' + to, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        }
        write(bin + "/token", "tok-view-0001");
        qputenv("HOME", dir.filePath(QStringLiteral("home")).toUtf8());
        qputenv("PATH", bin.toUtf8() + ":/usr/local/bin:/usr/bin:/bin");
        qputenv("ZABOT_ALLOW_PLAINTEXT_VAULT", "1");
        qputenv("ZABOT_TEST_MEMORY_PROGRAM", (bin + "/ai-memory").toUtf8());
        for (const char *v : { "XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "XDG_STATE_HOME" })
            qunsetenv(v);
        write(repo + "/README.md", "Loja\n");
        QVERIFY(git(repo, { "init", "-q", "-b", "main" }) && git(repo, { "add", "-A" }) && git(repo, { "commit", "-qm", "one" }));
        open();
    }
    ~Screen()
    {
        dev.reset();
        core.reset();
    }
    static void write(const QString &path, const QByteArray &text)
    {
        QFile f(path);
        QVERIFY2(f.open(QIODevice::WriteOnly), qPrintable(path));
        f.write(text);
    }
    void open()
    {
        dev.reset();
        core = std::make_unique<client::LocalCore>();
        const QString data = dir.filePath(QStringLiteral("data"));
        core->start(data);
        dev = std::make_unique<DevViewModel>();
        QQmlEngine::setObjectOwnership(dev.get(), QQmlEngine::CppOwnership);
        engine.globalObject().setProperty("Dev", engine.newQObject(dev.get()));
        dev->setCore(core.get(), data);
        QTRY_VERIFY_WITH_TIMEOUT(dev->ready(), 20000);
    }
    // Like the QML does it: a JavaScript function gets the answer.
    QVariantMap ask(const QString &method, const QVariantMap &params)
    {
        QJSValue box = engine.newObject();
        QJSValue done = engine.evaluate(QStringLiteral("(box => (ok, r, error) => { box.ok = ok; box.r = r; box.error = error })")).call({ box });
        dev->call(nullptr, method, params, done);
        if (!QTest::qWaitFor([&]() { return box.hasProperty(QStringLiteral("ok")); }, 20000))
            return { { "ok", false }, { "error", "no answer" } };
        return box.toVariant().toMap();
    }
    QString project()
    {
        ask("team/set", { { "scope", "global" }, { "entries", QVariantList{ QVariantMap{ { "role", "orchestrator" }, { "agent", "opencode" } }, QVariantMap{ { "role", "heavy" }, { "agent", "opencode" } } } } });
        return ask("projects/add", { { "path", repo }, { "allow_write", true } }).value("r").toMap().value("project_id").toString();
    }
    QString session(const QString &project, const QString &mode)
    {
        return ask("sessions/open", { { "project_id", project }, { "mode", mode } }).value("r").toMap().value("session_id").toString();
    }
};

QString text(const DevSessionModel &m, const char *kind)
{
    const int kindRole = m.roleNames().key("kind"), textRole = m.roleNames().key("text");
    QString out;
    for (int i = 0; i < m.rowCount(); ++i) {
        if (m.index(i).data(kindRole).toString() == QLatin1String(kind))
            out += m.index(i).data(textRole).toString();
    }
    return out;
}

} // namespace

class tst_dev_view : public QObject
{
    Q_OBJECT
private slots:
    void theListsFollowTheCore();
    void aSessionShowsItsTurn();
    void twoSessionsDoNotHoldTheScreen();
    void theLoginLineIsSafe();
};

void tst_dev_view::theListsFollowTheCore()
{
    Screen w;
    QVERIFY(w.dev->projects().isEmpty());
    const QString project = w.project();
    QVERIFY(!project.isEmpty());
    QTRY_COMPARE(w.dev->projects().size(), 1);
    const QString id = w.session(project, "project");
    QTRY_COMPARE(w.dev->session(id).value("project").toMap().value("project_id").toString(), project);
    QVERIFY(w.dev->session("s-none").isEmpty());
    QTRY_VERIFY(!w.dev->agents().isEmpty());

    // A failure reaches the function, and the notice when nobody listens.
    QCOMPARE(w.ask("sessions/get", { { "session_id", "s-none" } }).value("ok").toBool(), false);
    QSignalSpy failed(w.dev.get(), &DevViewModel::failed);
    w.dev->call(nullptr, "sessions/get", { { "session_id", "s-none" } });
    QTRY_COMPARE(failed.size(), 1);

    // The owner of the question is gone: nobody is called.
    auto *owner = new QObject;
    QJSValue box = w.engine.newObject();
    w.dev->call(owner, "projects/list", {}, w.engine.evaluate(QStringLiteral("(box => () => { box.called = true })")).call({ box }));
    delete owner;
    w.ask("projects/list", {});
    QVERIFY(!box.hasProperty("called"));
}

void tst_dev_view::aSessionShowsItsTurn()
{
    Screen w;
    const QString id = w.session(w.project(), "project");
    DevSessionModel model;
    model.setProperty("sessionId", id);
    QTRY_VERIFY(model.property("loaded").toBool());
    QCOMPARE(model.rowCount(), 0);
    const QVariantMap sent = w.ask("sessions/send", { { "session_id", id },
        { "text", "Troque\n!do [[\"write\",\"a.txt\",\"x\"],[\"say\",\"Primeira parte. \"],[\"sleep\",0.5],[\"say\",\"Segunda parte.\"]]" } });
    QVERIFY2(sent.value("ok").toBool(), qPrintable(sent.value("error").toString()));
    QTRY_VERIFY_WITH_TIMEOUT(text(model, "writing").contains("Primeira parte."), 20000);

    // A window that opens in the middle of the turn sees the same text, once.
    DevSessionModel late;
    late.setProperty("sessionId", id);
    QTRY_VERIFY_WITH_TIMEOUT(text(late, "agent").contains("Segunda parte."), 20000);
    QTRY_VERIFY(text(model, "agent").contains("Segunda parte."));
    for (const DevSessionModel *m : { &model, &late }) {
        QCOMPARE(text(*m, "agent").count("Primeira parte."), 1);
        QVERIFY(text(*m, "owner").startsWith("Troque"));
        QTRY_VERIFY((text(*m, "live") + text(*m, "writing")).isEmpty());
    }
    QTRY_VERIFY(w.dev->session(id).value("session").toMap().value("has_changes").toBool());

    // A turn that changes nothing in another session leaves nothing to deliver.
    const QString other = w.session(w.dev->session(id).value("project").toMap().value("project_id").toString(), "temporary");
    w.ask("sessions/send", { { "session_id", other }, { "text", "oi" } });
    QTRY_COMPARE_WITH_TIMEOUT(w.dev->session(other).value("session").toMap().value("turns").toInt(), 1, 20000);
    QTRY_COMPARE(w.dev->session(other).value("session").toMap().value("state").toString(), QString("idle"));
    QTRY_VERIFY(!w.dev->session(other).value("session").toMap().value("has_changes").toBool());

    // The same after the program starts again.
    w.open();
    DevSessionModel again;
    again.setProperty("sessionId", id);
    QTRY_VERIFY(text(again, "agent").contains("Segunda parte."));
    QTRY_VERIFY(w.dev->session(id).value("session").toMap().value("has_changes").toBool());
}

void tst_dev_view::twoSessionsDoNotHoldTheScreen()
{
    Screen w;
    const QString project = w.project();
    const QString a = w.session(project, "project"), b = w.session(project, "temporary");
    DevSessionModel one, two;
    one.setProperty("sessionId", a);
    two.setProperty("sessionId", b);
    QJsonArray steps;
    for (int i = 0; i < 300; ++i)
        steps << QJsonArray{ "say", QStringLiteral("Parágrafo %1 com um texto de tamanho comum para a tela.\n\n").arg(i) } << QJsonArray{ "sleep", 0.005 };
    const QString prompt = QStringLiteral("!do ") + QString::fromUtf8(QJsonDocument(steps).toJson(QJsonDocument::Compact));

    qint64 worst = 0;
    QElapsedTimer beat;
    QTimer timer;
    timer.setInterval(5);
    connect(&timer, &QTimer::timeout, this, [&]() { worst = qMax(worst, beat.restart()); });
    for (const QString &id : { a, b })
        w.dev->call(nullptr, "sessions/send", { { "session_id", id }, { "text", prompt } });
    QTRY_VERIFY_WITH_TIMEOUT(!text(one, "live").isEmpty() && !text(two, "live").isEmpty(), 20000);
    beat.start();
    timer.start();
    QTRY_VERIFY_WITH_TIMEOUT(text(one, "agent").contains("Parágrafo 299") && text(two, "agent").contains("Parágrafo 299"), 30000);
    timer.stop();
    qInfo("longest wait of the UI thread: %lld ms", worst);
    QVERIFY2(worst < 50, qPrintable(QString::number(worst)));
}

void tst_dev_view::theLoginLineIsSafe()
{
    Screen w;
    const QString line = w.dev->loginCommand("sp-1'; touch /tmp/x; '", "claude-code", "login");
    QProcess sh;
    sh.start("sh", { "-c", "printf '%s\\n' " + line });
    QVERIFY(sh.waitForFinished());
    QVERIFY(QString::fromUtf8(sh.readAll()).contains("sp-1'; touch /tmp/x; '"));
    QVERIFY(w.dev->loginCommand("", "claude-code", "login").contains(" login - 'claude-code'"));
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    tst_dev_view t;
    return QTest::qExec(&t, argc, argv);
}

#include "tst_dev_view.moc"
