// The chat with a fake agent and a fake app: what reaches the app, and only after which answer of the owner (ADR-0021).

#include <QtTest>

#include "core/Bots.h"
#include "core/Chat.h"
#include "core/Features.h"
#include "core/MarkdownSupport.h"
#include "core/Util.h"
#include "core/i18n/Translator.h"

#include <QGuiApplication>
#include <QTemporaryDir>
#include <memory>

using namespace zabot;

namespace {

const char kSecret[] = "segredo-do-app-de-teste";

QList<QJsonObject> readTrace(const QString &path)
{
    QList<QJsonObject> out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return out;
    for (const QByteArray &line : f.readAll().split('\n'))
        if (!line.trimmed().isEmpty())
            out << QJsonDocument::fromJson(line).object();
    return out;
}

// The whole app side of a chat, on its own data directory.
struct World {
    QTemporaryDir dir;
    std::unique_ptr<MarkdownSupport> markdown;
    std::unique_ptr<BotsViewModel> bots;
    std::unique_ptr<ApprovalsViewModel> approvals;
    std::unique_ptr<ConnectorsViewModel> connectors;
    std::unique_ptr<ChatViewModel> chat;

    World(const QString &agent, const QString &transport, const QString &approvalsMode, const QString &access,
          int waitMs = 45000)
    {
        const QString data = dir.path() + "/data";
        const QString bin = dir.path() + "/bin";
        const QString run = dir.path() + "/run";
        QDir().mkpath(bin);
        QDir().mkpath(run);
        QFile::setPermissions(run, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        qputenv("ZABOT_DATA_DIR", data.toLocal8Bit());
        qputenv("HOME", dir.path().toLocal8Bit());
        qputenv("XDG_RUNTIME_DIR", run.toLocal8Bit());
        qputenv("FAKE_AGENT_TRACE", agentTracePath().toLocal8Bit());
        qputenv("FAKE_AGENT_MCP", transport.toLocal8Bit());
        qputenv("ZABOT_TEST_CONNECTOR_WAIT_MS", QByteArray::number(waitMs));

        // launchFor() finds the agent's command on PATH.
        const QString command = agent == QLatin1String("claude-code") ? QStringLiteral("claude") : agent;
        QFile script(bin + "/" + command);
        QVERIFY(script.open(QIODevice::WriteOnly));
        script.write("#!/bin/sh\nexec '" ZABOT_PYTHON "' -I '" ZABOT_SOURCE_DIR "/tests/fakes/fake_connector_agent.py'\n");
        script.close();
        script.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        qputenv("PATH", bin.toLocal8Bit() + ":/usr/bin:/bin"); // no real agent within reach

        const QJsonArray rules{
            QJsonObject{ { "match", "search*" }, { "mode", "allow" }, { "title", "Pesquisar" } },
            QJsonObject{ { "match", "create*" }, { "mode", "ask" }, { "write", true }, { "title", "Criar rascunho" } },
            QJsonObject{ { "match", "*post" }, { "mode", "ask_always" }, { "write", true }, { "title", "Postar devagar" } },
            QJsonObject{ { "match", "post_now" }, { "mode", "ask_always" }, { "write", true }, { "title", "Publicar" } },
            QJsonObject{ { "match", "delete*" }, { "mode", "deny" }, { "write", true }, { "title", "Apagar" } }
        };
        const QJsonObject app{ { "id", "app" }, { "name", "App de teste" }, { "custom", true }, { "tools", rules },
                               { "server", QJsonObject{ { "command", ZABOT_PYTHON },
                                                        { "args", QJsonArray{ "-I", ZABOT_SOURCE_DIR "/tests/fakes/fake_mcp_app.py",
                                                                              "--trace", appTracePath() } } } } };
        writeJsonFile(data + "/connectors/custom.json", QJsonDocument(QJsonArray{ app }));
        writeJsonFile(data + "/connectors/secrets.json",
                      QJsonObject{ { "app", QJsonObject{ { "APP_TOKEN", kSecret } } } });
        writeJsonFile(data + "/connectors/clone-state.json",
                      QJsonObject{ { "connectors", QJsonObject{ { "app", QJsonObject{ { "connected", true }, { "enabled", true },
                                                                                      { "access", access },
                                                                                      { "agents", QJsonArray{ "bot1" } } } } } } });
        writeJsonFile(data + "/bots/bot1.json",
                      QJsonObject{ { "format", 1 }, { "name", "Social" }, { "agent", agent }, { "enabled", true },
                                   { "approvals", QJsonObject{ { "mode", approvalsMode }, { "ttl_minutes", 1440 } } } });

        markdown = std::make_unique<MarkdownSupport>();
        bots = std::make_unique<BotsViewModel>();
        approvals = std::make_unique<ApprovalsViewModel>();
        connectors = std::make_unique<ConnectorsViewModel>();
        chat = std::make_unique<ChatViewModel>(markdown.get(), bots.get(), approvals.get(), connectors.get(), nullptr, nullptr);
        chat->openBot("bot1");
        chat->newTopic();
    }

    QString agentTracePath() const { return dir.path() + "/agent.jsonl"; }
    QString appTracePath() const { return dir.path() + "/app.jsonl"; }

    void say(const QString &text) { chat->enqueue(text, {}); }

    QList<QJsonObject> events(const char *event) const
    {
        QList<QJsonObject> out;
        for (const QJsonObject &o : readTrace(agentTracePath()))
            if (o.value("event").toString() == QLatin1String(event))
                out << o;
        return out;
    }
    QList<QJsonObject> appCalls() const { return readTrace(appTracePath()); }
    int cards() const { return int(approvals->pending().size()); }
    QVariantMap card() const { return approvals->pending().value(0).toMap(); }
    QString cardId() const { return card().value("id").toString(); }
};

} // namespace

class ConnectorChatTest : public QObject
{
    Q_OBJECT

