#include <QtTest>

#include "core/hub/HubServer.h"
#include "core/i18n/Translator.h"
#include "core/policy/ConnectorGate.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

using zabot::policy::ConnectorAction;
using zabot::policy::ConnectorDecision;
using zabot::policy::ConnectorGate;

namespace {

QJsonObject rule(const char *match, const char *mode, bool write = false, const char *title = "")
{
    QJsonObject r{ { "match", match }, { "mode", mode } };
    if (write)
        r.insert("write", true);
    if (*title)
        r.insert("title", title);
    return r;
}

QJsonObject manifest(const QJsonArray &rules)
{
    return QJsonObject{ { "id", "app" }, { "tools", rules } };
}

QJsonObject bundled(const QString &id)
{
    QFile f(QStringLiteral(ZABOT_SOURCE_DIR "/ui/assets/connectors/%1.json").arg(id));
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}

} // namespace

class ConnectorGateTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { zabot::i18n::Translator::setLanguage(zabot::i18n::Lang::Pt); }

    void decisions_data()
    {
        QTest::addColumn<QString>("access");
        QTest::addColumn<QString>("approvals");
        QTest::addColumn<QString>("tool");
        QTest::addColumn<int>("action");
        QTest::addColumn<bool>("always");

        const int allow = int(ConnectorAction::Allow), ask = int(ConnectorAction::Ask), deny = int(ConnectorAction::Deny);
        QTest::newRow("allow") << "write" << "ask" << "search_posts" << allow << false;
        QTest::newRow("allow in read access") << "read" << "ask" << "search_posts" << allow << false;
        QTest::newRow("ask") << "write" << "ask" << "create_draft" << ask << false;
        QTest::newRow("ask, automatic bot") << "write" << "auto" << "create_draft" << allow << false;
        QTest::newRow("ask, automatic bot (allow)") << "write" << "allow" << "create_draft" << allow << false;
        QTest::newRow("ask, bot that refuses") << "write" << "deny" << "create_draft" << deny << false;
        QTest::newRow("ask in read access") << "read" << "auto" << "create_draft" << deny << false;
        QTest::newRow("ask_always") << "write" << "ask" << "post_now" << ask << true;
        QTest::newRow("ask_always, automatic bot") << "write" << "auto" << "post_now" << ask << true;
        QTest::newRow("ask_always, automatic bot (allow)") << "write" << "allow" << "post_now" << ask << true;
        QTest::newRow("ask_always, bot that refuses") << "write" << "deny" << "post_now" << deny << true;
        QTest::newRow("ask_always in read access") << "read" << "auto" << "post_now" << deny << false;
        QTest::newRow("ask_always wins over an earlier allow") << "write" << "auto" << "get_and_post_now" << ask << true;
        QTest::newRow("ask_always ignores case") << "write" << "auto" << "POST_NOW" << ask << true;
        QTest::newRow("deny") << "write" << "auto" << "delete_post" << deny << false;
        QTest::newRow("deny wins over an earlier allow") << "write" << "auto" << "get_then_delete_post" << deny << false;
        QTest::newRow("deny ignores case") << "write" << "auto" << "Delete_Post" << deny << false;
        QTest::newRow("unknown mode asks") << "write" << "auto" << "odd_tool" << ask << true;
        QTest::newRow("no rule asks") << "write" << "auto" << "something_else" << ask << true;
        QTest::newRow("no rule in read access") << "read" << "auto" << "something_else" << deny << false;
        QTest::newRow("unknown access is read") << "" << "auto" << "create_draft" << deny << false;
        QTest::newRow("unknown bot mode asks") << "write" << "" << "create_draft" << ask << false;
        QTest::newRow("allow is case-sensitive") << "write" << "auto" << "SEARCH_posts" << ask << true;
        QTest::newRow("a newline does not dodge a rule") << "write" << "auto" << "delete_post\nx" << deny << false;
        QTest::newRow("empty tool") << "write" << "auto" << "" << deny << false;
    }

    void decisions()
    {
        QFETCH(QString, access);
        QFETCH(QString, approvals);
        QFETCH(QString, tool);
        QFETCH(int, action);
        QFETCH(bool, always);

        const QJsonObject m = manifest({ rule("search*", "allow"), rule("get*", "allow"),
                                         rule("create*", "ask", true, "Criar rascunho"), rule("odd*", "sometimes", true),
                                         rule("*post_now", "ask_always", true, "Publicar"), rule("*delete*", "deny", true) });
        const ConnectorDecision d = ConnectorGate::evaluate(m, access, approvals, tool);
        QCOMPARE(int(d.action), action);
        QCOMPARE(d.always, always);
        QCOMPARE(d.reason.isEmpty(), d.action != ConnectorAction::Deny);
        QVERIFY(!d.reason.contains(QLatin1Char('%')));
    }

    void missingManifestIsDenied()
    {
        QCOMPARE(int(ConnectorGate::evaluate({}, "write", "auto", "search").action), int(ConnectorAction::Deny));
    }

    // A connector the owner added has no rules: it always asks, whatever the access or the bot's mode.
    void connectorWithoutRulesAsks()
    {
        for (const char *access : { "read", "write" }) {
            const ConnectorDecision d = ConnectorGate::evaluate(manifest({}), access, "auto", "search");
            QCOMPARE(int(d.action), int(ConnectorAction::Ask));
            QVERIFY(d.always);
            QVERIFY(!d.known);
        }
    }

    // Every rule of the connectors shipped with the app, tried as a tool name.
    void bundledConnectors()
    {
        const QStringList files = QDir(QStringLiteral(ZABOT_SOURCE_DIR "/ui/assets/connectors")).entryList({ "*.json" });
        QVERIFY(files.size() >= 10);
        for (const QString &file : files) {
            const QJsonObject m = bundled(QFileInfo(file).completeBaseName());
            QVERIFY2(!m.isEmpty(), qPrintable(file));
            for (const QJsonValue &rv : m.value("tools").toArray()) {
                const QJsonObject r = rv.toObject();
                const QString mode = r.value("mode").toString();
                const QString tool = r.value("match").toString().replace('*', 'x');
                const QByteArray where = (file + ": " + tool).toUtf8();
                QVERIFY2((QStringList{ "allow", "ask", "ask_always", "deny" }).contains(mode), where.constData());
                const ConnectorDecision automatic = ConnectorGate::evaluate(m, "write", "auto", tool);
                if (mode == QLatin1String("deny"))
                    QVERIFY2(automatic.action == ConnectorAction::Deny, where.constData());
                if (mode == QLatin1String("ask_always"))
                    QVERIFY2(automatic.action == ConnectorAction::Ask && automatic.always, where.constData());
                // Read-only access: nothing that writes gets through, not even with a card.
                if (r.value("write").toBool())
                    QVERIFY2(ConnectorGate::evaluate(m, "read", "auto", tool).action == ConnectorAction::Deny, where.constData());
            }
        }
        const QJsonObject x = bundled("x");
        QCOMPARE(int(ConnectorGate::evaluate(x, "write", "auto", "post_tweet").action), int(ConnectorAction::Ask));
        QCOMPARE(int(ConnectorGate::evaluate(x, "read", "auto", "post_tweet").action), int(ConnectorAction::Deny));
        QCOMPARE(int(ConnectorGate::evaluate(x, "read", "ask", "search_tweets").action), int(ConnectorAction::Allow));
        const QJsonObject github = bundled("github");
        QCOMPARE(int(ConnectorGate::evaluate(github, "read", "ask", "get_pull_request").action), int(ConnectorAction::Allow));
        QCOMPARE(int(ConnectorGate::evaluate(github, "write", "auto", "merge_pull_request").action), int(ConnectorAction::Ask));
    }

    // The card must show what is sent: nothing cut, no character that hides or reorders the text.
    void describeArguments()
    {
        const QString longText = QString(5000, QLatin1Char('a')) + QStringLiteral(" fim");
        QVERIFY(ConnectorGate::describeArguments({ { "text", longText } }).endsWith(QStringLiteral(" fim")));

        const QString multi = ConnectorGate::describeArguments({ { "text", "um\nmedia: falso.png" }, { "n", 3 },
                                                                 { "tags", QJsonArray{ "a", "ç" } }, { "x", QJsonValue::Null } });
        QCOMPARE(multi, QStringLiteral("n: 3\ntags: [\"a\",\"ç\"]\ntext: um\n    media: falso.png\nx: null"));

        const QString hidden = QStringLiteral("a") + QChar(0x202e) + QChar(0x200b) + QChar(0x07) + QChar(0xad);
        QCOMPARE(ConnectorGate::visibleText(hidden), QStringLiteral("a[U+202E][U+200B][U+0007][U+00AD]"));
        const char32_t tag = 0xe0041; // invisible "tag" letter
        QCOMPARE(ConnectorGate::visibleText(QString::fromUcs4(&tag, 1)), QStringLiteral("[U+E0041]"));
        const QString emoji = QStringLiteral("bom dia 👋🏽 café");
        QCOMPARE(ConnectorGate::visibleText(emoji), emoji);
        // Lone surrogates at the end must not read past the string.
        QCOMPARE(ConnectorGate::visibleText(QString(QChar(0xdb40))).size(), qsizetype(1));
        // Also inside nested values and keys.
        QVERIFY(ConnectorGate::describeArguments({ { "m", QJsonArray{ hidden } } }).contains(QStringLiteral("[U+202E]")));
    }

    // Only principals with the `connectors` scope see the connector tools; the orchestrator's roles do not.
    void hubScope()
    {
        zabot::hub::HubServer hub;
        const auto app = hub.createPrincipal("c", "bot|topic", "chat", 0, { "connectors" });
        QStringList names;
        for (const QJsonValue &v : zabot::hub::HubServer::toolSchemasForScopes(app.scopes))
            names << v.toObject().value("name").toString();
        names.sort();
        QCOMPARE(names, (QStringList{ "call_tool", "find_tools" }));
        for (const char *role : { "chat", "orchestrator", "implement", "review" }) {
            const auto p = hub.createPrincipal(role, "t", role, 0, {});
            QVERIFY2(!zabot::hub::HubServer::toolAllowed(p, "call_tool"), role);
        }
    }

    // The hub's code and the published schema name the same tools, with the same required arguments and scopes.
    void hubSchemaMatchesDocs()
    {
        QFile f(QStringLiteral(ZABOT_SOURCE_DIR "/docs/protocol/schemas/hub-tools.schema.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
        const QJsonObject defs = root.value("$defs").toObject();
        QHash<QString, QJsonObject> runtime;
        for (const QJsonValue &v : zabot::hub::HubServer::allToolSchemas()) {
            const QJsonObject t = v.toObject();
            runtime.insert(t.value("name").toString(), t);
        }
        for (const QJsonValue &tv : root.value("x-tools").toArray()) {
            const QJsonObject tool = tv.toObject();
            const QString name = tool.value("name").toString();
            const QJsonObject doc = defs.value(name).toObject();
            if (doc.isEmpty() || !runtime.contains(name))
                continue;
            const QJsonObject code = runtime.value(name).value("inputSchema").toObject();
            QVERIFY2(!code.isEmpty(), qPrintable(name));
            QCOMPARE(code.value("required").toArray(), doc.value("required").toArray());
            QCOMPARE(code.value("properties").toObject().keys(), doc.value("properties").toObject().keys());
            if (doc.contains(QStringLiteral("oneOf")))
                QCOMPARE(code.value(QStringLiteral("oneOf")), doc.value(QStringLiteral("oneOf")));
            const QJsonObject docProps = doc.value(QStringLiteral("properties")).toObject();
            const QJsonObject codeProps = code.value(QStringLiteral("properties")).toObject();
            for (auto it = docProps.begin(); it != docProps.end(); ++it) {
                const QJsonObject dp = it.value().toObject();
                if (dp.contains(QStringLiteral("pattern")))
                    QCOMPARE(codeProps.value(it.key()).toObject().value(QStringLiteral("pattern")),
                             dp.value(QStringLiteral("pattern")));
                for (const QString &k : { QStringLiteral("minItems"), QStringLiteral("maxItems"),
                                          QStringLiteral("uniqueItems") }) {
                    if (dp.contains(k))
                        QCOMPARE(codeProps.value(it.key()).toObject().value(k), dp.value(k));
                }
            }
            QStringList codeScopes, docScopes;
            for (const QJsonValue &s : runtime.value(name).value("x-scopes").toArray())
                codeScopes << s.toString();
            for (const QJsonValue &s : tool.value("scopes").toArray())
                docScopes << s.toString();
            codeScopes.sort();
            docScopes.sort();
            QCOMPARE(codeScopes, docScopes);
        }
    }
};

QTEST_GUILESS_MAIN(ConnectorGateTest)
#include "tst_connector_gate.moc"
