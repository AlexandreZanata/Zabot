#include "DevCommands.h"

#include "client/LocalCore.h"
#include "core/goals/RunStore.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTextStream>

#include <cerrno>
#include <csignal>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace zabot::ctl {

namespace {

QString s(const char *t) { return QString::fromUtf8(t); }

QTextStream &out()
{
    static QTextStream t(stdout);
    return t;
}

QTextStream &err()
{
    static QTextStream t(stderr);
    return t;
}

int fail(const QString &text, int code = 1)
{
    out().flush();
    err() << text << "\n";
    err().flush();
    return code;
}

bool takeFlag(QStringList &args, const char *name) { return args.removeAll(s(name)) > 0; }

QString takeOption(QStringList &args, const char *name)
{
    const qsizetype i = args.indexOf(s(name));
    if (i < 0 || i + 1 >= args.size())
        return {};
    const QString v = args.at(i + 1);
    args.remove(i, 2);
    return v;
}

QString gigabytes(double bytes) { return s("%1 GB").arg(bytes / 1e9, 0, 'f', bytes < 1e10 ? 2 : 1); }

int usage()
{
    return fail(s("Uso:\n"
                  "  zabotctl project list | add <pasta | dono/repositório> [--init] [--allow-write] | remove <projeto>\n"
                  "  zabotctl session new <projeto> [--title T] [--temporary | --readonly]\n"
                  "  zabotctl session send <sessão> <texto…> | show | changes | diff [arquivo] | deliver [--title T] [--draft] | close [--discard] | reopen <recibo>\n"
                  "  zabotctl team show | set <papel>=<agente>[:<modelo>[:<esforço>[+ultracode][:<espaço>]]]… [--project ID]\n"
                  "      papéis: orchestrator, heavy, implement, review, memory\n"
                  "  zabotctl space list | create <nome> | add <espaço> <agente> | login <espaço> <agente>\n"
                  "  zabotctl memory status | install [--file ARQUIVO] | search <projeto> <texto…> | recent <projeto> | read <projeto> <página>\n"
                  "  zabotctl disk status | scan [--repo PASTA]… | clean [--own] [--caches] [PASTA…] --yes\n"
                  "  zabotctl dev <método> ['{json}']"));
}

class Core
{
public:
    Core()
    {
        QString error;
        const QString root = goals::dataRoot(&error);
        if (root.isEmpty()) {
            m_error = error;
            return;
        }
        QObject::connect(&m_core, &client::LocalCore::failed, &m_core, [this](const QString &e) { m_error = e; });
        m_core.start(root);
    }
    // A command line program has nothing to draw: it may wait here.
    bool ask(const QString &method, const QJsonObject &params, QJsonObject *result)
    {
        if (!m_error.isEmpty() && !m_core.isReady())
            return false;
        QEventLoop loop;
        bool answered = false, good = false;
        m_core.call(method, params, [&](bool ok, const QJsonObject &r, int, const QString &e) {
            good = ok;
            *result = r;
            m_error = e;
            answered = true;
            loop.quit();
        });
        if (!answered)
            loop.exec();
        return good;
    }
    client::LocalCore &core() { return m_core; }
    QString error() const { return m_error; }

private:
    client::LocalCore m_core;
    QString m_error;
};

int print(Core &core, const QString &method, const QJsonObject &params = {})
{
    QJsonObject r;
    if (!core.ask(method, params, &r))
        return fail(core.error());
    out() << QJsonDocument(r).toJson(QJsonDocument::Indented);
    out().flush();
    return 0;
}

int projectCommand(const QString &sub, QStringList args)
{
    Core core;
    QJsonObject r;
    if (sub == s("list")) {
        if (!core.ask(s("projects/list"), {}, &r))
            return fail(core.error());
        for (const QJsonValue &v : r.value("projects").toArray()) {
            const QJsonObject p = v.toObject();
            out() << p.value("project_id").toString() << "\t" << p.value("name").toString() << "\t" << p.value("root_path").toString() << "\n";
            for (const QJsonValue &w : p.value("sessions").toArray()) {
                const QJsonObject d = w.toObject();
                out() << "    " << d.value("session_id").toString() << "\t" << d.value("state").toString() << "\t" << d.value("title").toString() << "\n";
            }
        }
        out().flush();
        return 0;
    }
    if (sub == s("add")) {
        QJsonObject p{ { "init", takeFlag(args, "--init") }, { "allow_write", takeFlag(args, "--allow-write") }, { "github_account", takeOption(args, "--account") } };
        if (args.size() != 1)
            return usage();
        const QFileInfo folder(args.first());
        p.insert(folder.isDir() ? s("path") : s("github_repo"), folder.isDir() ? folder.absoluteFilePath() : args.first());
        return print(core, s("projects/add"), p);
    }
    if (sub == s("remove") && args.size() == 1)
        return print(core, s("projects/remove"), { { "project_id", args.first() } });
    return usage();
}

int sendAndFollow(Core &core, const QString &id, const QString &text)
{
    QEventLoop loop;
    QString state;
    bool started = false, midLine = false;
    QObject::connect(&core.core(), &core::CoreApi::eventReceived, &loop, [&](const QJsonObject &e) {
        const QJsonObject p = e.value("payload").toObject();
        if (p.value("session_id").toString() != id)
            return;
        const QString type = e.value("type").toString();
        if (type == s("dev.stream") && !p.value("text").toString().isEmpty()) {
            out() << p.value("text").toString();
            out().flush();
            midLine = true;
        } else if (type == s("dev.session_changed")) {
            state = p.value("state").toString();
            started = started || state == s("preparing") || state == s("working");
            if (started && (state == s("idle") || state == s("held")))
                loop.quit();
        }
    });
    QJsonObject r;
    if (!core.ask(s("sessions/send"), { { "session_id", id }, { "text", text } }, &r))
        return fail(core.error());
    if (state.isEmpty() || !started || (state != s("idle") && state != s("held")))
        loop.exec();
    if (midLine)
        out() << "\n";
    if (!core.ask(s("sessions/get"), { { "session_id", id } }, &r))
        return fail(core.error());
    const QJsonObject last = r.value("messages").toArray().last().toObject();
    if (last.value("details").toObject().value("error").toBool())
        return fail(last.value("text").toString());
    for (const QJsonValue &v : r.value("approvals").toArray())
        out() << s("Aguarda você: ") << v.toObject().value("title").toString() << "  (" << v.toObject().value("approval_id").toString() << ")\n";
    out().flush();
    return 0;
}

int sessionCommand(const QString &sub, QStringList args)
{
    Core core;
    const QString title = takeOption(args, "--title");
    if (sub == s("new")) {
        const QString mode = takeFlag(args, "--temporary") ? s("temporary") : takeFlag(args, "--readonly") ? s("readonly") : s("project");
        return args.size() == 1 ? print(core, s("sessions/open"), { { "project_id", args.first() }, { "mode", mode }, { "title", title } }) : usage();
    }
    if (args.isEmpty())
        return usage();
    const QString id = args.takeFirst();
    if (sub == s("reopen"))
        return print(core, s("sessions/reopen"), { { "receipt_id", id } });
    QJsonObject p{ { "session_id", id } };
    if (sub == s("send") && !args.isEmpty())
        return sendAndFollow(core, id, args.join(QLatin1Char(' ')));
    if (sub == s("show"))
        return print(core, s("sessions/get"), p);
    if (sub == s("changes"))
        return print(core, s("sessions/changes"), p);
    if (sub == s("diff")) {
        p.insert("path", args.value(0));
        QJsonObject r;
        if (!core.ask(s("sessions/diff"), p, &r))
            return fail(core.error());
        out() << r.value("diff").toString();
        out().flush();
        return 0;
    }
    if (sub == s("close")) {
        p.insert("discard", takeFlag(args, "--discard"));
        return print(core, s("sessions/close"), p);
    }
    if (sub == s("deliver")) {
        if (!title.isEmpty())
            p.insert("title", title);
        if (takeFlag(args, "--draft"))
            p.insert("draft", true);
        // The answer comes after the push; memory, receipt and cleanup follow. Leaving earlier would cut them short.
        QEventLoop loop;
        bool ended = false;
        QObject::connect(&core.core(), &core::CoreApi::eventReceived, &loop, [&](const QJsonObject &e) {
            const QString state = e.value("payload").toObject().value("state").toString();
            if (e.value("type").toString() == s("dev.session_changed") && e.value("payload").toObject().value("session_id").toString() == id
                && (state == s("idle") || state == s("held"))) {
                ended = true;
                loop.quit();
            }
        });
        const int code = print(core, s("sessions/deliver"), p);
        if (code == 0 && !ended)
            loop.exec();
        QJsonObject r;
        if (code == 0 && core.ask(s("sessions/get"), p, &r)) {
            out() << r.value("messages").toArray().last().toObject().value("text").toString() << "\n"
                  << r.value("session").toObject().value("state_reason").toString() << "\n";
            out().flush();
        }
        return code;
    }
    return usage();
}

int teamCommand(const QString &sub, QStringList args)
{
    Core core;
    const QString project = takeOption(args, "--project");
    QJsonObject p{ { "scope", project.isEmpty() ? "global" : "project" }, { "scope_id", project } };
    if (sub == s("show"))
        return print(core, s("team/get"), p);
    if (sub != s("set") || args.isEmpty())
        return usage();
    QJsonArray entries;
    for (const QString &a : args) {
        const QStringList who = a.section(QLatin1Char('='), 1).split(QLatin1Char(':'));
        // Models may contain ':' only in their own part, so the parts after it are optional and in order.
        const QString effort = who.value(2);
        entries.append(QJsonObject{ { "role", a.section(QLatin1Char('='), 0, 0) }, { "agent", who.value(0) }, { "model", who.value(1) },
                                    { "effort", effort.section(QLatin1Char('+'), 0, 0) }, { "ultracode", effort.section(QLatin1Char('+'), 1) == s("ultracode") },
                                    { "space_id", who.value(3) } });
    }
    p.insert("entries", entries);
    return print(core, s("team/set"), p);
}

int spaceCommand(const QString &sub, const QStringList &args)
{
    Core core;
    if (sub == s("list"))
        return print(core, s("spaces/list"));
    if (sub == s("create") && !args.isEmpty())
        return print(core, s("spaces/create"), { { "name", args.join(QLatin1Char(' ')) } });
    if (args.size() != 2)
        return usage();
    QJsonObject p{ { "space_id", args.at(0) == s("-") ? QString() : args.at(0) }, { "agent", args.at(1) } };
    if (sub == s("add"))
        return print(core, s("spaces/add_account"), p);
    if (sub != s("login") && sub != s("logout"))
        return usage();
    p.insert("action", sub);
    QJsonObject r;
    if (!core.ask(s("spaces/login"), p, &r))
        return fail(core.error());
    core.core().stop(); // the sign-in may take long; the core is free for others meanwhile
    const QJsonObject env = r.value("env").toObject();
    for (auto it = env.begin(); it != env.end(); ++it)
        qputenv(it.key().toUtf8().constData(), it.value().toString().toUtf8());
    QProcess login;
    login.setProcessChannelMode(QProcess::ForwardedChannels);
    login.setInputChannelMode(QProcess::ForwardedInputChannel);
    QStringList argv;
    for (const QJsonValue &v : r.value("args").toArray())
        argv << v.toString();
    login.start(r.value("program").toString(), argv);
    if (!login.waitForStarted())
        return fail(login.errorString());
    login.waitForFinished(-1);
    return login.exitCode();
}

int memoryCommand(const QString &sub, QStringList args)
{
    Core core;
    if (sub == s("status"))
        return print(core, s("memory/status"));
    if (sub == s("install")) {
        const QString file = takeOption(args, "--file");
        return print(core, s("memory/install"), { { "file", file.isEmpty() ? file : QFileInfo(file).absoluteFilePath() } });
    }
    if (args.isEmpty())
        return usage();
    const QString project = args.takeFirst();
    if (sub == s("search") && !args.isEmpty())
        return print(core, s("memory/search"), { { "project_id", project }, { "query", args.join(QLatin1Char(' ')) } });
    if (sub == s("recent"))
        return print(core, s("memory/recent"), { { "project_id", project } });
    if (sub == s("read") && args.size() == 1) {
        QJsonObject r;
        if (!core.ask(s("memory/read"), { { "project_id", project }, { "path", args.first() } }, &r))
            return fail(core.error());
        out() << r.value("body").toString() << "\n";
        out().flush();
        return 0;
    }
    return usage();
}

int diskCommand(const QString &sub, QStringList args)
{
    const bool json = takeFlag(args, "--json");
    Core core;
    QJsonObject r;
    if (sub == s("status")) {
        if (json)
            return print(core, s("disk/status"));
        if (!core.ask(s("disk/status"), {}, &r))
            return fail(core.error());
        out() << s("Zabot usa %1 de %2. Livre no disco: %3.\n").arg(gigabytes(r.value("used_bytes").toDouble()), gigabytes(r.value("limit_bytes").toDouble()),
                                                                    gigabytes(r.value("free_bytes").toDouble()))
              << s("  cópias temporárias %1 · caches %2 · área de espera %3 · memória %4\n")
                         .arg(gigabytes(r.value("slots_bytes").toDouble()), gigabytes(r.value("caches_bytes").toDouble()),
                              gigabytes(r.value("holding_bytes").toDouble()), gigabytes(r.value("memory_bytes").toDouble()));
        for (const QJsonValue &v : r.value("held").toArray())
            out() << s("  mantida: %1 — %2\n").arg(v.toObject().value("title").toString(), v.toObject().value("state_reason").toString());
        out().flush();
        return 0;
    }
    if (sub == s("scan")) {
        QJsonArray repositories;
        for (QString repo = takeOption(args, "--repo"); !repo.isEmpty(); repo = takeOption(args, "--repo"))
            repositories.append(QFileInfo(repo).absoluteFilePath());
        if (json)
            return print(core, s("disk/scan"), { { "repositories", repositories } });
        if (!core.ask(s("disk/scan"), { { "repositories", repositories } }, &r))
            return fail(core.error());
        double total = 0, removable = 0;
        for (const QJsonValue &v : r.value("items").toArray()) {
            const QJsonObject o = v.toObject();
            const double bytes = o.value("bytes").toDouble();
            total += bytes;
            if (o.value("removable").toBool())
                removable += bytes;
            out() << (o.value("removable").toBool() ? s("pode apagar  ") : s("fica         ")) << gigabytes(bytes).rightJustified(9) << "  " << o.value("path").toString()
                  << (o.value("reason").toString().isEmpty() ? QString() : s("  — ") + o.value("reason").toString()) << "\n";
        }
        out() << s("\n%1 no total; %2 podem ser apagados. Nada foi alterado.\n").arg(gigabytes(total), gigabytes(removable));
        out().flush();
        return 0;
    }
    if (sub != s("clean"))
        return usage();
    const bool yes = takeFlag(args, "--yes");
    const bool own = takeFlag(args, "--own");
    const bool caches = takeFlag(args, "--caches");
    QJsonArray paths;
    for (const QString &a : args)
        paths.append(QFileInfo(a).absoluteFilePath());
    if (paths.isEmpty() && !own && !caches)
        return usage();
    if (!yes)
        return fail(s("Isto apaga %1 pasta(s). Cada uma é conferida de novo antes. Repita com --yes para confirmar.").arg(paths.size()), 3);
    if (json)
        return print(core, s("disk/clean"), { { "paths", paths }, { "own", own }, { "caches", caches } });
    if (!core.ask(s("disk/clean"), { { "paths", paths }, { "own", own }, { "caches", caches } }, &r))
        return fail(core.error());
    for (const QJsonValue &v : r.value("results").toArray()) {
        const QJsonObject o = v.toObject();
        out() << (o.value("removed").toBool() ? s("apagada  ") : s("ficou    ")) << o.value("path").toString()
              << (o.value("reason").toString().isEmpty() ? QString() : s("  — ") + o.value("reason").toString()) << "\n";
    }
    out() << s("%1 livres.\n").arg(gigabytes(r.value("freed_bytes").toDouble()));
    out().flush();
    return 0;
}

} // namespace