    static constexpr int kSettle = 700; // long enough for a call that should not happen to reach the fake app

private slots:
    void transports_data()
    {
        QTest::addColumn<QString>("agent");
        QTest::addColumn<QString>("transport");
        QTest::newRow("http") << "opencode" << "http";
        QTest::newRow("stdio bridge") << "opencode" << "stdio";
        QTest::newRow("MCP over ACP") << "claude-code" << "acp";
    }

    // The bot approves everything by itself and the agent asks nothing: the post still waits for the owner.
    void transports()
    {
        QFETCH(QString, agent);
        QFETCH(QString, transport);
        World w(agent, transport, "auto", "write");
        w.say("CALL app__search_posts {}\nCALL app__post_now {\"text\":\"olá\\nmundo\"}");
        QTRY_COMPARE_WITH_TIMEOUT(w.cards(), 1, 15000);

        // Reading needed no card; the post did not run.
        QCOMPARE(w.appCalls().size(), 1);
        QCOMPARE(w.appCalls().first().value("tool").toString(), QStringLiteral("search_posts"));
        QVERIFY(w.appCalls().first().value("has_secret").toBool());
        QTest::qWait(kSettle);
        QCOMPARE(w.appCalls().size(), 1);

        const QVariantMap card = w.card();
        QCOMPARE(card.value("title").toString(), QStringLiteral("App de teste: Publicar"));
        QCOMPARE(card.value("target").toString(), QStringLiteral("text: olá\n    mundo"));
        QVERIFY(card.value("irreversible").toBool());
        QVERIFY(card.value("scopes").toList().isEmpty());
        QCOMPARE(w.chat->activity(), QStringLiteral("awaiting_approval"));

        w.approvals->approve(w.cardId());
        QTRY_COMPARE_WITH_TIMEOUT(w.events("turn_end").size(), 1, 10000);
        QCOMPARE(w.appCalls().size(), 2);
        QCOMPARE(w.appCalls().last().value("tool").toString(), QStringLiteral("post_now"));
        QCOMPARE(w.appCalls().last().value("arguments").toObject().value("text").toString(), QStringLiteral("olá\nmundo"));
        QCOMPARE(w.events("tool_result").last().value("text").toString(), QStringLiteral("feito: post_now"));

        // The agent got the hub and nothing else: no app server, no credential, anywhere in what it received.
        const QJsonArray servers = w.events("session_new").first().value("params").toObject().value("mcpServers").toArray();
        QCOMPARE(servers.size(), 1);
        QCOMPARE(servers.first().toObject().value("name").toString(), QStringLiteral("hub"));
        QCOMPARE(servers.first().toObject().value("type").toString(), transport);
        QFile f(w.agentTracePath());
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(!f.readAll().contains(kSecret));
    }

    void refusals_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::addColumn<QString>("access");
        QTest::addColumn<QString>("tool");
        QTest::addColumn<QString>("says");
        QTest::newRow("blocked tool") << "auto" << "write" << "delete_post" << "está bloqueada";
        QTest::newRow("read-only app") << "auto" << "read" << "post_now" << "só para leitura";
        QTest::newRow("read-only app, no rule") << "auto" << "read" << "unknown_tool" << "não sabe se";
        QTest::newRow("bot that refuses without asking") << "deny" << "write" << "post_now" << "negar sem perguntar";
        QTest::newRow("app that is not connected") << "auto" << "write" << "../post_now" << "não está conectado";
    }

