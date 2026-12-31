#include "Github.h"

#include "../goals/Git.h"
#include "../util/Command.h"
#include "../workspace/Cleanup.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryDir>

namespace zabot::dev::github {

namespace {

QString s(const char *t) { return QString::fromUtf8(t); }

QProcessEnvironment ghEnvironment(const QString &token)
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    for (const char *v : { "GH_TOKEN", "GITHUB_TOKEN", "GH_ENTERPRISE_TOKEN", "GITHUB_ENTERPRISE_TOKEN", "GH_REPO", "GH_HOST",
                           "GH_DEBUG", "DEBUG" })
        env.remove(s(v));
    env.insert(s("GH_PROMPT_DISABLED"), s("1"));
    env.insert(s("GH_NO_UPDATE_NOTIFIER"), s("1"));
    env.insert(s("NO_COLOR"), s("1"));
    if (!token.isEmpty())
        env.insert(s("GH_TOKEN"), token);
    return env;
}

Answer gh(const QString &account, const QStringList &args, const QString &repo = QString(), const QByteArray &input = {},
          int timeoutMs = 60000)
{
    Answer a;
    const QString token = tokenFor(account, &a.error);
    if (token.isEmpty())
        return a;
    QProcessEnvironment env = ghEnvironment(token);
    if (!repo.isEmpty())
        env.insert(s("GH_REPO"), repo);
    // An empty folder: a command never sees or changes a checkout by accident.
    const QTemporaryDir empty;
    const util::CommandResult r = util::runCommand(s("gh"), args, empty.path(), env, timeoutMs, input);
    a.ok = r.ok();
    a.text = QString::fromUtf8(r.out).replace(token, s("***"));
    if (!a.ok)
        a.error = r.failure().replace(token, s("***"));
    return a;
}

bool sameRepository(const QString &a, const QString &b) { return a.compare(b, Qt::CaseInsensitive) == 0; }

QString quoted(QString v)
{
    v.replace(QLatin1Char('\\'), s("\\\\")).replace(QLatin1Char('"'), s("\\\"")).replace(QLatin1Char('\n'), s("\\n"));
    v.replace(QLatin1Char('\r'), s("\\r")).replace(QLatin1Char('\t'), s("\\t"));
    return QLatin1Char('"') + v + QLatin1Char('"');
}

// One POST to the MCP server. Everything secret goes to curl through stdin.
QJsonObject post(const QString &token, const QString &session, const QJsonObject &message, QString *newSession, QString *error)
{
    const QString marker = s("zabot-end-of-headers-session:");
    QString config = s("url = ") + quoted(mcpUrl()) + s("\nrequest = \"POST\"\nsilent\nshow-error\nmax-time = 90\n")
            + s("proto = \"=https,http\"\nmax-filesize = 20000000\n")
            + s("header = ") + quoted(s("Authorization: Bearer ") + token)
            + s("\nheader = \"Content-Type: application/json\"\nheader = \"Accept: application/json, text/event-stream\"\n")
            + s("header = \"X-MCP-Toolsets: context,repos,issues,pull_requests,actions\"\n");
    if (!session.isEmpty())
        config += s("header = ") + quoted(s("Mcp-Session-Id: ") + session) + QLatin1Char('\n');
    config += s("write-out = ") + quoted(QLatin1Char('\n') + marker + s("%{http_code} %header{mcp-session-id}")) + QLatin1Char('\n');
    config += s("data-raw = ") + quoted(QString::fromUtf8(QJsonDocument(message).toJson(QJsonDocument::Compact))) + QLatin1Char('\n');
    const util::CommandResult r = util::runCommand(s("curl"), { s("--disable"), s("--config"), s("-") }, QString(),
                                                   QProcessEnvironment::systemEnvironment(), 100000, config.toUtf8());
    if (!r.ok()) {
        *error = r.failure().replace(token, s("***"));
        return {};
    }
    const QString out = QString::fromUtf8(r.out);
    const qsizetype end = out.lastIndexOf(marker);
    const QStringList tail = out.mid(end + marker.size()).trimmed().split(QLatin1Char(' '));
    const QString body = out.left(end).trimmed();
    if (newSession && tail.size() > 1 && !tail.at(1).contains(QLatin1Char('{'))) // curl older than 7.84 prints the text
        *newSession = tail.at(1);
    const int code = tail.value(0).toInt();
    if (code == 401 || code == 403) {
        *error = s("o servidor MCP do GitHub não aceitou o login (código %1)").arg(code);
        return {};
    }
    if (code >= 400) {
        *error = s("o servidor MCP do GitHub respondeu com o código %1").arg(code);
        return {};
    }
    const QJsonDocument plain = QJsonDocument::fromJson(body.toUtf8());
    if (plain.isObject())
        return plain.object();
    for (const QString &line : body.split(QLatin1Char('\n'))) { // server-sent events
        if (!line.startsWith(s("data:")))
            continue;
        const QJsonObject o = QJsonDocument::fromJson(line.mid(5).trimmed().toUtf8()).object();
        if (o.value("id") == message.value("id"))
            return o;
    }
    return {};
}

QJsonObject rpc(const QString &account, const QString &method, const QJsonObject &params, QString *error)
{
    const QString token = tokenFor(account, error);
    if (token.isEmpty())
        return {};
    QString session;
    const QJsonObject hello{ { "jsonrpc", "2.0" }, { "id", 1 }, { "method", "initialize" },
                             { "params", QJsonObject{ { "protocolVersion", "2025-06-18" }, { "capabilities", QJsonObject() },
                                                      { "clientInfo", QJsonObject{ { "name", "zabot" }, { "version", "1" } } } } } };
    if (post(token, {}, hello, &session, error).isEmpty()) {
        if (error->isEmpty())
            *error = s("o servidor MCP do GitHub não respondeu");
        return {};
    }
    QString ignored;
    post(token, session, { { "jsonrpc", "2.0" }, { "method", "notifications/initialized" } }, nullptr, &ignored);
    const QJsonObject r = post(token, session, { { "jsonrpc", "2.0" }, { "id", 2 }, { "method", method }, { "params", params } },
                               nullptr, error);
    if (r.contains("error"))
        *error = r.value("error").toObject().value("message").toString().replace(token, s("***"));
    return r.value("result").toObject();
}

} // namespace

