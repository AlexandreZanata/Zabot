// Headless Zabot daemon (`zabotd`, ADR-0001, ADR-0016).
// Runs under `systemd --user` (Type=notify + WatchdogSec) or standalone, owning the single
// SQLite StoreWriter, PolicyEngine, AuditLog, and core.sock Unix domain RPC server.

#include "RpcServer.h"
#include "../core/InProcessCore.h"
#include "../core/i18n/Translator.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSocketNotifier>
#include <QTimer>

#include <signal.h>
#include <unistd.h>

#ifdef ZABOT_HAVE_SYSTEMD
#include <systemd/sd-daemon.h>
#endif

namespace {

int g_sigPipe[2] = { -1, -1 };

void signalHandler(int sig)
{
    const char b = static_cast<char>(sig);
    const ssize_t ignored = ::write(g_sigPipe[1], &b, 1);
    (void)ignored;
}

QString defaultDataDir()
{
    const QString env = qEnvironmentVariable("ZABOT_DATA_DIR");
    if (!env.isEmpty())
        return env;
    QString xdg = qEnvironmentVariable("XDG_DATA_HOME");
    if (xdg.isEmpty())
        xdg = QDir::homePath() + QStringLiteral("/.local/share");
    return xdg + QStringLiteral("/zabot-orq");
}

int recordStartupAttempt(const QString &dataDir)
{
    const QString path = dataDir + QStringLiteral("/update-rollback.json");
    QJsonObject obj;
    QFile f(path);
    if (f.open(QIODevice::ReadOnly)) {
        const auto doc = QJsonDocument::fromJson(f.readAll());
        if (doc.isObject()) obj = doc.object();
        f.close();
    }
    const int failures = obj.value(QStringLiteral("consecutive_failures")).toInt(0) + 1;
    obj.insert(QStringLiteral("consecutive_failures"), failures);
    obj.insert(QStringLiteral("last_start_ms"), QDateTime::currentMSecsSinceEpoch());
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
        f.close();
    }
    return failures;
}

