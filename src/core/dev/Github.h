#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace zabot::dev::github {

// GitHub for dev mode (ADR-0025). The core reads the token from `gh` just before each use; it never reaches an agent,
// a command line, a log or the database. Except for classify*, everything blocks: call it from a worker thread.

struct Answer {
    bool ok = false;
    QString error;
    QString text;
    QJsonArray list;
    QJsonObject object;
};

bool installed();
// [{account, active}] of the logins that `gh` has for github.com.
QJsonArray accounts();
QString tokenFor(const QString &account, QString *error);
Answer repositories(const QString &account);
QString cloneUrl(const QString &repo);
Answer cloneRepository(const QString &account, const QString &repo, const QString &folder, qint64 minFreeBytes);
// owner/name of the remote of a checkout, or empty when it is not on GitHub.
QString repositoryOf(const QString &folder);
QString repositoryFromUrl(const QString &url);
// Opens a pull request, or returns the open one of the same branch: object = {url, number, existing}.
Answer openPullRequest(const QString &account, const QString &repo, const QString &branch, const QString &title,
                       const QString &body, bool draft);
Answer pullRequest(const QString &account, const QString &url);

// What the owner has to be asked before a request runs.
enum class Access {
    Read,     // free inside the project's repository
    Write,    // asks, unless the owner allowed writes for the project
    Always,   // merge, deletion, creation of repositories, whatever cannot be classified
    Refused   // never: credentials, settings, or reading and writing files of the computer
};
struct Request {
    Access access = Access::Refused;
    QString repository;   // empty = none in particular
    QString why;          // for Refused
    QString summary;      // for the owner
};
// `gh` typed by an agent. It runs in an empty folder of the core, with GH_REPO = the project's repository.
Request classifyCommand(const QStringList &args, const QString &projectRepo);
Answer runCommand(const QString &account, const QStringList &args, const QString &projectRepo, const QByteArray &input);

// GitHub MCP server. Tools: [{name, description, inputSchema, annotations}].
QString mcpUrl();
Answer mcpTools(const QString &account);
Request classifyTool(const QJsonObject &tool, QJsonObject *arguments, const QString &projectRepo);
Answer callTool(const QString &account, const QString &name, const QJsonObject &arguments);

} // namespace zabot::dev::github