bool installed() { return !QStandardPaths::findExecutable(s("gh")).isEmpty(); }

QJsonArray accounts()
{
    QJsonArray out;
    const util::CommandResult r = util::runCommand(s("gh"), { s("auth"), s("status"), s("--hostname"), s("github.com") }, QString(),
                                                   ghEnvironment(QString()), 30000);
    static const QRegularExpression login(s("Logged in to github\\.com (?:account|as) (\\S+)"));
    static const QRegularExpression active(s("Active account:\\s*(true|false)"));
    QJsonObject current;
    for (const QString &line : QString::fromUtf8(r.out + '\n' + r.err).split(QLatin1Char('\n'))) {
        const auto m = login.match(line);
        if (m.hasMatch()) {
            if (!current.isEmpty())
                out.append(current);
            current = { { "account", m.captured(1) }, { "active", true } };
        }
        const auto a = active.match(line);
        if (a.hasMatch() && !current.isEmpty())
            current.insert("active", a.captured(1) == s("true"));
    }
    if (!current.isEmpty())
        out.append(current);
    return out;
}

QString tokenFor(const QString &account, QString *error)
{
    if (!installed()) {
        *error = s("O programa `gh` do GitHub não está instalado.");
        return {};
    }
    QStringList args{ s("auth"), s("token"), s("--hostname"), s("github.com") };
    if (!account.isEmpty())
        args << s("--user") << account;
    const util::CommandResult r = util::runCommand(s("gh"), args, QString(), ghEnvironment(QString()), 30000);
    if (!r.ok() || r.text().isEmpty())
        *error = account.isEmpty() ? s("Nenhuma conta do GitHub conectada.")
                                   : s("A conta %1 do GitHub não está conectada.").arg(account);
    return r.ok() ? r.text() : QString();
}

Answer repositories(const QString &account)
{
    Answer a = gh(account, { s("api"), s("--paginate"), s("user/repos?per_page=100&sort=pushed&affiliation=owner,collaborator,organization_member"),
                             s("--jq"), s(".[] | {full_name, private, archived, description, pushed_at, default_branch}") }, QString(), {}, 120000);
    for (const QString &line : a.text.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const QJsonObject o = QJsonDocument::fromJson(line.toUtf8()).object();
        if (!o.isEmpty())
            a.list.append(o);
    }
    a.text.clear();
    return a;
}

