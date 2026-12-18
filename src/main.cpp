#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QTimer>
#include <QUrl>
#include <QDebug>
#include <QRegularExpression>

#include "core/AppItems.h"
#include "core/Bots.h"
#include "core/Chat.h"
#include "core/Features.h"
#include "core/ImageProviders.h"
#include "core/MarkdownSupport.h"

using namespace zabot;

static QObject *findQmlChild(QObject *root, const QString &classPart)
{
    if (!root)
        return nullptr;
    if (QString::fromLatin1(root->metaObject()->className()).contains(classPart))
        return root;
    const QObjectList kids = root->children();
    for (QObject *c : kids) {
        if (QObject *r = findQmlChild(c, classPart))
            return r;
    }
    return nullptr;
}


int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName("zabot");
    QCoreApplication::setApplicationName("zabot");
    QCoreApplication::setApplicationVersion("0.6.4");
    QQuickStyle::setStyle("Basic");

    // Backend singletons (context properties consumed by the recovered QML). Declared before
    // the engine so the engine is destroyed first and no QML binding re-evaluates against dead
    // context objects during shutdown.
    UiState ui;
    AppSingleton appState;
    appState.adoptUiState(&ui);
    BackgroundSingleton background;
    AttentionSingleton attention;
    AgentFoldersViewModel agentFolders;
    ActionsSingleton actions;
    AvatarsSingleton avatars;
    MarkdownSupport markdown;
    BotsViewModel bots;
    ApprovalsViewModel approvals;
    ConnectorsViewModel connectors;
    SetupViewModel setup;
    RoutinesViewModel routines(&bots);
    KnowledgeViewModel knowledge;
    ChatViewModel chat(&markdown, &bots, &approvals, &connectors, &knowledge, &routines);
    DraftsViewModel drafts;
    drafts.setBots(&bots);
    drafts.setConnectors(&connectors);
    UsageViewModel usage;
    RoomsViewModel rooms(&bots);
    RuntimesViewModel runtimes;
    StoreViewModel store(&knowledge);
    SearchViewModel search(&bots);
    ActivityViewModel activity;
    activity.setChat(&chat);
    activity.setBots(&bots);
    QObject::connect(&chat, &ChatViewModel::statusChanged, &activity, &ActivityViewModel::refresh);
    QObject::connect(&chat, &ChatViewModel::topicChanged, &activity, &ActivityViewModel::refresh);
    ConsolesViewModel consoles;
    BrowsersViewModel browsers;
    ChannelViewModel whatsapp("whatsapp", "WhatsApp");
    ChannelViewModel telegram("telegram", "Telegram");
    ChannelViewModel discord("discord", "Discord");
    UpdatesViewModel updates(nullptr, &bots);

    QQmlApplicationEngine engine;

    // Image providers used by Theme.icon() and Avatar.qml.
    engine.addImageProvider("icon", new IconImageProvider());
    engine.addImageProvider("avatar", new AvatarImageProvider());

    // C++ QML types instantiated directly from QML.
    qmlRegisterType<TerminalView>("Zabot", 1, 0, "TerminalView");
    qmlRegisterType<MessagesModel>("Zabot", 1, 0, "MessagesModel");

    QQmlContext *ctx = engine.rootContext();
    ctx->setContextProperty("App", &appState);
    ctx->setContextProperty("Ui", &ui);
    ctx->setContextProperty("Background", &background);
    ctx->setContextProperty("Updates", &updates);
    ctx->setContextProperty("Attention", &attention);
    ctx->setContextProperty("AgentFolders", &agentFolders);
    ctx->setContextProperty("Actions", &actions);
    ctx->setContextProperty("Avatars", &avatars);
    ctx->setContextProperty("Markdown", &markdown);
    ctx->setContextProperty("Bots", &bots);
    ctx->setContextProperty("Chat", &chat);
    ctx->setContextProperty("Connectors", &connectors);
    ctx->setContextProperty("Setup", &setup);
    ctx->setContextProperty("Routines", &routines);
    ctx->setContextProperty("Drafts", &drafts);
    ctx->setContextProperty("Usage", &usage);
    ctx->setContextProperty("Approvals", &approvals);
    ctx->setContextProperty("Rooms", &rooms);
    ctx->setContextProperty("Runtimes", &runtimes);
    ctx->setContextProperty("Knowledge", &knowledge);
    ctx->setContextProperty("Store", &store);
    ctx->setContextProperty("Search", &search);
    ctx->setContextProperty("Activity", &activity);
    ctx->setContextProperty("Consoles", &consoles);
    ctx->setContextProperty("Browsers", &browsers);
    ctx->setContextProperty("WhatsApp", &whatsapp);
    ctx->setContextProperty("Telegram", &telegram);
    ctx->setContextProperty("Discord", &discord);

    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Zabot/ui/qml/Main.qml")));
    if (engine.rootObjects().isEmpty())
        return 1;

    if (!qEnvironmentVariableIsEmpty("ZABOT_TEST_PROMPT")) {
        const QString prompt = qEnvironmentVariable("ZABOT_TEST_PROMPT");
        QTimer::singleShot(300, &chat, [&chat, prompt]() { chat.enqueue(prompt, {}); });
    }
    if (!qEnvironmentVariableIsEmpty("ZABOT_TEST_AUTOAPPROVE")) {
        QObject::connect(&approvals, &ApprovalsViewModel::pendingChanged, &app, [&approvals]() {
            const QVariantList pending = approvals.pending();
            if (!pending.isEmpty())
                QTimer::singleShot(250, &approvals, [&approvals, id = pending.first().toMap().value("id").toString()]() {
                    approvals.approve(id);
                });
        });
    }
    if (!qEnvironmentVariableIsEmpty("ZABOT_TEST_TOOLS")) {
        const QString key = qEnvironmentVariable("ZABOT_TEST_TOOLS");
        QTimer::singleShot(600, &app, [&engine, key]() {
            if (engine.rootObjects().isEmpty()) return;
            QObject *panel = findQmlChild(engine.rootObjects().first(), QStringLiteral("ToolsPanel"));
            if (panel) QMetaObject::invokeMethod(panel, "show", Q_ARG(QVariant, key));
        });
    }
    if (!qEnvironmentVariableIsEmpty("ZABOT_TEST_SETTINGS_PAGE")) {
        const QString page = qEnvironmentVariable("ZABOT_TEST_SETTINGS_PAGE");
        QTimer::singleShot(1000, &app, [&engine, page]() {
            if (engine.rootObjects().isEmpty()) return;
            QObject *panel = findQmlChild(engine.rootObjects().first(), QStringLiteral("SettingsPanel"));
            qDebug() << "SETTINGS PANEL" << panel;
            if (panel) QMetaObject::invokeMethod(panel, "open", Q_ARG(QVariant, page), Q_ARG(QVariant, QVariantMap()));
        });
    }
    if (!qEnvironmentVariableIsEmpty("ZABOT_TEST_CONSOLE")) {
        QTimer::singleShot(300, &app, [&consoles, &bots]() {
            const QString id = consoles.open(QStringLiteral("codador"), bots.workdirPath(QStringLiteral("codador")), 80, 24);
            QTimer::singleShot(1500, &consoles, [&consoles, id]() { consoles.sendText(id, QStringLiteral("echo ola-pty\n")); });
            QTimer::singleShot(3500, &consoles, [&consoles, id]() {
                qDebug() << "TERM RAW:" << consoles.text(id);
            });
        });
    }
    if (!qEnvironmentVariableIsEmpty("ZABOT_TEST_ROUTINE")) {
        QTimer::singleShot(300, &app, [&app, &routines]() {
            QVariantMap form = routines.blank(QStringLiteral("codador"));
            form.insert("title", QStringLiteral("Teste rápido"));
            form.insert("instruction", QStringLiteral("Responda apenas: ROTINA OK"));
            routines.save(QStringLiteral("codador"), form);
            const QVariantList list = routines.forBot(QStringLiteral("codador"));
            const QString id = list.isEmpty() ? QString() : list.last().toMap().value("id").toString();
            qDebug() << "ROUTINE SAVED" << id;
            if (!id.isEmpty()) {
                routines.runNow(QStringLiteral("codador"), id);
                QTimer::singleShot(25000, &app, [&routines, id]() {
                    qDebug() << "ROUTINE RUNS" << routines.runs(QStringLiteral("codador"), id);
                });
            }
        });
    }
    if (!qEnvironmentVariableIsEmpty("ZABOT_TEST_ROOM")) {
        QTimer::singleShot(300, &app, [&app, &rooms]() {
            const QString id = rooms.create(QStringLiteral("Canal teste"), QVariantList{ QStringLiteral("codador") }, QStringLiteral("codador"));
            qDebug() << "ROOM CREATED" << id;
            if (!id.isEmpty()) {
                rooms.post(id, QStringLiteral("Responda apenas: CANAL OK"));
                QTimer::singleShot(25000, &app, [&rooms, id]() {
                    qDebug() << "ROOM HISTORY" << rooms.history(id);
                });
            }
        });
    }
    const int quitMs = qEnvironmentVariableIntValue("ZABOT_TEST_QUIT_MS");
    if (quitMs > 0)
        QTimer::singleShot(quitMs, &app, &QCoreApplication::quit);
    if (!qEnvironmentVariableIsEmpty("ZABOT_SMOKE_TEST"))
        QTimer::singleShot(1500, &app, &QCoreApplication::quit);

    return app.exec();
}