int runGhBridge(const QStringList &args)
{
    const QByteArray socketPath = qgetenv("ZABOT_HUB_SOCKET");
    const QString token = qEnvironmentVariable("ACP_HUB_TOKEN");
    struct sockaddr_un address {};
    if (socketPath.isEmpty() || token.isEmpty() || size_t(socketPath.size()) >= sizeof(address.sun_path))
        return fail(s("gh: este comando só funciona dentro de uma sessão do Zabot."));
    QByteArray input;
    if (args.contains(s("-")) || args.contains(s("--body-file=-")) || args.contains(s("--input=-"))) {
        char buffer[65536];
        for (ssize_t n = 0; (n = ::read(STDIN_FILENO, buffer, sizeof(buffer))) > 0 && input.size() < 1000000;)
            input.append(buffer, qsizetype(n));
    }
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path, socketPath.constData(), size_t(socketPath.size()));
    if (fd < 0 || ::connect(fd, reinterpret_cast<struct sockaddr *>(&address), sizeof(address)) != 0)
        return fail(s("gh: o Zabot não respondeu (%1).").arg(QString::fromLocal8Bit(std::strerror(errno))));
    const QJsonObject call{ { "jsonrpc", "2.0" }, { "id", 1 }, { "method", "tools/call" }, { "_token", token },
                            { "params", QJsonObject{ { "name", "gh_command" }, { "arguments", QJsonObject{ { "args", QJsonArray::fromStringList(args) }, { "input", QString::fromUtf8(input) } } } } } };
    const QByteArray wire = QJsonDocument(call).toJson(QJsonDocument::Compact) + '\n';
    for (qsizetype sent = 0; sent < wire.size();) {
        const ssize_t n = ::send(fd, wire.constData() + sent, size_t(wire.size() - sent), MSG_NOSIGNAL);
        if (n <= 0)
            return fail(s("gh: a conexão com o Zabot caiu."));
        sent += n;
    }
    QByteArray answer;
    char buffer[65536];
    while (!answer.contains('\n')) {
        const ssize_t n = ::recv(fd, buffer, sizeof(buffer), 0);
        if (n <= 0)
            break;
        answer.append(buffer, qsizetype(n));
    }
    ::close(fd);
    const QJsonObject r = QJsonDocument::fromJson(answer.trimmed()).object();
    const QJsonObject result = r.value("result").toObject();
    QString text = r.value("error").toObject().value("message").toString();
    for (const QJsonValue &c : result.value("content").toArray())
        text += c.toObject().value("text").toString();
    if (result.isEmpty() || result.value("isError").toBool())
        return fail(text);
    if (result.value("structuredContent").toObject().value("waiting").toBool())
        return fail(text, 75); // EX_TEMPFAIL: not done yet, so `gh … && next` stops here
    out() << text << (text.endsWith(QLatin1Char('\n')) ? "" : "\n");
    out().flush();
    return 0;
}