QString cloneUrl(const QString &repo) { return s("https://github.com/%1.git").arg(repo); }

Answer cloneRepository(const QString &account, const QString &repo, const QString &folder, qint64 minFreeBytes)
{
    Answer a;
    static const QRegularExpression name(s("^[A-Za-z0-9._-]+/[A-Za-z0-9._-]+$"));
    if (!name.match(repo).hasMatch()) {
        a.error = s("Nome de repositório inválido: %1").arg(repo);
        return a;
    }
    if (QFileInfo::exists(folder) && !QDir(folder).isEmpty()) {
        a.error = s("A pasta %1 já existe.").arg(folder);
        return a;
    }
    const QString parent = QFileInfo(folder).absolutePath();
    QDir().mkpath(parent);
    const qint64 free = workspace::freeBytes(parent);
    if (free >= 0 && free < minFreeBytes) {
        a.error = s("Pouco espaço no disco (%1 GB livres).").arg(double(free) / 1e9, 0, 'f', 1);
        return a;
    }
    const workspace::RemoteAccess access{ tokenFor(account, &a.error), false };
    if (access.token.isEmpty())
        return a;
    const QStringList args = workspace::accessArguments(access)
            + QStringList{ s("clone"), s("--quiet"), s("--filter=blob:none"), s("--"), cloneUrl(repo), folder };
    const util::CommandResult r = util::git(parent, args, workspace::accessEnvironment(access), 1800000);
    a.ok = r.ok();
    if (!a.ok)
        a.error = r.failure().replace(access.token, s("***"));
    a.object = { { "folder", folder } };
    return a;
}

QString repositoryFromUrl(const QString &url)
{
    static const QRegularExpression re(s("^(?:https://(?:[^@/]+@)?github\\.com/|ssh://git@github\\.com/|git@github\\.com:)([^/]+/[^/]+?)(?:\\.git)?/?$"));
    return re.match(url.trimmed()).captured(1);
}

QString repositoryOf(const QString &folder)
{
    return repositoryFromUrl(util::git(folder, { s("remote"), s("get-url"), s("origin") }).text());
}

Answer openPullRequest(const QString &account, const QString &repo, const QString &branch, const QString &title,
                       const QString &body, bool draft)
{
    Answer open = gh(account, { s("pr"), s("list"), s("--repo"), repo, s("--head"), branch, s("--state"), s("open"), s("--json"), s("url,number") });
    if (!open.ok)
        return open;
    const QJsonArray existing = QJsonDocument::fromJson(open.text.toUtf8()).array();
    if (!existing.isEmpty()) {
        open.object = existing.first().toObject();
        open.object.insert("existing", true);
        return open;
    }
    QStringList args{ s("pr"), s("create"), s("--repo"), repo, s("--head"), branch, s("--title"), title, s("--body-file"), s("-") };
    if (draft)
        args << s("--draft");
    // `gh` asks for the base when it cannot find it from a checkout.
    const Answer base = gh(account, { s("repo"), s("view"), repo, s("--json"), s("defaultBranchRef"), s("--jq"), s(".defaultBranchRef.name") });
    if (base.ok && !base.text.trimmed().isEmpty())
        args << s("--base") << base.text.trimmed();
    Answer a = gh(account, args, QString(), body.toUtf8());
    static const QRegularExpression url(s("https://\\S+/pull/(\\d+)"));
    const auto m = url.match(a.text);
    if (a.ok && !m.hasMatch()) {
        a.ok = false;
        a.error = s("o GitHub não devolveu o endereço do PR");
    }
    a.object = { { "url", m.captured(0) }, { "number", m.captured(1).toInt() }, { "existing", false } };
    return a;
}

Answer pullRequest(const QString &account, const QString &url)
{
    Answer a = gh(account, { s("pr"), s("view"), url, s("--json"),
                             s("url,number,title,state,isDraft,mergeable,reviewDecision,statusCheckRollup,comments,reviews") });
    a.object = QJsonDocument::fromJson(a.text.toUtf8()).object();
    a.text.clear();
    return a;
}