    void refusals()
    {
        QFETCH(QString, mode);
        QFETCH(QString, access);
        QFETCH(QString, tool);
        QFETCH(QString, says);
        World w("opencode", "http", mode, access);
        const QString server = tool.startsWith("..") ? QStringLiteral("outro") : QStringLiteral("app");
        w.say(QStringLiteral("CALL %1__%2 {\"text\":\"x\"}").arg(server, tool));
        QTRY_COMPARE_WITH_TIMEOUT(w.events("turn_end").size(), 1, 15000);
        QCOMPARE(w.cards(), 0);
        QCOMPARE(w.appCalls().size(), 0);
        const QJsonObject result = w.events("tool_result").first();
        QVERIFY(!result.value("ok").toBool());
        QVERIFY2(result.value("text").toString().contains(says), qPrintable(result.value("text").toString()));
    }

    void ownerDenies()
    {
        World w("opencode", "http", "ask", "write");
        w.say("CALL app__create_draft {\"text\":\"x\"}");
        QTRY_COMPARE_WITH_TIMEOUT(w.cards(), 1, 15000);
        QVERIFY(!w.card().value("irreversible").toBool());
        w.approvals->deny(w.cardId());
        QTRY_COMPARE_WITH_TIMEOUT(w.events("turn_end").size(), 1, 10000);
        QVERIFY(w.events("tool_result").first().value("text").toString().contains(QStringLiteral("O dono negou")));
        QTest::qWait(kSettle);
        QCOMPARE(w.appCalls().size(), 0);
    }

    // The agent cannot wait for hours: it is told to stop, and one late approval runs the post once.
    void lateApprovalRunsOnce()
    {
        World w("opencode", "http", "ask", "write", 300);
        w.say("CALL app__post_now {\"text\":\"x\"}");
        QTRY_COMPARE_WITH_TIMEOUT(w.events("turn_end").size(), 1, 15000);
        QVERIFY(w.events("tool_result").first().value("text").toString().contains(QStringLiteral("espera a confirmação")));
        QCOMPARE(w.appCalls().size(), 0);
        QTRY_VERIFY_WITH_TIMEOUT(!w.chat->busy(), 5000);
        QCOMPARE(w.cards(), 1);

        // Asking again for the same thing does not open a second card.
        w.say("CALL app__post_now {\"text\":\"x\"}");
        QTRY_COMPARE_WITH_TIMEOUT(w.events("turn_end").size(), 2, 10000);
        QCOMPARE(w.cards(), 1);
        QVERIFY(w.events("tool_result").last().value("text").toString().contains(QStringLiteral("Já há um pedido igual")));
        QTRY_VERIFY_WITH_TIMEOUT(!w.chat->busy(), 5000);

        w.approvals->approve(w.cardId());
        QTRY_COMPARE_WITH_TIMEOUT(w.events("prompt").size(), 3, 10000);
        QVERIFY(w.events("prompt").last().value("text").toString().contains(QStringLiteral("feito: post_now")));
        QTest::qWait(kSettle);
        QCOMPARE(w.appCalls().size(), 1);
    }

    void identicalCallsOpenOneCard()
    {
        World w("opencode", "http", "ask", "write");
        w.say("TWICE app__post_now {\"text\":\"x\"}");
        QTRY_COMPARE_WITH_TIMEOUT(w.cards(), 1, 15000);
        QTRY_COMPARE_WITH_TIMEOUT(w.events("tool_result").size(), 1, 5000);
        QCOMPARE(w.cards(), 1);
        w.approvals->approve(w.cardId());
        QTRY_COMPARE_WITH_TIMEOUT(w.events("turn_end").size(), 1, 10000);
        QTest::qWait(kSettle);
        QCOMPARE(w.appCalls().size(), 1);
    }

