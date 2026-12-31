#pragma once

#include <QMap>
#include <QString>
#include <QStringList>

namespace zabot::accounts {

// How to start an agent that speaks ACP over stdio (INV-01).
struct AgentLaunch {
    QString program;          // empty = not installed
    QStringList args;
    QStringList readable;     // extra folders the sandbox must show read-only
    QMap<QString, QString> env;
    bool usesNpx = false;     // the first start downloads the ACP adapter
    bool available() const { return !program.isEmpty(); }
};

// Order: the runtime that Zabot manages (<runtimesDir>/<agent>, read-only), then the program on PATH.
// The Claude Code adapter brings a Claude Code of its own, which stays at the version of the adapter. When the one on
// the computer is newer, the adapter runs that one: it is what knows the newest models.
QString defaultRuntimesDir();
AgentLaunch launchFor(const QString &agent, const QString &runtimesDir = defaultRuntimesDir());
QString agentTitle(const QString &agent);

// Arguments that sign in, sign out and check the login of an agent in a terminal. Empty = not supported.
QStringList loginArguments(const QString &agent);
QStringList logoutArguments(const QString &agent);
QStringList loginStatusArguments(const QString &agent);
// The program that has the login commands (not always the ACP adapter).
QString loginProgram(const QString &agent);

} // namespace zabot::accounts