Request classifyCommand(const QStringList &args, const QString &projectRepo)
{
    Request r;
    r.repository = projectRepo;
    r.summary = s("gh ") + args.join(QLatin1Char(' '));
    const QString group = args.value(0);
    const QString verb = args.value(1).startsWith(QLatin1Char('-')) ? QString() : args.value(1);

    static const QSet<QString> refusedGroups{ s("auth"), s("config"), s("alias"), s("extension"), s("ext"), s("secret"), s("variable"),
                                              s("ssh-key"), s("gpg-key"), s("codespace"), s("cs"), s("browse"), s("attestation"), s("copilot"),
                                              s("agent-task"), s("preview") };
    static const QSet<QString> refusedVerbs{ s("pr checkout"), s("pr co"), s("repo clone"), s("repo sync"), s("run download"), s("release download"),
                                             s("release upload"), s("gist create"), s("gist clone"), s("gist edit"), s("repo set-default"),
                                             s("repo deploy-key"), s("run watch") };
    static const QHash<QString, QSet<QString>> reads{
        { s("pr"), { s("list"), s("ls"), s("view"), s("diff"), s("checks"), s("status") } },
        { s("issue"), { s("list"), s("ls"), s("view"), s("status") } },
        { s("run"), { s("list"), s("ls"), s("view") } },
        { s("workflow"), { s("list"), s("ls"), s("view") } },
        { s("release"), { s("list"), s("ls"), s("view") } },
        { s("label"), { s("list"), s("ls") } },
        { s("repo"), { s("view") } },
        { s("ruleset"), { s("list"), s("view"), s("check") } },
    };
    static const QHash<QString, QSet<QString>> writes{
        { s("pr"), { s("create"), s("new"), s("comment"), s("edit"), s("ready"), s("review"), s("close"), s("reopen"), s("update-branch") } },
        { s("issue"), { s("create"), s("new"), s("comment"), s("edit"), s("close"), s("reopen"), s("pin"), s("unpin"), s("develop") } },
        { s("run"), { s("rerun"), s("cancel") } },
        { s("workflow"), { s("run") } },
        { s("label"), { s("create"), s("edit") } },
        { s("release"), { s("create"), s("new"), s("edit") } },
    };
    if (args.isEmpty() || group == s("--help") || group == s("help") || group == s("--version") || group == s("version")
        || args.contains(s("--help"))) {
        r.access = Access::Read;
        return r;
    }
    if (refusedGroups.contains(group) || refusedVerbs.contains(group + QLatin1Char(' ') + verb)) {
        r.why = s("`gh %1 %2` não está disponível dentro da sessão.").arg(group, verb);
        return r;
    }

    const bool api = group == s("api");
    for (int i = 1; i < args.size(); ++i) {
        const QString &a = args.at(i);
        // `-dR other/repo` or `-dF file` would hide the second option from the checks below.
        if (a.size() > 2 && a.startsWith(QLatin1Char('-')) && a.at(1) != QLatin1Char('-') && !a.at(1).isSpace()) {
            r.why = s("Escreva as opções curtas separadas do valor e umas das outras: %1").arg(a);
            return r;
        }
        // Value of a flag written as `--flag value`, `--flag=value`, `-f value` or `-fvalue`.
        auto valueOf = [&](const QString &longName, const QString &shortName) -> QString {
            if (a == longName || (!shortName.isEmpty() && a == shortName))
                return args.value(i + 1, s(" "));
            if (a.startsWith(longName + QLatin1Char('=')))
                return a.mid(longName.size() + 1);
            if (!shortName.isEmpty() && a.startsWith(shortName) && !a.startsWith(s("--")))
                return a.mid(shortName.size()).startsWith(QLatin1Char('=')) ? a.mid(shortName.size() + 1) : a.mid(shortName.size());
            return QString();
        };
        const QString repo = valueOf(s("--repo"), api ? QString() : s("-R"));
        if (!repo.isNull())
            r.repository = repo.section(QLatin1Char('/'), -2, -1);
        QStringList files{ valueOf(s("--body-file"), QString()), valueOf(s("--notes-file"), QString()), valueOf(s("--input"), QString()) };
        if (!api)
            files << valueOf(s("--body-file"), s("-F"));
        for (const QString &f : files) {
            if (!f.isNull() && f != s("-")) {
                r.why = s("O `gh` da sessão não lê arquivos do computador. Mande o texto pela entrada padrão, com `-`.");
                return r;
            }
        }
        const QString field = api ? valueOf(s("--field"), s("-F")) : QString();
        if (field.section(QLatin1Char('='), 1).startsWith(QLatin1Char('@')) && field.section(QLatin1Char('='), 1) != s("@-")) {
            r.why = s("O `gh` da sessão não lê arquivos do computador.");
            return r;
        }
        if (a == s("--web") || a == s("-w") || a == s("--hostname") || a.startsWith(s("--hostname="))) {
            r.why = s("A opção %1 não está disponível dentro da sessão.").arg(a);
            return r;
        }
    }

    if (api) {
        QString path;
        bool get = true;
        static const QSet<QString> withValue{ s("--jq"), s("-q"), s("--template"), s("-t"), s("--header"), s("-H"), s("--cache"), s("--preview"), s("-p"),
                                              s("--method"), s("-X"), s("--field"), s("-F"), s("--raw-field"), s("-f"), s("--input") };
        for (int i = 1; i < args.size(); ++i) {
            const QString &a = args.at(i);
            if (a.startsWith(s("--method=")) || (a.startsWith(s("-X")) && a.size() > 2))
                get = a.endsWith(s("GET"));
            if (a == s("--method") || a == s("-X"))
                get = args.value(i + 1) == s("GET");
            if (a.startsWith(s("--field")) || a.startsWith(s("-F")) || a.startsWith(s("--raw-field")) || a.startsWith(s("-f"))
                || a.startsWith(s("--input")))
                get = false; // gh changes to POST by itself; with an explicit GET it is still asked
            if (a.startsWith(s("--header")) || a.startsWith(s("-H")))
                get = false;
            if (withValue.contains(a))
                ++i;
            else if (!a.startsWith(QLatin1Char('-')) && path.isEmpty())
                path = a;
        }
        while (path.startsWith(QLatin1Char('/')))
            path.remove(0, 1);
        path.replace(s("{owner}/{repo}"), projectRepo);
        if (path.contains(s("://")) || path.contains(s("..")) || path.contains(QLatin1Char('%'))) {
            r.why = s("Endereço de API não aceito: %1").arg(path);
            return r;
        }
        r.repository = path.startsWith(s("repos/")) ? path.section(QLatin1Char('/'), 1, 2).section(QLatin1Char('?'), 0, 0) : QString();
        r.access = get && !r.repository.isEmpty() ? Access::Read : Access::Always;
    } else if (group == s("search")) {
        r.repository.clear(); // may read any private repository
        r.access = Access::Always;
        for (int i = 1; i < args.size(); ++i) {
            const QString given = args.at(i) == s("--repo") || args.at(i) == s("-R") ? args.value(i + 1)
                    : args.at(i).startsWith(s("--repo=")) ? args.at(i).mid(7) : QString();
            if (given.isEmpty())
                continue;
            r.repository = given;
            const QString all = args.join(QLatin1Char(' '));
            const bool wider = all.count(s("--repo")) + all.count(s("-R ")) > 1 || all.contains(s("repo:")) || all.contains(s("org:"))
                    || all.contains(s("user:")) || all.contains(s("--owner"));
            r.access = wider ? Access::Always : Access::Read;
        }
    } else if (reads.value(group).contains(verb)) {
        r.access = Access::Read;
        if (group == s("repo") && !args.value(2).isEmpty() && !args.value(2).startsWith(QLatin1Char('-')))
            r.repository = args.value(2);
    } else {
        r.access = writes.value(group).contains(verb) ? Access::Write : Access::Always;
    }
    // A pull request or an issue may be given by its address, which wins over the repository.
    static const QRegularExpression link(s("^https?://([^/]+)/([^/]+/[^/]+)(/|$)"));
    for (const QString &a : args) {
        const auto m = link.match(a);
        if (!m.hasMatch())
            continue;
        if (m.captured(1) != s("github.com")) {
            r.access = Access::Refused;
            r.why = s("Só o github.com está disponível.");
            return r;
        }
        r.repository = m.captured(2);
    }
    if (r.access == Access::Read && !sameRepository(r.repository, projectRepo))
        r.access = Access::Always;
    if (r.access == Access::Write && !sameRepository(r.repository, projectRepo))
        r.access = Access::Always;
    return r;
}