void markStartupHealthy(const QString &dataDir)
{
    const QString path = dataDir + QStringLiteral("/update-rollback.json");
    QJsonObject obj;
    obj.insert(QStringLiteral("consecutive_failures"), 0);
    obj.insert(QStringLiteral("last_healthy_ms"), QDateTime::currentMSecsSinceEpoch());
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
        f.close();
    }
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zabotd"));
    app.setApplicationVersion(QStringLiteral("0.6.4"));

    zabot::i18n::Translator::setLanguage(zabot::i18n::Translator::detectFromEnvironment());

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Zabot headless orchestrator daemon"));
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption dataDirOpt(QStringLiteral("data-dir"), QStringLiteral("Data directory (ZABOT_DATA_DIR)"), QStringLiteral("dir"));
    QCommandLineOption socketOpt(QStringLiteral("socket"), QStringLiteral("Unix RPC socket path"), QStringLiteral("path"));
    QCommandLineOption projectOpt(QStringLiteral("project"), QStringLiteral("Default project root for .zabot/policy.toml"), QStringLiteral("dir"));
    QCommandLineOption managedOpt(QStringLiteral("managed-policy-dir"), QStringLiteral("Managed policy directory"), QStringLiteral("dir"),
                                  QStringLiteral("/etc/zabot-orq/policy.d"));
    QCommandLineOption langOpt(QStringLiteral("lang"), QStringLiteral("Language (pt|en)"), QStringLiteral("code"));

    parser.addOption(dataDirOpt);
    parser.addOption(socketOpt);
    parser.addOption(projectOpt);
    parser.addOption(managedOpt);
    parser.addOption(langOpt);
    parser.process(app);

    if (parser.isSet(langOpt))
        zabot::i18n::Translator::setLanguageCode(parser.value(langOpt));

    const QString dataDir = parser.isSet(dataDirOpt) ? parser.value(dataDirOpt) : defaultDataDir();
    const QString socketPath = parser.isSet(socketOpt)
        ? parser.value(socketOpt)
        : zabot::daemon::RpcServer::defaultSocketPath();

    QDir().mkpath(dataDir);
    const int attemptCount = recordStartupAttempt(dataDir);

    zabot::core::InProcessCore core;
    QString err;
    // The lock of the data folder comes first: opening the core settles sessions that a running core may still be using.
    zabot::daemon::RpcServer server(&core);
    if (!server.start(socketPath, dataDir + QStringLiteral("/core.lock"), &err)) {
        fprintf(stderr, "%s\n", qPrintable(err));
        return 1;
    }
    if (!core.init(dataDir, parser.value(projectOpt), parser.value(managedOpt), &err)) {
        fprintf(stderr, "%s\n", qPrintable(err));
        return 1;
    }

    if (attemptCount >= 3) {
        zabot::store::EventInput warn;
        warn.type = QStringLiteral("daemon.rollback_recommended");
        warn.streamId = QStringLiteral("daemon");
        warn.payload.insert(QStringLiteral("consecutive_failures"), attemptCount);
        core.writer().enqueueEvent(std::move(warn));
    }

    // Async-signal-safe SIGINT/SIGTERM handling via self-pipe + QSocketNotifier.
    if (::pipe(g_sigPipe) == 0) {
        auto *sigNotifier = new QSocketNotifier(g_sigPipe[0], QSocketNotifier::Read, &app);
        QObject::connect(sigNotifier, &QSocketNotifier::activated, &app, [&app](QSocketDescriptor) {
            char buf[32];
            const ssize_t ignored = ::read(g_sigPipe[0], buf, sizeof(buf));
            (void)ignored;
            app.quit();
        });
        ::signal(SIGINT, signalHandler);
        ::signal(SIGTERM, signalHandler);
    }

    QObject::connect(&server, &zabot::daemon::RpcServer::shutdownRequested, &app, &QCoreApplication::quit);

    // Periodic maintenance (every 5 min): PRAGMA optimize + passive WAL checkpoint (no blocking).
    QTimer maintTimer;
    maintTimer.setInterval(5 * 60 * 1000);
    QObject::connect(&maintTimer, &QTimer::timeout, &core, [&core]() {
        core.writer().enqueueWrite([](zabot::store::Database &db, QString *) {
            db.optimize();
            db.checkpointPassive();
            return true;
        });
    });
    maintTimer.start();

    // Mark healthy once event loop runs cleanly for 2 seconds (or immediately after startup ok).
    markStartupHealthy(dataDir);

    zabot::store::EventInput started;
    started.type = QStringLiteral("daemon.started");
    started.streamId = QStringLiteral("daemon");
    started.payload.insert(QStringLiteral("socket"), socketPath);
    started.payload.insert(QStringLiteral("lang"), zabot::i18n::Translator::currentCode());
    core.writer().enqueueEvent(std::move(started));

#ifdef ZABOT_HAVE_SYSTEMD
    sd_notify(0, "READY=1");
    uint64_t watchdogUsec = 0;
    QTimer watchdogTimer;
    if (sd_watchdog_enabled(0, &watchdogUsec) > 0 && watchdogUsec > 0) {
        const int intervalMs = qMax(1000, static_cast<int>(watchdogUsec / 2000));
        watchdogTimer.setInterval(intervalMs);
        QObject::connect(&watchdogTimer, &QTimer::timeout, &app, []() {
            sd_notify(0, "WATCHDOG=1");
        });
        watchdogTimer.start();
    }
#endif

    fprintf(stdout, "%s\n", qPrintable(zabot::i18n::tr("daemon.started", { socketPath })));
    fflush(stdout);

    const int rc = app.exec();

#ifdef ZABOT_HAVE_SYSTEMD
    sd_notify(0, "STOPPING=1");
#endif
    zabot::store::EventInput stopped;
    stopped.type = QStringLiteral("daemon.stopped");
    stopped.streamId = QStringLiteral("daemon");
    core.writer().appendEventSync(std::move(stopped));

    server.stop();
    core.shutdown();
    if (g_sigPipe[0] >= 0) ::close(g_sigPipe[0]);
    if (g_sigPipe[1] >= 0) ::close(g_sigPipe[1]);
    return rc;
}