    // Stopping the turn withdraws the request: the card goes away and nothing can run it later.
    void stopWithdrawsTheRequest()
    {
        World w("opencode", "http", "ask", "write");
        w.say("CALL app__post_now {\"text\":\"x\"}");
        QTRY_COMPARE_WITH_TIMEOUT(w.cards(), 1, 15000);
        const QString id = w.cardId();
        w.chat->stop();
        QTRY_COMPARE_WITH_TIMEOUT(w.cards(), 0, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(!w.chat->busy(), 5000);
        w.approvals->approve(id);
        emit w.approvals->approved(id, QString());
        QTest::qWait(kSettle);
        QCOMPARE(w.appCalls().size(), 0);
    }

    // The owner turned writing off while the card was open.
    void accessIsCheckedAgainOnApproval()
    {
        World w("opencode", "http", "ask", "write");
        w.say("CALL app__post_now {\"text\":\"x\"}");
        QTRY_COMPARE_WITH_TIMEOUT(w.cards(), 1, 15000);
        w.connectors->setAccess("app", "read");
        w.approvals->approve(w.cardId());
        QTRY_COMPARE_WITH_TIMEOUT(w.events("turn_end").size(), 1, 10000);
        QVERIFY(w.events("tool_result").first().value("text").toString().contains(QStringLiteral("só para leitura")));
        QTest::qWait(kSettle);
        QCOMPARE(w.appCalls().size(), 0);
    }

    // An approval answers one request: it does not open the way for the next one.
    void approvalIsNotRemembered()
    {
        World w("opencode", "http", "auto", "write");
        w.say("CALL app__post_now {\"text\":\"um\"}\nCALL app__post_now {\"text\":\"dois\"}");
        QTRY_COMPARE_WITH_TIMEOUT(w.cards(), 1, 15000);
        w.approvals->approve(w.cardId(), "workspace");
        QTRY_COMPARE_WITH_TIMEOUT(w.appCalls().size(), 1, 10000);
        QTRY_COMPARE_WITH_TIMEOUT(w.cards(), 1, 10000);
        QCOMPARE(w.card().value("target").toString(), QStringLiteral("text: dois"));
        QTest::qWait(kSettle);
        QCOMPARE(w.appCalls().size(), 1);
    }

    // The app received the post but its answer never came (25 s): the agent must not hear a plain failure and repeat it.
    void lostAnswerWarnsBeforeRepeating()
    {
        World w("opencode", "http", "ask", "write");
        w.say("CALL app__slow_post {\"text\":\"x\"}");
        QTRY_COMPARE_WITH_TIMEOUT(w.cards(), 1, 15000);
        w.approvals->approve(w.cardId());
        QTRY_COMPARE_WITH_TIMEOUT(w.events("turn_end").size(), 1, 35000);
        QCOMPARE(w.appCalls().size(), 1);
        QVERIFY(w.events("tool_result").first().value("text").toString().contains(QStringLiteral("confira no app antes de repetir")));
    }

    // Zabot serves files to the agent (fs/*). It must not hand over the app's credentials nor let the agent change the
    // access or the approval settings, whichever way the path is written.
    void zabotDoesNotServeItsOwnData()
    {
        World w("opencode", "http", "auto", "read");
        const QString data = w.dir.path() + "/data";
        const QString work = data + "/bots/bot1/work";
        QDir().mkpath(work);
        QVERIFY(QFile::link(data + "/connectors", work + "/link"));
        const auto write = [](const QString &path) {
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write("ok") == 2;
        };
        QVERIFY(write(work + "/own.txt"));
        QVERIFY(write(w.dir.path() + "/elsewhere.txt"));
        const QStringList denied{ "READ " + data + "/connectors/secrets.json", "READ " + work + "/link/secrets.json",
                                  "READ " + work + "/../../../connectors/secrets.json", "READ connectors/secrets.json",
                                  "WRITE " + data + "/connectors/clone-state.json", "WRITE " + data + "/bots/bot1.json",
                                  "WRITE " + work + "/link/new.json" };
        const QStringList allowed{ "READ " + work + "/own.txt", "WRITE " + work + "/sub/new.txt",
                                   "READ " + w.dir.path() + "/elsewhere.txt" };
        w.say((denied + allowed).join('\n'));
        QTRY_COMPARE_WITH_TIMEOUT(w.events("turn_end").size(), 1, 15000);
        const QList<QJsonObject> results = w.events("file_result");
        QCOMPARE(results.size(), denied.size() + allowed.size());
        for (int i = 0; i < results.size(); ++i)
            QVERIFY2(results.at(i).value("ok").toBool() == (i >= denied.size()), qPrintable(results.at(i).value("path").toString()));
        QFile f(w.agentTracePath());
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(!f.readAll().contains(kSecret));
        QVERIFY(!QFile::exists(data + "/connectors/new.json"));
    }

    void findToolsShowsTheGate()
    {
        World w("opencode", "http", "ask", "write");
        w.say("FIND ferramenta");
        QTRY_COMPARE_WITH_TIMEOUT(w.events("turn_end").size(), 1, 15000);
        const QStringList lines = w.events("tool_result").first().value("text").toString().split('\n');
        const auto line = [&lines](const char *tool) { return lines.filter(QLatin1String(tool)).value(0); };
        QVERIFY2(line("post_now").contains(QStringLiteral("[pede confirmação do dono]")), qPrintable(lines.join('\n')));
        QVERIFY(line("delete_post").contains(QStringLiteral("[indisponível para este agente]")));
        QVERIFY(!line("search_posts").isEmpty() && !line("search_posts").contains('['));
    }
};

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    i18n::Translator::setLanguage(i18n::Lang::Pt); // as src/main.cpp does
    ConnectorChatTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_connector_chat.moc"