Answer runCommand(const QString &account, const QStringList &args, const QString &projectRepo, const QByteArray &input)
{
    return gh(account, args, projectRepo, input, 180000);
}

QString mcpUrl()
{
    // The variable exists for the tests, which use a local server.
    const QString other = qEnvironmentVariable("ZABOT_TEST_GITHUB_MCP_URL");
    return other.isEmpty() ? s("https://api.githubcopilot.com/mcp/") : other;
}

Answer mcpTools(const QString &account)
{
    Answer a;
    QString cursor;
    for (int page = 0; page < 10; ++page) {
        const QJsonObject r = rpc(account, s("tools/list"), cursor.isEmpty() ? QJsonObject() : QJsonObject{ { "cursor", cursor } }, &a.error);
        if (r.isEmpty())
            return a;
        for (const QJsonValue &t : r.value("tools").toArray())
            a.list.append(t);
        cursor = r.value("nextCursor").toString();
        if (cursor.isEmpty())
            break;
    }
    a.ok = true;
    return a;
}

Request classifyTool(const QJsonObject &tool, QJsonObject *arguments, const QString &projectRepo)
{
    Request r;
    const QString name = tool.value("name").toString();
    r.summary = name + QLatin1Char(' ') + QString::fromUtf8(QJsonDocument(*arguments).toJson(QJsonDocument::Compact)).left(600);
    if (name.isEmpty()) {
        r.why = s("Ferramenta desconhecida. Procure o nome com `github_find`.");
        return r;
    }
    const QJsonObject accepted = tool.value("inputSchema").toObject().value("properties").toObject();
    if (accepted.contains("owner") && accepted.contains("repo")) {
        if (!arguments->contains("owner") && !arguments->contains("repo")) {
            arguments->insert("owner", projectRepo.section(QLatin1Char('/'), 0, 0));
            arguments->insert("repo", projectRepo.section(QLatin1Char('/'), 1, 1));
        }
        r.repository = arguments->value("owner").toString() + QLatin1Char('/') + arguments->value("repo").toString();
    }
    const bool readOnly = tool.value("annotations").toObject().value("readOnlyHint").toBool();
    static const QRegularExpression grave(s("merge|delete|remove|create_repository|fork|transfer|secret|collaborator"));
    if (!readOnly) {
        r.access = grave.match(name).hasMatch() || tool.value("annotations").toObject().value("destructiveHint").toBool(false)
                ? Access::Always : Access::Write;
    } else if (name == s("get_me")) {
        r.repository = projectRepo;
        r.access = Access::Read;
    } else if (name.startsWith(s("search_")) && accepted.contains("query")) {
        QString query = arguments->value("query").toString();
        static const QRegularExpression wider(s("(?:^|[\\s(-])(repo|org|user|owner):"));
        r.access = Access::Always;
        if (!wider.match(query).hasMatch() && !query.contains(s(" OR ")) && !query.contains(QLatin1Char('('))) {
            arguments->insert("query", query + s(" repo:") + projectRepo);
            arguments->remove("owner");
            arguments->remove("repo");
            r.repository = projectRepo;
            r.access = Access::Read;
        }
    } else {
        r.access = Access::Read;
    }
    if (!sameRepository(r.repository, projectRepo))
        r.access = Access::Always;
    return r;
}

Answer callTool(const QString &account, const QString &name, const QJsonObject &arguments)
{
    Answer a;
    const QJsonObject r = rpc(account, s("tools/call"), { { "name", name }, { "arguments", arguments } }, &a.error);
    for (const QJsonValue &c : r.value("content").toArray())
        a.text += c.toObject().value("text").toString();
    a.ok = a.error.isEmpty() && !r.isEmpty() && !r.value("isError").toBool();
    if (!a.ok && a.error.isEmpty())
        a.error = a.text.isEmpty() ? s("o GitHub não respondeu") : a.text;
    return a;
}

} // namespace zabot::dev::github