namespace {

[[noreturn]] void become(const QStringList &command)
{
    QList<QByteArray> storage;
    for (const QString &a : command)
        storage << a.toLocal8Bit();
    std::vector<char *> argv;
    for (QByteArray &a : storage)
        argv.push_back(a.data());
    argv.push_back(nullptr);
    ::execvp(argv[0], argv.data());
    ::_exit(fail(s("Não foi possível iniciar %1: %2").arg(command.first(), QString::fromLocal8Bit(std::strerror(errno))), 127));
}

QByteArray busAnswer(const QStringList &args)
{
    QProcess p;
    p.start(s("dbus-send"), QStringList{ s("--session"), s("--print-reply=literal"), s("--reply-timeout=5000") } + args);
    return p.waitForFinished(6000) && p.exitCode() == 0 ? p.readAllStandardOutput().trimmed() : QByteArray();
}

volatile sig_atomic_t g_child = 0;

} // namespace

// Two steps. Outside: a D-Bus and a runtime folder that only this account has; without them the keyring that answers
// would be the owner's. Inside: the keyring is opened, and the program starts only when that keyring is the one answering.
int runKeyringExec(QStringList args)
{
    const bool inside = !args.isEmpty() && args.first() == s("--inside");
    if (inside)
        args.removeFirst();
    if (!args.isEmpty() && args.first() == s("--"))
        args.removeFirst();
    const QByteArray key = qgetenv("ZABOT_KEYRING_KEY");
    if (args.isEmpty() || key.isEmpty())
        return fail(s("Uso interno do Zabot: zabotctl keyring-exec -- <programa> [argumentos]"));

    if (!inside) {
        char folder[] = "/tmp/zabot-keyring-XXXXXX";
        if (!::mkdtemp(folder))
            return fail(s("Não foi possível criar a pasta do chaveiro."));
        qputenv("ZABOT_RUNTIME_DIR", qgetenv("XDG_RUNTIME_DIR"));
        qputenv("XDG_RUNTIME_DIR", folder);
        qunsetenv("GNOME_KEYRING_CONTROL");
        const pid_t child = ::fork();
        if (child == 0)
            become(QStringList{ s("dbus-run-session"), s("--"), QCoreApplication::applicationFilePath(), s("keyring-exec"), s("--inside"), s("--") } + args);
        g_child = child;
        ::signal(SIGINT, SIG_IGN); // the terminal sends it to the program too
        ::signal(SIGTERM, [](int) { ::kill(pid_t(g_child), SIGTERM); });
        int status = 0;
        while (child > 0 && ::waitpid(child, &status, 0) < 0 && errno == EINTR) { }
        QDir(QString::fromLatin1(folder)).removeRecursively();
        return child > 0 && WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    }

    // The program that comes next never sees the key.
    qunsetenv("ZABOT_KEYRING_KEY");
    QProcess daemon;
    daemon.setProcessChannelMode(QProcess::MergedChannels);
    daemon.start(s("gnome-keyring-daemon"), { s("--daemonize"), s("--unlock"), s("--components=secrets") });
    daemon.write(key);
    daemon.closeWriteChannel();
    if (!daemon.waitForFinished(15000) || daemon.exitCode() != 0)
        return fail(s("O chaveiro do espaço não abriu: %1").arg(QString::fromUtf8(daemon.readAll()).trimmed()));
    bool answers = false;
    for (int i = 0; i < 100 && !answers; ++i) {
        answers = busAnswer({ s("--dest=org.freedesktop.DBus"), s("/org/freedesktop/DBus"), s("org.freedesktop.DBus.NameHasOwner"), s("string:org.freedesktop.secrets") }).endsWith("true");
        if (!answers)
            ::usleep(50000);
    }
    const QByteArray locked = busAnswer({ s("--dest=org.freedesktop.secrets"), s("/org/freedesktop/secrets/collection/login"), s("org.freedesktop.DBus.Properties.Get"),
                                          s("string:org.freedesktop.Secret.Collection"), s("string:Locked") });
    if (!answers || !locked.endsWith("false"))
        return fail(s("O chaveiro do espaço continua fechado. A chave guardada no cofre não é a dele."));
    qputenv("XDG_RUNTIME_DIR", qgetenv("ZABOT_RUNTIME_DIR"));
    qunsetenv("ZABOT_RUNTIME_DIR");
    become(args);
}

int runDevCommand(const QString &group, QStringList args)
{
    if (args.isEmpty())
        return usage();
    const QString sub = args.takeFirst();
    if (group == s("dev")) {
        QJsonParseError bad{};
        const QJsonDocument params = args.isEmpty() ? QJsonDocument(QJsonObject()) : QJsonDocument::fromJson(args.first().toUtf8(), &bad);
        if (!params.isObject())
            return fail(s("JSON inválido: %1").arg(bad.errorString()));
        Core core;
        return print(core, sub, params.object());
    }
    if (group == s("project"))
        return projectCommand(sub, args);
    if (group == s("session"))
        return sessionCommand(sub, args);
    if (group == s("team"))
        return teamCommand(sub, args);
    if (group == s("space"))
        return spaceCommand(sub, args);
    if (group == s("memory"))
        return memoryCommand(sub, args);
    return diskCommand(sub, args);
}

} // namespace zabot::ctl
