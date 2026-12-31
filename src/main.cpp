#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>
#include <QDebug>
#include <QDir>
#include <QImage>
#include <QPainter>
#include "core/Util.h"
#include <QtWebEngineQuick/QtWebEngineQuick>

#include "core/AppItems.h"
#include "core/Bots.h"
#include "core/Chat.h"
#include "core/Features.h"
#include "core/ImageProviders.h"
#include "core/MarkdownSupport.h"
#include "core/i18n/Translator.h"
#include "client/LocalCore.h"
#include "ui/dev/DevSessionModel.h"
#include "ui/dev/DevViewModel.h"

using namespace zabot;

int main(int argc, char *argv[])
{
    QtWebEngineQuick::initialize();
    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName("zabot");
    QCoreApplication::setApplicationName("zabot");
    // The desktop finds the name and the icon of the window by this id (ADR-0002).
    QGuiApplication::setDesktopFileName(QStringLiteral("io.github.alexandrezanata.Zabot"));
    QCoreApplication::setApplicationVersion("0.6.4");
    QQuickStyle::setStyle("Basic");
    // The screens are written in PT-BR only: do not mix in catalog messages in the system's language.
    i18n::Translator::setLanguage(i18n::Lang::Pt);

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
    actions.setMarkdown(&markdown);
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
    setup.setRuntimes(&runtimes);
    StoreViewModel store(&knowledge);
    SearchViewModel search(&bots);
    ActivityViewModel activity;
    activity.setChat(&chat);
    activity.setBots(&bots);
    QObject::connect(&chat, &ChatViewModel::statusChanged, &activity, &ActivityViewModel::refresh);
    QObject::connect(&chat, &ChatViewModel::topicChanged, &activity, &ActivityViewModel::refresh);
    ConsolesViewModel consoles;
    BrowsersViewModel browsers;
    chat.setBrowsers(&browsers);
    ChannelViewModel whatsapp("whatsapp", "WhatsApp");
    ChannelViewModel telegram("telegram", "Telegram");
    ChannelViewModel discord("discord", "Discord");
    whatsapp.setBots(&bots);
    telegram.setBots(&bots);
    discord.setBots(&bots);
    chat.setWhatsApp(&whatsapp);
    for (ChannelViewModel *ch : { &whatsapp, &telegram, &discord }) {
        QObject::connect(ch, &ChannelViewModel::messageReceived, &routines,
                         [&routines](const QString &platform, const QString &, const QJsonObject &ev) {
            routines.fireEvent(platform, QStringLiteral("message"), ev.toVariantMap());
        });
    }
    UpdatesViewModel updates(nullptr, &bots);
    // The dev mode runs in the enterprise core, in a thread of its own and with its own data folder (ADR-0022, INV-12).
    const QString coreDir = coreDataDir();
    ui::DevViewModel dev;
    client::LocalCore core;
    core.start(coreDir);
    dev.setCore(&core, coreDir);

    QQmlApplicationEngine engine;

    // Image providers used by Theme.icon() and Avatar.qml.
    engine.addImageProvider("icon", new IconImageProvider());
    engine.addImageProvider("avatar", new AvatarImageProvider());

    // C++ QML types instantiated directly from QML.
    qmlRegisterType<TerminalView>("Zabot", 1, 0, "TerminalView");
    qmlRegisterType<MessagesModel>("Zabot", 1, 0, "MessagesModel");
    qmlRegisterType<ui::DevSessionModel>("Zabot", 1, 0, "DevSessionModel");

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
    ctx->setContextProperty("Dev", &dev);

    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Zabot/ui/qml/startup.qml")));
    QObject *splash = engine.rootObjects().isEmpty() ? nullptr : engine.rootObjects().first();
    bool mainLoaded = false;
    auto loadMain = [&]() {
        if (mainLoaded) return;
        mainLoaded = true;
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Zabot/ui/qml/Main.qml")));
        if (splash)
            splash->deleteLater();
    };
    QTimer::singleShot(120, &app, loadMain);
    QTimer::singleShot(400, &app, loadMain); // safety net if the first timer is delayed

    // Verification hooks (all optional, environment-driven).
    if (!qEnvironmentVariableIsEmpty("ZABOT_TEST_PROMPT")) {
        const QString prompt = qEnvironmentVariable("ZABOT_TEST_PROMPT");
        QTimer::singleShot(300, &chat, [&chat, prompt]() { chat.enqueue(prompt, {}); });
    }
    // Answers the first open question card with option 0 (drives ask_user/propose_routine flows).
    if (!qEnvironmentVariableIsEmpty("ZABOT_TEST_ANSWER_CARD")) {
        QObject::connect(&chat, &ChatViewModel::statusChanged, &app, [&app, &chat]() {
            static bool pending = false;
            if (pending)
                return;
            const QVariantMap q = chat.messages()->openQuestion();
            if (q.isEmpty())
                return;
            pending = true;
            const QString id = q.value("messageId").toString();
            QTimer::singleShot(400, &app, [&chat, id]() { chat.answer(id, 0); });
        });
    }
    // Drives the updater state machine against the fake candidate/pkexec test hooks.
    if (!qEnvironmentVariableIsEmpty("ZABOT_TEST_UPDATE_DOWNLOAD")) {
        QTimer::singleShot(3500, &app, [&updates]() { updates.download(); });
        auto *poll = new QTimer(&app);
        poll->setInterval(500);
        QObject::connect(poll, &QTimer::timeout, &app, [&app, &updates, poll]() {
            const QString phase = updates.phase();
            qWarning() << "[updates-test] poll phase=" << phase << "restartWhenIdle=" << updates.restartWhenIdle();
            if (phase == QLatin1String("ready")) {
                poll->stop();
                if (!qEnvironmentVariableIsEmpty("ZABOT_TEST_UPDATE_CANCEL_RESTART")) {
                    updates.restart(false);
                    QTimer::singleShot(600, &app, [&updates]() { updates.cancelRestart(); });
                } else {
                    updates.restart(!qEnvironmentVariableIsEmpty("ZABOT_TEST_UPDATE_FORCE_RESTART"));
                }
            } else if (phase == QLatin1String("failed")) {
                poll->stop();
            }
        });
        poll->start();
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
    // Starts a real WhatsApp QR link through the app and renders each QR matrix to
    // channels/link-qr.png (for scanning with the phone) on the test data dir.
    if (!qEnvironmentVariableIsEmpty("ZABOT_TEST_LINK_WHATSAPP")) {
        QTimer::singleShot(1800, &app, [&whatsapp]() { whatsapp.link(QStringLiteral("qr"), QString()); });
        auto *linkPoll = new QTimer(&app);
        linkPoll->setInterval(1000);
        QObject::connect(linkPoll, &QTimer::timeout, &app, [&whatsapp, linkPoll]() {
            static QString lastMatrix;
            const QVariantMap st = whatsapp.linkStatus();
            const QVariantList matrix = st.value("matrix").toList();
            if (!matrix.isEmpty()) {
                QStringList rows;
                for (const QVariant &rv : matrix)
                    rows << rv.toString();
                const QString joined = rows.join(QLatin1Char('/'));
                if (joined != lastMatrix) {
                    lastMatrix = joined;
                    const int cells = rows.first().size();
                    const int scale = 10;
                    const int quiet = 2;
                    QImage img((cells + 2 * quiet) * scale, (rows.size() + 2 * quiet) * scale, QImage::Format_RGB32);
                    img.fill(Qt::white);
                    QPainter painter(&img);
                    painter.fillRect(0, 0, img.width(), img.height(), Qt::white);
                    for (int y = 0; y < rows.size(); ++y) {
                        const QString row = rows.at(y);
                        for (int x = 0; x < row.size(); ++x) {
                            if (row.at(x) == QLatin1Char('1'))
                                painter.fillRect(QRect((x + quiet) * scale, (y + quiet) * scale, scale, scale), Qt::black);
                        }
                    }
                    painter.end();
                    const QString qrPath = dataDir() + QStringLiteral("/channels/link-qr.png");
                    QDir().mkpath(QFileInfo(qrPath).absolutePath());
                    if (img.save(qrPath, "PNG"))
                        qWarning() << "[wa-test] qr atualizado:" << qrPath;
                }
            }
            const QVariantList nums = whatsapp.numbers();
            for (const QVariant &nv : nums) {
                if (nv.toMap().value("state").toString() == QLatin1String("online")) {
                    qWarning() << "[wa-test] online numero=" << nv.toMap().value("id");
                    linkPoll->stop();
                    break;
                }
            }
            const QString err = st.value("error").toString();
            if (!err.isEmpty()) {
                qWarning() << "[wa-test] link erro:" << err;
                linkPoll->stop();
            }
        });
        linkPoll->start();
    }
    // Saves the main window to a file every second: the before and after pictures of a screen (INV-02).
    if (const QString shot = qEnvironmentVariable("ZABOT_TEST_SCREENSHOT"); !shot.isEmpty()) {
        auto *camera = new QTimer(&app);
        QObject::connect(camera, &QTimer::timeout, &app, [&engine, shot]() {
            if (auto *window = engine.rootObjects().isEmpty() ? nullptr : qobject_cast<QQuickWindow *>(engine.rootObjects().last()))
                window->grabWindow().save(shot);
        });
        camera->start(1000);
    }
    const int quitMs = qEnvironmentVariableIntValue("ZABOT_TEST_QUIT_MS");
    if (quitMs > 0)
        QTimer::singleShot(quitMs, &app, &QCoreApplication::quit);
    if (!qEnvironmentVariableIsEmpty("ZABOT_SMOKE_TEST"))
        QTimer::singleShot(1500, &app, &QCoreApplication::quit);

    return app.exec();
}
