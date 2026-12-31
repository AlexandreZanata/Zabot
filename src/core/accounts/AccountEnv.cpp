#include "AccountEnv.h"

#include <QDir>

namespace zabot::accounts {

QString systemAccount() { return QStringLiteral("system"); }

bool isSystemAccount(const QString &account)
{
    return account.isEmpty() || account == systemAccount();
}

QString envVariable(const QString &agent)
{
    if (agent == QLatin1String("claude-code")) return QStringLiteral("CLAUDE_CONFIG_DIR");
    if (agent == QLatin1String("codex")) return QStringLiteral("CODEX_HOME");
    if (agent == QLatin1String("gemini")) return QStringLiteral("GEMINI_CLI_HOME");
    if (agent == QLatin1String("qwen")) return QStringLiteral("QWEN_HOME");
    return QString();
}

Separation separationFor(const QString &agent)
{
    if (!envVariable(agent).isEmpty())
        return Separation::Env;
    if (agent == QLatin1String("antigravity"))
        return Separation::Home;
    return Separation::Single;
}

QString separationName(Separation s)
{
    switch (s) {
    case Separation::Env: return QStringLiteral("env");
    case Separation::Home: return QStringLiteral("home");
    case Separation::Single: return QStringLiteral("single");
    }
    return QStringLiteral("single");
}

QString resolve(const QString &chosen, const QString &defaultAccount)
{
    const QString account = chosen.isEmpty() ? defaultAccount : chosen;
    return isSystemAccount(account) ? QString() : account;
}

Environment environmentFor(const QString &agent, const QString &accountsRoot, const QString &account)
{
    Environment e;
    if (isSystemAccount(account))
        return e;
    e.name = envVariable(agent);
    if (!e.name.isEmpty())
        e.value = QDir(accountsRoot).filePath(account);
    return e;
}

QStringList knownAgents()
{
    return { QStringLiteral("claude-code"), QStringLiteral("codex"), QStringLiteral("gemini"), QStringLiteral("qwen"),
             QStringLiteral("antigravity"), QStringLiteral("opencode"), QStringLiteral("cursor"), QStringLiteral("copilot"),
             QStringLiteral("mistral"), QStringLiteral("cline"), QStringLiteral("grok"), QStringLiteral("kimi"), QStringLiteral("devin") };
}

} // namespace zabot::accounts
