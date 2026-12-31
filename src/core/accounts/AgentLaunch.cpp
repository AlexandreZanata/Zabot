#include "AgentLaunch.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QVersionNumber>

namespace zabot::accounts {

namespace {

struct Known {
    const char *title;
    const char *command;      // ACP program on PATH
    QStringList args;
    const char *npxPackage;   // adapter used when the agent has no ACP mode of its own
    const char *loginCommand;
    QStringList login;
    QStringList logout;
    QStringList status;
};

const QHash<QString, Known> &known()
{
    static const QHash<QString, Known> table{
        { "claude-code", { "Claude Code", "", {}, "@agentclientprotocol/claude-agent-acp", "claude",
                           { "auth", "login" }, { "auth", "logout" }, { "auth", "status" } } },
        { "codex", { "Codex", "", {}, "@agentclientprotocol/codex-acp", "codex",
                     { "login" }, { "logout" }, { "login", "status" } } },
        { "gemini", { "Gemini CLI", "gemini", { "--experimental-acp" }, "", "gemini", {}, {}, {} } },
        { "opencode", { "OpenCode", "opencode", { "acp" }, "", "opencode",
                        { "auth", "login" }, { "auth", "logout" }, { "auth", "list" } } },
        { "antigravity", { "Antigravity", "agy", { "acp" }, "", "agy",
                           { "login" }, { "logout" }, { "login", "--status" } } },
        { "qwen", { "Qwen Code", "qwen", { "--acp" }, "", "qwen", {}, {}, {} } },
        { "cursor", { "Cursor Agent", "cursor-agent", { "acp" }, "", "cursor-agent",
                      { "login" }, { "logout" }, { "status" } } },
        { "copilot", { "GitHub Copilot", "copilot", { "--acp" }, "", "copilot", { "login" }, {}, {} } },
        { "mistral", { "Mistral Vibe", "vibe-acp", {}, "", "vibe", {}, {}, {} } },
        // Commands of the ACP registry (cdn.agentclientprotocol.com/registry), read on 2026-12-22.
        { "cline", { "Cline", "cline", { "--acp" }, "", "cline", {}, {}, {} } },
        { "grok", { "Grok", "grok", { "agent", "stdio" }, "", "grok", {}, {}, {} } },
        { "kimi", { "Kimi", "kimi", { "acp" }, "", "kimi", {}, {}, {} } },
        { "devin", { "Devin", "devin", { "acp" }, "", "devin", {}, {}, {} } },
    };
    return table;
}

QString findProgram(const QString &name)
{
    if (name.isEmpty())
        return QString();
    const QString onPath = QStandardPaths::findExecutable(name);
    if (!onPath.isEmpty())
        return onPath;
    return QStandardPaths::findExecutable(name, { QDir::homePath() + QStringLiteral("/.local/bin"),
                                                  QStringLiteral("/opt/zabot/node/bin") });
}

QJsonObject readObject(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}

// The version of an installed Claude Code without running it: its installer names the file after the version, and the
// npm package has a package.json. Null when neither tells.
QVersionNumber claudeVersion(const QString &program)
{
    const QFileInfo real(QFileInfo(program).canonicalFilePath());
    qsizetype rest = 0;
    const QVersionNumber named = QVersionNumber::fromString(real.fileName(), &rest);
    if (named.segmentCount() == 3 && rest == real.fileName().size())
        return named;
    QDir dir = real.dir();
    for (int up = 0; up < 2; ++up, dir.cdUp()) {
        const QJsonObject package = readObject(dir.filePath(QStringLiteral("package.json")));
        if (package.value("name").toString().startsWith(QLatin1String("@anthropic-ai/claude-code")))
            return QVersionNumber::fromString(package.value("version").toString());
    }
    return {};
}

void preferNewerClaude(AgentLaunch *launch, const QString &runtime)
{
    const QString program = findProgram(QStringLiteral("claude"));
    if (program.isEmpty() || qEnvironmentVariableIsSet("CLAUDE_CODE_EXECUTABLE"))
        return;
    const QVersionNumber own = QVersionNumber::fromString(
            readObject(runtime + QStringLiteral("/node_modules/@anthropic-ai/claude-agent-sdk/package.json")).value("claudeCodeVersion").toString());
    if (own.isNull() || claudeVersion(program) <= own)
        return;
    launch->env.insert(QStringLiteral("CLAUDE_CODE_EXECUTABLE"), program);
    launch->readable << QFileInfo(program).absolutePath() << QFileInfo(QFileInfo(program).canonicalFilePath()).absolutePath();
}

} // namespace

QString defaultRuntimesDir()
{
    const QByteArray env = qgetenv("ZABOT_RUNTIMES_DIR");
    if (!env.isEmpty())
        return QString::fromLocal8Bit(env);
    const QByteArray data = qgetenv("ZABOT_DATA_DIR");
    if (!data.isEmpty())
        return QString::fromLocal8Bit(data) + QStringLiteral("/runtimes");
    const QString own = QDir::homePath() + QStringLiteral("/.local/share/zabot-orq/app/runtimes");
    // Until this Zabot has runtimes of its own, those of zabot 0.6.x serve, read-only (INV-12).
    return QFileInfo::exists(own + QStringLiteral("/lock.json")) ? own : QDir::homePath() + QStringLiteral("/.local/share/zabot/runtimes");
}

QString normalizeAgentAlias(const QString &agent)
{
    const QString a = agent.trimmed().toLower();
    if (a == QLatin1String("opencode-go"))
        return QStringLiteral("opencode");
    if (a == QLatin1String("claude"))
        return QStringLiteral("claude-code");
    return a;
}

AgentLaunch launchFor(const QString &agent, const QString &runtimesDir)
{
    AgentLaunch launch;
    const QString canonical = normalizeAgentAlias(agent);
    const auto it = known().constFind(canonical);

    QFile lock(runtimesDir + QStringLiteral("/lock.json"));
    if (lock.open(QIODevice::ReadOnly)) {
        const QJsonArray runtimes = QJsonDocument::fromJson(lock.readAll()).object().value("runtimes").toArray();
        for (const QJsonValue &v : runtimes) {
            const QJsonObject o = v.toObject();
            if (o.value("agent").toString() != canonical)
                continue;
            const QString dir = runtimesDir + QLatin1Char('/') + canonical + QLatin1Char('/') + o.value("version").toString();
            const QString entry = dir + QLatin1Char('/') + o.value("entry").toString();
            const QString node = QFileInfo::exists(QStringLiteral("/opt/zabot/node/bin/node"))
                    ? QStringLiteral("/opt/zabot/node/bin/node") : findProgram(QStringLiteral("node"));
            if (!QFileInfo(entry).isFile() || node.isEmpty())
                break;
            launch.program = node;
            launch.args << entry;
            launch.readable << dir;
            if (it != known().constEnd() && it->npxPackage[0] == '\0')
                launch.args += it->args;
            if (canonical == QLatin1String("claude-code"))
                preferNewerClaude(&launch, dir);
            return launch;
        }
    }
    if (it == known().constEnd())
        return launch;
    if (it->npxPackage[0] != '\0') {
        launch.program = findProgram(QStringLiteral("npx"));
        launch.args = { QStringLiteral("-y"), QString::fromLatin1(it->npxPackage) };
        launch.usesNpx = true;
        // The adapter alone is not enough: the agent itself has to be installed.
        if (findProgram(QString::fromLatin1(it->loginCommand)).isEmpty())
            launch.program.clear();
        return launch;
    }
    launch.program = findProgram(QString::fromLatin1(it->command));
    launch.args = it->args;
    // The desktop app of OpenCode installs a window program with the same name; its command line program is next to it.
    const QString bundled = QStringLiteral("/usr/share/opencode/opencode-cli");
    if (canonical == QLatin1String("opencode") && QFileInfo(launch.program).canonicalFilePath() == QLatin1String("/usr/bin/opencode") && QFileInfo(bundled).isExecutable()) {
        const QString own = QDir::homePath() + QStringLiteral("/.opencode/bin/opencode");
        launch.program = QFileInfo(own).isExecutable() ? own : bundled;
    }
    return launch;
}

QString agentTitle(const QString &agent)
{
    const auto it = known().constFind(agent);
    return it == known().constEnd() ? agent : QString::fromLatin1(it->title);
}

QStringList loginArguments(const QString &agent) { return known().value(agent).login; }
QStringList logoutArguments(const QString &agent) { return known().value(agent).logout; }
QStringList loginStatusArguments(const QString &agent) { return known().value(agent).status; }

QString loginProgram(const QString &agent)
{
    const auto it = known().constFind(agent);
    return it == known().constEnd() ? QString() : findProgram(QString::fromLatin1(it->loginCommand));
}

} // namespace zabot::accounts
