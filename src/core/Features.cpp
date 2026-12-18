#include "Features.h"
#include "Bots.h"
#include "Chat.h"
#include "AcpClient.h"
#include "Util.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTcpSocket>
#include <QTimer>
#include <QUuid>
#include <QUrl>
#include <QDebug>
#include <QProcessEnvironment>
#include <QSocketNotifier>
#include <pty.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <cerrno>
#include <termios.h>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QEventLoop>
#include <functional>
#include <QHash>

namespace zabot {

static QString relativeWhen(qint64 ms)
{
    if (ms <= 0)
        return QString();
    const QDateTime dt = QDateTime::fromMSecsSinceEpoch(ms);
    const QDate today = QDate::currentDate();
    if (dt.date() == today)
        return dt.toString("HH:mm");
    if (dt.date() == today.addDays(-1))
        return QStringLiteral("Ontem");
    return dt.toString("dd/MM/yyyy");
}

// ===========================================================================
// ConnectorsViewModel
// ===========================================================================
ConnectorsViewModel::ConnectorsViewModel(QObject *parent)
    : QObject(parent), m_statePath(dataDir() + "/connectors/clone-state.json"),
      m_origStatePath(dataDir() + "/connectors/state.json"),
      m_secretsPath(dataDir() + "/connectors/secrets.json"),
      m_customPath(dataDir() + "/connectors/custom.json")
{
    load();
}

void ConnectorsViewModel::load()
{
    m_manifests.clear();
    const QStringList ids = QDir(":/assets/connectors").entryList({ "*.json" }, QDir::Files, QDir::Name);
    for (const QString &fn : ids) {
        const QJsonDocument doc = QJsonDocument::fromJson(readResource(":/assets/connectors/" + fn));
        if (doc.isObject())
            m_manifests.append(doc.object());
    }
    const QJsonDocument custom = readJsonFile(m_customPath);
    if (custom.isArray()) {
        for (const QJsonValue &v : custom.array())
            if (v.isObject())
                m_manifests.append(v.toObject());
    }
    const QJsonDocument stateDoc = readJsonFile(m_statePath);
    m_state = stateDoc.isObject() ? stateDoc.object() : QJsonObject();
    if (!m_state.contains("connectors"))
        m_state.insert("connectors", QJsonObject());
    const QJsonDocument origDoc = readJsonFile(m_origStatePath);
    m_origState = origDoc.isObject() ? origDoc.object() : QJsonObject();
    const QJsonDocument secDoc = readJsonFile(m_secretsPath);
    m_secrets = secDoc.isObject() ? secDoc.object() : QJsonObject();
}

void ConnectorsViewModel::saveState() { writeJsonFile(m_statePath, m_state); }
void ConnectorsViewModel::saveCustom()
{
    QJsonArray arr;
    for (const QJsonObject &o : m_manifests) {
        if (o.value("custom").toBool())
            arr.append(o);
    }
    writeJsonFile(m_customPath, QJsonDocument(arr));
}

QJsonObject ConnectorsViewModel::manifest(const QString &id) const
{
    for (const QJsonObject &o : m_manifests) {
        if (o.value("id").toString() == id)
            return o;
    }
    return QJsonObject();
}

static QJsonObject connectorState(const QJsonObject &state)
{
    return state.value("connectors").toObject();
}

QVariantMap ConnectorsViewModel::buildInfo(const QJsonObject &m) const
{
    QVariantMap info = m.toVariantMap();
    const QString id = m.value("id").toString();
    const QJsonObject st = connectorState(m_state).value(id).toObject();
    const QJsonObject orig = m_origState.value("connectors").toObject().value(id).toObject();
    const bool connected = st.value("connected").toBool(false);
    const bool enabled = st.contains("enabled") ? st.value("enabled").toBool(true) : orig.value("enabled").toBool(true);
    const QString access = st.contains("access") ? st.value("access").toString("read") : orig.value("access").toString("read");
    const QJsonObject auth = m.value("auth").toObject();
    info.insert("auth", auth.value("kind").toString("token"));
    info.insert("helpUrl", auth.value("help_url").toString());
    info.insert("steps", auth.value("steps").toArray().toVariantList());
    info.insert("fields", auth.value("fields").toArray().toVariantList());
    const QJsonObject links = m.value("links").toObject();
    info.insert("privacyUrl", links.value("privacy").toString());
    info.insert("termsUrl", links.value("terms").toString());
    info.insert("connected", connected);
    info.insert("enabled", enabled);
    info.insert("access", access);
    info.insert("canWrite", access == QLatin1String("write") || true);
    info.insert("phase", connected ? QStringLiteral("ready") : QStringLiteral("available"));
    info.insert("pending", 0);
    info.insert("agents", st.value("agents").toArray().toVariantList());
    info.insert("custom", m.value("custom").toBool(false));
    info.insert("unlisted", false);
    info.insert("failures", 0);
    info.insert("error", QString());
    info.insert("notes", m.value("notes").toString());
    if (!info.contains("cli") || info.value("cli").isNull() || !info.value("cli").isValid())
        info.insert("cli", QVariant());
    const QJsonObject lg = m_login.value(id).toObject();
    QVariantMap login;
    login.insert("step", lg.value("step").toString("none"));
    login.insert("url", lg.value("url").toString());
    login.insert("error", lg.value("error").toString());
    info.insert("login", login);
    return info;
}

QVariantList ConnectorsViewModel::all()
{
    QVariantList out;
    for (const QJsonObject &m : m_manifests)
        out << buildInfo(m);
    return out;
}

QVariantMap ConnectorsViewModel::connector(const QString &id)
{
    const QJsonObject m = manifest(id);
    return m.isEmpty() ? QVariantMap() : buildInfo(m);
}

QVariantList ConnectorsViewModel::mcpServersFor(const QString &botId)
{
    QVariantList out;
    const QJsonObject cloneConnectors = connectorState(m_state);
    for (const QJsonObject &m : m_manifests) {
        const QString id = m.value("id").toString();
        const QJsonObject st = cloneConnectors.value(id).toObject();
        if (!st.value("connected").toBool(false) || !st.value("enabled").toBool(true))
            continue;
        const QJsonArray agents = st.value("agents").toArray();
        if (!agents.contains(QJsonValue(botId)))
            continue;
        const QJsonObject server = m.value("server").toObject();
        const QJsonObject sec = m_secrets.value(id).toObject();
        const QString access = st.value("access").toString("read");
        if (server.contains("command")) {
            QString cmd = server.value("command").toString();
            if (cmd == QLatin1String("npx")) {
                const QString npx = QFileInfo::exists(QStringLiteral("/opt/zabot/node/bin/npx"))
                        ? QStringLiteral("/opt/zabot/node/bin/npx") : QStandardPaths::findExecutable("npx");
                if (!npx.isEmpty()) cmd = npx;
            } else {
                const QString exe = QStandardPaths::findExecutable(cmd);
                if (!exe.isEmpty()) cmd = exe;
            }
            QVariantMap srv;
            srv.insert("type", "stdio");
            srv.insert("name", id);
            srv.insert("command", cmd);
            srv.insert("args", server.value("args").toArray().toVariantList());
            QVariantList env;
            const QJsonObject baseEnv = server.value("env").toObject();
            for (auto it = baseEnv.begin(); it != baseEnv.end(); ++it) {
                QVariantMap ev;
                ev.insert("name", it.key());
                ev.insert("value", it.value().toString());
                env << ev;
            }
            for (auto it = sec.begin(); it != sec.end(); ++it) {
                QVariantMap ev;
                ev.insert("name", it.key());
                ev.insert("value", it.value().toString());
                env << ev;
            }
            srv.insert("env", env);
            out << srv;
        } else if (server.contains("url")) {
            QString url = server.value("url").toString();
            if (access == QLatin1String("read") && !server.value("read_url").toString().isEmpty())
                url = server.value("read_url").toString();
            QVariantList headers;
            const QString token = sec.value("GITHUB_TOKEN").toString(sec.value("ACCESS_TOKEN").toString());
            if (!token.isEmpty()) {
                QVariantMap h;
                h.insert("name", "Authorization");
                h.insert("value", QStringLiteral("Bearer %1").arg(token));
                headers << h;
            } else {
                // No credential available for this remote server.
                continue;
            }
            QVariantMap srv;
            srv.insert("type", "http");
            srv.insert("name", id);
            srv.insert("url", url);
            srv.insert("headers", headers);
            out << srv;
        }
    }
    return out;
}

QString ConnectorsViewModel::nameOf(const QString &id) const
{
    const QJsonObject m = manifest(id);
    return m.value("name").toString(id);
}

void ConnectorsViewModel::connectTo(const QString &id, const QVariantMap &values, const QString &access)
{
    const QJsonObject m = manifest(id);
    if (m.isEmpty()) {
        emit failed(QStringLiteral("Conector desconhecido: %1").arg(id));
        return;
    }
    const QJsonObject auth = m.value("auth").toObject();
    if (auth.value("kind").toString() == QLatin1String("token")) {
        const QJsonArray fields = auth.value("fields").toArray();
        for (const QJsonValue &fv : fields) {
            const QJsonObject f = fv.toObject();
            const QString secret = f.value("secret").toString();
            const QString val = values.value(secret).toString().trimmed();
            if (val.isEmpty()) {
                emit failed(QStringLiteral("Preencha o campo %1.").arg(f.value("label").toString(secret)));
                return;
            }
        }
    }
    QJsonObject secrets = m_secrets.value(id).toObject();
    for (auto it = values.begin(); it != values.end(); ++it)
        secrets.insert(it.key(), it.value().toString());
    m_secrets.insert(id, secrets);
    writeJsonFile(m_secretsPath, m_secrets);
    QFile::setPermissions(m_secretsPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    QJsonObject connectors = m_state.value("connectors").toObject();
    QJsonObject st = connectors.value(id).toObject();
    st.insert("connected", true);
    st.insert("enabled", true);
    st.insert("access", access);
    connectors.insert(id, st);
    m_state.insert("connectors", connectors);
    saveState();
    m_login.remove(id);
    ++m_revision;
    emit connected(id);
    emit revisionChanged();
}

void ConnectorsViewModel::copy(const QString &text)
{
    if (auto *cb = QGuiApplication::clipboard())
        cb->setText(text);
}

void ConnectorsViewModel::setEnabled(const QString &id, bool enabled)
{
    QJsonObject connectors = m_state.value("connectors").toObject();
    QJsonObject st = connectors.value(id).toObject();
    st.insert("enabled", enabled);
    connectors.insert(id, st);
    m_state.insert("connectors", connectors);
    saveState();
    ++m_revision;
    emit revisionChanged();
}

void ConnectorsViewModel::setAccess(const QString &id, const QString &access)
{
    QJsonObject connectors = m_state.value("connectors").toObject();
    QJsonObject st = connectors.value(id).toObject();
    st.insert("access", access);
    connectors.insert(id, st);
    m_state.insert("connectors", connectors);
    saveState();
    ++m_revision;
    emit revisionChanged();
}

void ConnectorsViewModel::setAgent(const QString &id, const QString &botId, bool on)
{
    QJsonObject connectors = m_state.value("connectors").toObject();
    QJsonObject st = connectors.value(id).toObject();
    QStringList agents;
    for (const QJsonValue &v : st.value("agents").toArray())
        if (v.toString() != botId) agents << v.toString();
    if (on) agents << botId;
    st.insert("agents", QJsonArray::fromStringList(agents));
    connectors.insert(id, st);
    m_state.insert("connectors", connectors);
    saveState();
    ++m_revision;
    emit revisionChanged();
}

void ConnectorsViewModel::approvePending(const QString &id)
{
    ++m_revision;
    emit pendingApproved(id);
    emit revisionChanged();
}

void ConnectorsViewModel::open(const QString &url)
{
    if (!url.isEmpty())
        QDesktopServices::openUrl(QUrl(url));
}

void ConnectorsViewModel::disconnectFrom(const QString &id)
{
    QJsonObject connectors = m_state.value("connectors").toObject();
    QJsonObject st = connectors.value(id).toObject();
    st.insert("connected", false);
    connectors.insert(id, st);
    m_state.insert("connectors", connectors);
    saveState();
    m_secrets.remove(id);
    writeJsonFile(m_secretsPath, m_secrets);
    ++m_revision;
    emit revisionChanged();
}

void ConnectorsViewModel::removeCustom(const QString &id)
{
    for (int i = 0; i < m_manifests.size(); ++i) {
        if (m_manifests.at(i).value("id").toString() == id && m_manifests.at(i).value("custom").toBool()) {
            m_manifests.removeAt(i);
            break;
        }
    }
    saveCustom();
    ++m_revision;
    emit customRemoved(id);
    emit revisionChanged();
}

void ConnectorsViewModel::beginLogin(const QString &id, const QString &access)
{
    Q_UNUSED(access);
    QJsonObject lg;
    lg.insert("step", "error");
    lg.insert("error", QStringLiteral("Login pelo navegador não está disponível neste build de reconstrução."));
    m_login.insert(id, lg);
    ++m_revision;
    emit loginChanged(id);
    emit failed(QStringLiteral("Login pelo navegador não está disponível neste build de reconstrução."));
}

void ConnectorsViewModel::cancelLogin(const QString &id)
{
    m_login.remove(id);
    ++m_revision;
    emit loginChanged(id);
}

void ConnectorsViewModel::openLogin(const QString &id)
{
    const QJsonObject lg = m_login.value(id).toObject();
    open(lg.value("url").toString());
}

void ConnectorsViewModel::finishLogin(const QString &id, const QString &code)
{
    Q_UNUSED(id); Q_UNUSED(code);
    emit failed(QStringLiteral("Login pelo navegador não está disponível neste build de reconstrução."));
}

void ConnectorsViewModel::cliConnect(const QString &id, const QString &access)
{
    connectTo(id, {}, access);
}

void ConnectorsViewModel::cliLogin(const QString &id, const QString &access)
{
    Q_UNUSED(access);
    emit cliState(id, "missing", QString(), QString());
    emit failed(QStringLiteral("Login por linha de comando não está disponível neste build."));
}

void ConnectorsViewModel::cliCancel() {}

void ConnectorsViewModel::addCustom(const QVariantMap &spec)
{
    QJsonObject m = QJsonObject::fromVariantMap(spec);
    QString id = m.value("id").toString();
    if (id.isEmpty()) {
        id = m.value("name").toString().toLower();
        id.replace(QRegularExpression(QStringLiteral("[^a-z0-9]+")), "-");
        while (id.startsWith('-')) id.remove(0, 1);
        while (id.endsWith('-')) id.chop(1);
        if (id.isEmpty()) id = QStringLiteral("custom");
    }
    m.insert("id", id);
    m.insert("format", 1);
    m.insert("custom", true);
    if (!m.contains("auth"))
        m.insert("auth", QJsonObject{ { "kind", "token" }, { "steps", QJsonArray() }, { "fields", QJsonArray() } });
    // Replace or append.
    bool replaced = false;
    for (int i = 0; i < m_manifests.size(); ++i) {
        if (m_manifests.at(i).value("id").toString() == id) {
            m_manifests[i] = m;
            replaced = true;
            break;
        }
    }
    if (!replaced)
        m_manifests.append(m);
    saveCustom();
    ++m_revision;
    emit customAdded(id);
    emit revisionChanged();
}

// ===========================================================================
// SetupViewModel
// ===========================================================================
SetupViewModel::SetupViewModel(QObject *parent)
    : QObject(parent), m_path(dataDir() + "/accounts.json")
{
    load();
}

void SetupViewModel::load()
{
    const QJsonDocument doc = readJsonFile(m_path);
    m_data = doc.isObject() ? doc.object() : QJsonObject();
    if (!m_data.contains("accounts")) m_data.insert("accounts", QJsonObject());
    if (!m_data.contains("defaults")) m_data.insert("defaults", QJsonObject());
}

void SetupViewModel::save() { writeJsonFile(m_path, m_data); }

static bool runDb(const std::function<void(QSqlDatabase &)> &fn)
{
    if (!QFileInfo::exists(dbPath()))
        return false;
    const QString conn = QStringLiteral("zabot-setup-db");
    bool ok = false;
    {
        QSqlDatabase db = QSqlDatabase::contains(conn) ? QSqlDatabase::database(conn) : QSqlDatabase::addDatabase("QSQLITE", conn);
        db.setDatabaseName(dbPath());
        db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=300");
        if (db.isOpen() || db.open()) {
            fn(db);
            ok = true;
        }
    }
    QSqlDatabase::removeDatabase(conn);
    return ok;
}

static QString agentCommand(const QString &agent)
{
    static const QHash<QString, QString> cmds = {
        { "claude-code", "claude" }, { "codex", "codex" }, { "gemini", "gemini" },
        { "opencode", "opencode" }, { "copilot", "copilot" }, { "qwen", "qwen" },
        { "cursor", "cursor-agent" }, { "grok", "grok" }, { "kimi", "kimi" },
        { "devin", "devin" }, { "mistral", "vibe-acp" }, { "hermes", "hermes" },
        { "antigravity", "agy" }
    };
    return cmds.value(agent);
}

static bool credentialExists(const QString &agent, const QString &dir)
{
    if (dir.isEmpty())
        return false;
    static const QHash<QString, QStringList> files = {
        { "claude-code", { ".credentials.json" } },
        { "codex", { "auth.json" } },
        { "gemini", { ".gemini/oauth_creds.json", "oauth_creds.json" } },
        { "qwen", { "oauth_creds.json" } },
        { "copilot", { "hosts.json", "config.json" } }
    };
    for (const QString &f : files.value(agent))
        if (QFileInfo::exists(dir + "/" + f))
            return true;
    return false;
}

static bool systemCredentialExists(const QString &agent)
{
    const QString home = QDir::homePath();
    switch (qHash(agent)) {
    default: break;
    }
    if (agent == QLatin1String("claude-code"))
        return QFileInfo::exists(home + "/.claude/.credentials.json");
    if (agent == QLatin1String("codex"))
        return QFileInfo::exists(home + "/.codex/auth.json");
    if (agent == QLatin1String("gemini"))
        return QFileInfo::exists(home + "/.gemini/oauth_creds.json");
    if (agent == QLatin1String("qwen"))
        return QFileInfo::exists(home + "/.qwen/oauth_creds.json");
    return false;
}

static bool agentInstalled(const QString &agent)
{
    const QJsonDocument lock = readJsonFile(dataDir() + "/runtimes/lock.json");
    for (const QJsonValue &v : lock.object().value("runtimes").toArray()) {
        const QJsonObject o = v.toObject();
        if (o.value("agent").toString() == agent) {
            const QString path = QStringLiteral("%1/runtimes/%2/%3/%4").arg(dataDir(), agent,
                    o.value("version").toString(), o.value("entry").toString());
            if (QFileInfo::exists(path))
                return true;
        }
    }
    const QString cmd = agentCommand(agent);
    return !cmd.isEmpty() && !QStandardPaths::findExecutable(cmd).isEmpty();
}

bool SetupViewModel::accountsSupported(const QString &agent) const
{
    static const QStringList supported = {
        "claude-code", "codex", "gemini", "opencode", "copilot", "qwen", "cursor", "grok", "kimi", "devin", "mistral", "hermes"
    };
    return supported.contains(agent);
}

QString SetupViewModel::loginKind(const QString &agent) const
{
    if (!accountsSupported(agent))
        return QStringLiteral("none");
    return QStringLiteral("command");
}

QVariantMap SetupViewModel::status(const QString &agent) const
{
    const QString cmd = agentCommand(agent);
    const bool installed = agentInstalled(agent);
    QVariantMap s;
    s.insert("known", true);
    s.insert("installable", !cmd.isEmpty());
    s.insert("installing", false);
    s.insert("installed", installed);
    s.insert("outdated", false);
    s.insert("installCommand", cmd.isEmpty() ? QString() : QStringLiteral("npm install -g %1").arg(cmd));
    s.insert("docsUrl", QString());
    s.insert("nodeFound", !QStandardPaths::findExecutable("node").isEmpty());
    s.insert("needsNode", false);
    s.insert("hint", QString());
    s.insert("error", QString());
    s.insert("checking", false);
    s.insert("cliFound", installed);
    s.insert("log", QString());
    return s;
}

void SetupViewModel::check(const QString &agent)
{
    QTimer::singleShot(0, this, [this, agent]() { emit statusChanged(agent); });
}
void SetupViewModel::refreshAccounts(const QString &agent)
{
    QTimer::singleShot(0, this, [this, agent]() { emit accountsChanged(agent); });
}
void SetupViewModel::install(const QString &agent)
{
    const QString msg = QStringLiteral("Instalação automática não disponível neste build de reconstrução.");
    QTimer::singleShot(0, this, [this, agent, msg]() {
        emit statusChanged(agent);
        emit installFinished(agent, false, msg);
        emit failed(msg);
    });
}
void SetupViewModel::cancelInstall(const QString &agent) { emit statusChanged(agent); }

QVariantList SetupViewModel::accounts(const QString &agent) const
{
    QVariantList out;
    const QString def = defaultAccount(agent);
    QVariantMap sys;
    sys.insert("id", "system");
    sys.insert("label", QStringLiteral("Conta do sistema"));
    sys.insert("system", true);
    sys.insert("isDefault", def == QLatin1String("system"));
    sys.insert("loggedIn", systemCredentialExists(agent));
    sys.insert("busy", false);
    sys.insert("error", QString());
    sys.insert("login", loginState("system"));
    out << sys;

    QList<QVariantMap> rows;
    runDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare("SELECT account_id, label, is_default FROM ag_accounts WHERE agent_id = ? ORDER BY created_at_ms");
        q.addBindValue(agent);
        if (q.exec()) {
            while (q.next()) {
                const QString id = q.value(0).toString();
                QVariantMap a;
                a.insert("id", id);
                a.insert("label", q.value(1).toString());
                a.insert("system", false);
                a.insert("isDefault", def == id);
                a.insert("loggedIn", credentialExists(agent, dataDir() + "/accounts/" + agent + "/" + id));
                a.insert("busy", false);
                a.insert("error", QString());
                a.insert("login", loginState(id));
                rows << a;
            }
        }
    });
    // Accounts created only in the local fallback file (if the DB was unavailable).
    if (rows.isEmpty()) {
        const QJsonArray arr = m_data.value("accounts").toObject().value(agent).toArray();
        for (const QJsonValue &v : arr) {
            const QJsonObject o = v.toObject();
            const QString id = o.value("id").toString();
            QVariantMap a;
            a.insert("id", id);
            a.insert("label", o.value("label").toString());
            a.insert("system", false);
            a.insert("isDefault", def == id);
            a.insert("loggedIn", credentialExists(agent, dataDir() + "/accounts/" + agent + "/" + id));
            a.insert("busy", false);
            a.insert("error", QString());
            a.insert("login", loginState(id));
            rows << a;
        }
    }
    for (const QVariantMap &r : rows)
        out << r;
    return out;
}

void SetupViewModel::createAccount(const QString &agent, const QString &label)
{
    if (label.trimmed().isEmpty())
        return;
    const QString id = "acc_" + QUuid::createUuid().toString(QUuid::WithoutBraces).remove('-');
    QDir().mkpath(dataDir() + "/accounts/" + agent + "/" + id);
    bool stored = false;
    runDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare("INSERT INTO ag_accounts (account_id, agent_id, label, is_default, created_at_ms, last_used_at_ms) VALUES (?, ?, ?, 0, ?, 0)");
        q.addBindValue(id);
        q.addBindValue(agent);
        q.addBindValue(label.trimmed());
        q.addBindValue(QDateTime::currentMSecsSinceEpoch());
        stored = q.exec();
    });
    if (!stored) {
        QJsonObject accounts = m_data.value("accounts").toObject();
        QJsonArray arr = accounts.value(agent).toArray();
        QJsonObject o;
        o.insert("id", id);
        o.insert("label", label.trimmed());
        arr.append(o);
        accounts.insert(agent, arr);
        m_data.insert("accounts", accounts);
        save();
    }
    emit accountsChanged(agent);
}

void SetupViewModel::setDefaultAccount(const QString &agent, const QString &id)
{
    bool ok = false;
    runDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare("UPDATE ag_accounts SET is_default = CASE WHEN account_id = ? THEN 1 ELSE 0 END WHERE agent_id = ?");
        q.addBindValue(id == QLatin1String("system") ? QStringLiteral("") : id);
        q.addBindValue(agent);
        ok = q.exec();
    });
    QJsonObject defaults = m_data.value("defaults").toObject();
    defaults.insert(agent, id);
    m_data.insert("defaults", defaults);
    save();
    emit accountsChanged(agent);
}

QVariantMap SetupViewModel::loginState(const QString &id) const
{
    Q_UNUSED(id);
    QVariantMap m;
    m.insert("active", false);
    m.insert("ok", false);
    m.insert("error", QString());
    m.insert("url", QString());
    m.insert("step", "none");
    return m;
}

void SetupViewModel::login(const QString &id)
{
    emit loginChanged(id);
    emit failed(QStringLiteral("Login interativo não disponível neste build de reconstrução."));
}
void SetupViewModel::sendLoginCode(const QString &id, const QString &code)
{
    Q_UNUSED(code);
    emit loginChanged(id);
}
void SetupViewModel::cancelLogin(const QString &id) { emit loginChanged(id); }

QString SetupViewModel::loginCommand(const QString &id) const
{
    QString agent;
    runDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare("SELECT agent_id FROM ag_accounts WHERE account_id = ? LIMIT 1");
        q.addBindValue(id);
        if (q.exec() && q.next())
            agent = q.value(0).toString();
    });
    if (agent.isEmpty())
        agent = QStringLiteral("claude-code");
    const QString cmd = agentCommand(agent);
    if (agent == QLatin1String("claude-code"))
        return QStringLiteral("claude /login");
    return cmd.isEmpty() ? QStringLiteral("login") : cmd + QStringLiteral(" login");
}

QString SetupViewModel::accountDir(const QString &id) const
{
    if (id == QLatin1String("system"))
        return QDir::homePath();
    QString agent;
    runDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare("SELECT agent_id FROM ag_accounts WHERE account_id = ? LIMIT 1");
        q.addBindValue(id);
        if (q.exec() && q.next())
            agent = q.value(0).toString();
    });
    QString dir;
    if (!agent.isEmpty())
        dir = dataDir() + "/accounts/" + agent + "/" + id;
    else {
        QDir root(dataDir() + "/accounts");
        for (const QString &a : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString cand = root.filePath(a + "/" + id);
            if (QFileInfo::exists(cand)) { dir = cand; break; }
        }
    }
    if (dir.isEmpty())
        dir = dataDir() + "/accounts/" + id;
    QDir().mkpath(dir);
    return dir;
}

void SetupViewModel::removeAccount(const QString &id)
{
    QString agent;
    runDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare("SELECT agent_id FROM ag_accounts WHERE account_id = ? LIMIT 1");
        q.addBindValue(id);
        if (q.exec() && q.next())
            agent = q.value(0).toString();
        QSqlQuery d(db);
        d.prepare("DELETE FROM ag_accounts WHERE account_id = ?");
        d.addBindValue(id);
        d.exec();
    });
    if (agent.isEmpty()) {
        QJsonObject accounts = m_data.value("accounts").toObject();
        for (auto it = accounts.begin(); it != accounts.end(); ++it) {
            QJsonArray arr = it.value().toArray();
            for (int i = 0; i < arr.size(); ++i) {
                if (arr.at(i).toObject().value("id").toString() == id) {
                    arr.removeAt(i);
                    agent = it.key();
                    break;
                }
            }
            accounts.insert(it.key(), arr);
        }
        if (!agent.isEmpty()) {
            m_data.insert("accounts", accounts);
            save();
        }
    }
    if (!agent.isEmpty())
        emit accountsChanged(agent);
}

void SetupViewModel::renameAccount(const QString &id, const QString &label)
{
    QString agent;
    runDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare("SELECT agent_id FROM ag_accounts WHERE account_id = ? LIMIT 1");
        q.addBindValue(id);
        if (q.exec() && q.next())
            agent = q.value(0).toString();
        QSqlQuery u(db);
        u.prepare("UPDATE ag_accounts SET label = ? WHERE account_id = ?");
        u.addBindValue(label);
        u.addBindValue(id);
        u.exec();
    });
    if (agent.isEmpty()) {
        QJsonObject accounts = m_data.value("accounts").toObject();
        for (auto it = accounts.begin(); it != accounts.end(); ++it) {
            QJsonArray arr = it.value().toArray();
            for (int i = 0; i < arr.size(); ++i) {
                QJsonObject o = arr.at(i).toObject();
                if (o.value("id").toString() == id) {
                    o.insert("label", label);
                    arr[i] = o;
                    agent = it.key();
                }
            }
            accounts.insert(it.key(), arr);
        }
        if (!agent.isEmpty()) {
            m_data.insert("accounts", accounts);
            save();
        }
    }
    if (!agent.isEmpty())
        emit accountsChanged(agent);
}

QString SetupViewModel::accountLabel(const QString &id) const
{
    if (id == QLatin1String("system"))
        return QStringLiteral("Conta do sistema");
    QString label;
    runDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare("SELECT label FROM ag_accounts WHERE account_id = ? LIMIT 1");
        q.addBindValue(id);
        if (q.exec() && q.next())
            label = q.value(0).toString();
    });
    if (!label.isEmpty())
        return label;
    const QJsonObject accounts = m_data.value("accounts").toObject();
    for (auto it = accounts.begin(); it != accounts.end(); ++it) {
        for (const QJsonValue &v : it.value().toArray()) {
            const QJsonObject o = v.toObject();
            if (o.value("id").toString() == id)
                return o.value("label").toString(id);
        }
    }
    return id;
}

QString SetupViewModel::defaultAccount(const QString &agent) const
{
    QString def;
    runDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare("SELECT account_id FROM ag_accounts WHERE agent_id = ? AND is_default = 1 LIMIT 1");
        q.addBindValue(agent);
        if (q.exec() && q.next())
            def = q.value(0).toString();
    });
    if (!def.isEmpty())
        return def;
    return m_data.value("defaults").toObject().value(agent).toString("system");
}

// ===========================================================================
// RoutinesViewModel
// ===========================================================================
RoutinesViewModel::RoutinesViewModel(BotsViewModel *bots, QObject *parent)
    : QObject(parent), m_bots(bots)
{
    m_timer = new QTimer(this);
    m_timer->setInterval(30000);
    connect(m_timer, &QTimer::timeout, this, &RoutinesViewModel::scheduleTick);
    m_timer->start();
}

QString RoutinesViewModel::pathFor(const QString &botId) const
{
    const QString d = dataDir() + "/routines";
    QDir().mkpath(d);
    return d + "/" + botId + ".json";
}

static QString runsFilePath() { return dataDir() + "/routine-runs.json"; }

QJsonArray RoutinesViewModel::routinesOf(const QString &botId) const
{
    const QJsonDocument doc = readJsonFile(pathFor(botId));
    return doc.isArray() ? doc.array() : QJsonArray();
}

void RoutinesViewModel::setRoutines(const QString &botId, const QJsonArray &arr)
{
    writeJsonFile(pathFor(botId), QJsonDocument(arr));
}

static QString scheduleText(const QJsonObject &s)
{
    const QString type = s.value("type").toString("manual");
    const QString time = s.value("time").toString("09:00");
    if (type == "daily") return QStringLiteral("Todo dia às %1").arg(time);
    if (type == "weekdays") return QStringLiteral("Dias úteis às %1").arg(time);
    if (type == "weekly") return QStringLiteral("Semanalmente às %1").arg(time);
    if (type == "monthly") return QStringLiteral("Todo mês, dia %1, às %2").arg(s.value("day").toInt(1)).arg(time);
    if (type == "interval") return QStringLiteral("A cada %1 min").arg(s.value("minutes").toInt(60));
    if (type == "once") return QStringLiteral("Uma vez em %1").arg(s.value("at").toString());
    if (type == "cron") return s.value("expr").toString();
    return QStringLiteral("Só quando eu pedir");
}

QVariantList RoutinesViewModel::runsOf(const QString &botId, const QString &routineId) const
{
    const QJsonDocument doc = readJsonFile(runsFilePath());
    const QString key = botId + "|" + routineId;
    return doc.object().value(key).toArray().toVariantList();
}

void RoutinesViewModel::appendRun(const QString &botId, const QString &routineId, const QVariantMap &run)
{
    QJsonObject all = readJsonFile(runsFilePath()).object();
    const QString key = botId + "|" + routineId;
    QJsonArray arr = all.value(key).toArray();
    arr.prepend(QJsonObject::fromVariantMap(run));
    while (arr.size() > 30)
        arr.removeLast();
    all.insert(key, arr);
    writeJsonFile(runsFilePath(), all);
}

QVariantList RoutinesViewModel::forBot(const QString &botId) const
{
    QVariantList out;
    const QJsonArray arr = routinesOf(botId);
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        const QString id = o.value("id").toString();
        const QString key = botId + "|" + id;
        const QVariantList runs = runsOf(botId, id);
        const QVariantMap last = runs.isEmpty() ? QVariantMap() : runs.first().toMap();
        QVariantMap m = o.toVariantMap();
        m.insert("id", id);
        m.insert("name", o.value("title").toString("Rotina"));
        m.insert("title", o.value("title").toString("Rotina"));
        m.insert("enabled", o.value("enabled").toBool(true));
        m.insert("running", m_running.contains(key));
        m.insert("scheduleText", scheduleText(o.value("schedule").toObject()));
        m.insert("next", m_next.value(key).isValid() && o.value("enabled").toBool(true)
                 ? m_next.value(key).toString("dd/MM HH:mm") : QString());
        m.insert("last", last.value("when"));
        m.insert("lastState", last.value("state"));
        m.insert("botId", botId);
        out << m;
    }
    return out;
}

QVariantList RoutinesViewModel::all() const
{
    QVariantList out;
    QDir dir(dataDir() + "/routines");
    const QStringList files = dir.entryList({ "*.json" }, QDir::Files);
    for (const QString &fn : files) {
        const QString botId = QFileInfo(fn).completeBaseName();
        for (const QVariant &v : forBot(botId)) {
            QVariantMap m = v.toMap();
            m.insert("botId", botId);
            out << m;
        }
    }
    return out;
}

QVariantMap RoutinesViewModel::routine(const QString &botId, const QString &id) const
{
    for (const QJsonValue &v : routinesOf(botId)) {
        const QJsonObject o = v.toObject();
        if (o.value("id").toString() == id) {
            const QString key = botId + "|" + id;
            const QVariantList runs = runsOf(botId, id);
            const QVariantMap last = runs.isEmpty() ? QVariantMap() : runs.first().toMap();
            QVariantMap m = o.toVariantMap();
            m.insert("name", o.value("title").toString("Rotina"));
            m.insert("scheduleText", scheduleText(o.value("schedule").toObject()));
            m.insert("running", m_running.contains(key));
            m.insert("next", m_next.value(key).isValid() ? m_next.value(key).toString("dd/MM HH:mm") : QString());
            m.insert("last", last.value("when"));
            m.insert("lastState", last.value("state"));
            m.insert("live", m_running.contains(key));
            return m;
        }
    }
    return QVariantMap();
}

QVariantList RoutinesViewModel::runs(const QString &botId, const QString &id) const
{
    return runsOf(botId, id);
}

QVariantMap RoutinesViewModel::usage(const QString &botId) const
{
    QVariantMap out;
    QVariantList recentRuns;
    qint64 tokensToday = 0;
    int failures = 0;
    const QJsonArray arr = routinesOf(botId);
    const QDate today = QDate::currentDate();
    for (const QJsonValue &rv : arr) {
        const QString rid = rv.toObject().value("id").toString();
        for (const QVariant &runv : runsOf(botId, rid)) {
            QVariantMap run = runv.toMap();
            run.insert("routineId", rid);
            run.insert("routineName", rv.toObject().value("title").toString());
            recentRuns << run;
            const qint64 ms = qint64(run.value("startedMs").toDouble());
            if (QDateTime::fromMSecsSinceEpoch(ms).date() == today)
                tokensToday += qint64(run.value("tokens").toDouble());
            if (run.value("state").toString() == QLatin1String("failed"))
                ++failures;
        }
    }
    std::sort(recentRuns.begin(), recentRuns.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("startedMs").toDouble() > b.toMap().value("startedMs").toDouble();
    });
    if (recentRuns.size() > 30)
        recentRuns = recentRuns.mid(0, 30);
    out.insert("runs", recentRuns);
    out.insert("tokensToday", double(tokensToday));
    out.insert("runsLastHour", 0);
    out.insert("failures", failures);
    const QVariantMap bot = m_bots ? m_bots->bot(botId) : QVariantMap();
    out.insert("dailyTokens", bot.value("dailyTokens", 2000000));
    out.insert("runsPerHour", bot.value("runsPerHour", 12));
    out.insert("maxFailures", bot.value("maxFailures", 5));
    return out;
}

QVariantMap RoutinesViewModel::blank(const QString &botId) const
{
    Q_UNUSED(botId);
    QVariantMap m;
    m.insert("id", QString());
    m.insert("title", QString());
    m.insert("instruction", QString());
    m.insert("enabled", true);
    QVariantMap s;
    s.insert("type", "manual");
    s.insert("time", "09:00");
    s.insert("days", QVariantList{ 1 });
    s.insert("day", 1);
    s.insert("minutes", 60);
    s.insert("at", QString());
    s.insert("expr", QString());
    m.insert("schedule", s);
    m.insert("missed", "run_once");
    m.insert("graceMinutes", 60);
    m.insert("overlap", "skip");
    m.insert("onLimit", "skip");
    m.insert("events", 0);
    return m;
}

QDateTime RoutinesViewModel::nextFire(const QVariantMap &routine, const QDateTime &from) const
{
    const QVariantMap s = routine.value("schedule").toMap();
    QString type = s.value("type").toString(); if (type.isEmpty()) type = QStringLiteral("manual");
    QString timeStr = s.value("time").toString(); if (timeStr.isEmpty()) timeStr = QStringLiteral("09:00");
    const QTime t = QTime::fromString(timeStr, "HH:mm");
    if (!t.isValid() && type != QLatin1String("interval") && type != QLatin1String("once") && type != QLatin1String("manual"))
        return QDateTime();
    QDateTime base = from;
    auto atTime = [&](const QDate &d) {
        QDateTime dt(d, t.isValid() ? t : QTime(9, 0));
        return dt;
    };
    if (type == QLatin1String("daily")) {
        QDateTime dt = atTime(base.date());
        if (dt <= base) dt = atTime(base.date().addDays(1));
        return dt;
    }
    if (type == QLatin1String("weekdays")) {
        QDate d = base.date();
        for (int i = 0; i < 8; ++i) {
            const QDateTime dt = atTime(d.addDays(i));
            if (dt > base && d.addDays(i).dayOfWeek() >= 1 && d.addDays(i).dayOfWeek() <= 5)
                return dt;
        }
        return QDateTime();
    }
    if (type == QLatin1String("weekly")) {
        QVariantList days = s.value("days").toList();
        if (days.isEmpty()) days << 1;
        for (int i = 0; i < 14; ++i) {
            const QDate d = base.date().addDays(i);
            const int jsDay = d.dayOfWeek() % 7; // Sunday = 0
            bool match = false;
            for (const QVariant &dv : days) if (dv.toInt() == jsDay || dv.toInt() == d.dayOfWeek()) match = true;
            if (match) {
                const QDateTime dt = atTime(d);
                if (dt > base) return dt;
            }
        }
        return QDateTime();
    }
    if (type == QLatin1String("monthly")) {
        const int day = qMax(1, s.value("day", 1).toInt());
        for (int i = 0; i < 14; ++i) {
            QDate d(base.date().year(), base.date().month(), 1);
            d = d.addMonths(i);
            const int lastDay = d.daysInMonth();
            const QDate cand(d.year(), d.month(), qMin(day, lastDay));
            const QDateTime dt = atTime(cand);
            if (dt > base) return dt;
        }
        return QDateTime();
    }
    if (type == QLatin1String("interval")) {
        const int minutes = qMax(1, s.value("minutes", 60).toInt());
        return base.addSecs(minutes * 60);
    }
    if (type == QLatin1String("once")) {
        const QString at = s.value("at").toString();
        QDateTime dt = QDateTime::fromString(at, Qt::ISODate);
        if (!dt.isValid()) dt = QDateTime::fromString(at, "yyyy-MM-dd HH:mm");
        return dt > base ? dt : QDateTime();
    }
    return QDateTime();
}

void RoutinesViewModel::scheduleTick()
{
    if (!m_bots)
        return;
    const QDateTime now = QDateTime::currentDateTime();
    bool changed = false;
    for (const QVariant &bv : m_bots->everyone()) {
        const QString botId = bv.toMap().value("botId").toString();
        if (botId.isEmpty())
            continue;
        for (const QJsonValue &rv : routinesOf(botId)) {
            const QJsonObject ro = rv.toObject();
            const QString id = ro.value("id").toString();
            const bool enabled = ro.value("enabled").toBool(true);
            const QString key = botId + "|" + id;
            if (!enabled) {
                m_next.remove(key);
                continue;
            }
            if (!m_next.contains(key)) {
                const QDateTime nf = nextFire(ro.toVariantMap(), now);
                if (nf.isValid())
                    m_next.insert(key, nf);
                continue;
            }
            if (m_next.value(key).isValid() && m_next.value(key) <= now && !m_running.contains(key)) {
                startRun(botId, id, QStringLiteral("schedule"));
                const QDateTime nf = nextFire(ro.toVariantMap(), now);
                if (nf.isValid()) m_next.insert(key, nf);
                else m_next.remove(key);
                changed = true;
            }
        }
    }
    if (changed)
        emit revisionChanged();
}

int RoutinesViewModel::save(const QString &botId, const QVariantMap &form)
{
    if (botId.isEmpty()) {
        emit failed(QStringLiteral("Rotina sem agente."));
        return 0;
    }
    const QString title = form.value("title").toString().trimmed();
    if (title.isEmpty()) {
        emit failed(QStringLiteral("Dê um nome à rotina."));
        return 0;
    }
    QJsonObject o = QJsonObject::fromVariantMap(form);
    QString id = o.value("id").toString();
    if (id.isEmpty()) {
        id = "rt_" + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
        o.insert("id", id);
    }
    QJsonArray arr = routinesOf(botId);
    bool replaced = false;
    for (int i = 0; i < arr.size(); ++i) {
        if (arr.at(i).toObject().value("id").toString() == id) {
            arr[i] = o;
            replaced = true;
            break;
        }
    }
    if (!replaced)
        arr.append(o);
    setRoutines(botId, arr);
    const QString key = botId + "|" + id;
    if (o.value("enabled").toBool(true)) {
        const QDateTime nf = nextFire(o.toVariantMap(), QDateTime::currentDateTime());
        if (nf.isValid()) m_next.insert(key, nf); else m_next.remove(key);
    } else {
        m_next.remove(key);
    }
    ++m_revision;
    emit saved(botId, id);
    emit revisionChanged();
    return m_revision;
}

void RoutinesViewModel::setEnabled(const QString &botId, const QString &id, bool enabled)
{
    QJsonArray arr = routinesOf(botId);
    for (int i = 0; i < arr.size(); ++i) {
        QJsonObject o = arr.at(i).toObject();
        if (o.value("id").toString() == id) {
            o.insert("enabled", enabled);
            arr[i] = o;
        }
    }
    setRoutines(botId, arr);
    const QString key = botId + "|" + id;
    if (!enabled) {
        m_next.remove(key);
        if (m_running.contains(key)) {
            m_running.value(key)->cancel();
        }
    } else {
        const QVariantMap r = routine(botId, id);
        const QDateTime nf = nextFire(r, QDateTime::currentDateTime());
        if (nf.isValid()) m_next.insert(key, nf);
    }
    ++m_revision;
    emit revisionChanged();
}

void RoutinesViewModel::startRun(const QString &botId, const QString &routineId, const QString &cause)
{
    const QString key = botId + "|" + routineId;
    if (m_running.contains(key))
        return;
    QJsonObject ro;
    for (const QJsonValue &v : routinesOf(botId)) {
        if (v.toObject().value("id").toString() == routineId) {
            ro = v.toObject();
            break;
        }
    }
    if (ro.isEmpty()) {
        emit failed(QStringLiteral("Rotina não encontrada."));
        return;
    }
    const QVariantMap bot = m_bots ? m_bots->bot(botId) : QVariantMap();
    const QString agent = bot.value("agent").toString();
    const QVariantMap launch = m_bots ? m_bots->launchFor(agent, botId) : QVariantMap();
    const QString program = launch.value("program").toString();
    const qint64 started = nowMs();
    const QString runId = "run_" + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    if (program.isEmpty()) {
        QVariantMap run;
        run.insert("id", runId);
        run.insert("state", QStringLiteral("failed"));
        run.insert("cause", cause);
        run.insert("when", QDateTime::currentDateTime().toString("dd/MM HH:mm"));
        run.insert("startedMs", double(started));
        run.insert("duration", QStringLiteral("0s"));
        run.insert("active", false);
        run.insert("reason", QStringLiteral("Agente %1 não instalado.").arg(agent));
        run.insert("summary", QString());
        run.insert("tokens", 0);
        appendRun(botId, routineId, run);
        ++m_revision;
        emit revisionChanged();
        return;
    }
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("PATH", QStringLiteral("/opt/zabot/node/bin:%1/.local/bin:%2").arg(QDir::homePath(), env.value("PATH")));
    if (!launch.value("envName").toString().isEmpty())
        env.insert(launch.value("envName").toString(), launch.value("envValue").toString());
    const QString cwd = launch.value("cwd").toString();
    QDir().mkpath(cwd);
    AcpClient *client = new AcpClient(this);
    m_running.insert(key, client);
    m_chunks.insert(key, QString());
    m_started.insert(key, started);
    m_causes.insert(key, cause);
    m_runIds.insert(key, runId);
    const QString title = ro.value("title").toString();
    const QString instr = ro.value("instruction").toString();
    connect(client, &AcpClient::chunk, this, [this, key](const QString &text) { m_chunks[key] += text; });
    connect(client, &AcpClient::stderrText, this, [](const QString &) {});
    auto finish = [this, key, botId, routineId, title, started, runId](const QString &state, const QString &reason) {
        AcpClient *c = m_running.take(key);
        if (c) { c->disconnect(this); c->stopProcess(); c->deleteLater(); }
        const QString text = m_chunks.take(key);
        const QString cause = m_causes.take(key);
        m_started.remove(key);
        m_runIds.remove(key);
        QVariantMap run;
        run.insert("id", runId);
        run.insert("state", state);
        run.insert("cause", cause);
        run.insert("when", QDateTime::currentDateTime().toString("dd/MM HH:mm"));
        run.insert("startedMs", double(started));
        const qint64 dur = nowMs() - started;
        run.insert("duration", dur < 60000 ? QStringLiteral("%1s").arg(dur / 1000) : QStringLiteral("%1min").arg(dur / 60000));
        run.insert("active", false);
        run.insert("reason", reason);
        run.insert("summary", text.simplified().left(300));
        run.insert("tokens", 0);
        Q_UNUSED(title);
        appendRun(botId, routineId, run);
        ++m_revision;
        emit revisionChanged();
    };
    connect(client, &AcpClient::promptFinished, this, [finish](const QString &stopReason) {
        finish(stopReason == QLatin1String("cancelled") ? QStringLiteral("cancelled") : QStringLiteral("succeeded"), QString());
    });
    connect(client, &AcpClient::failed, this, [finish](const QString &msg) {
        finish(QStringLiteral("failed"), msg);
    });
    QString bname = bot.value("name").toString(); if (bname.isEmpty()) bname = botId;
    QString sp = QStringLiteral("Você é o bot \"%1\" e está executando a rotina \"%2\".\n\n## Função\n%3\n\n## Nesta rotina\n%4\n")
            .arg(bname, title, bot.value("instruction").toString(), instr);
    client->connectSession(cwd, bot.value("model").toString(), bot.value("effort").toString(),
                           QStringLiteral("auto"), QJsonArray(), sp);
    client->start(program, launch.value("args").toStringList(), cwd, env);
    QJsonArray blocks;
    QJsonObject tb;
    tb.insert("type", "text");
    tb.insert("text", instr.isEmpty() ? title : instr);
    blocks.append(tb);
    client->prompt(blocks);
    ++m_revision;
    emit revisionChanged();
}

void RoutinesViewModel::runNow(const QString &botId, const QString &id)
{
    startRun(botId, id, QStringLiteral("manual"));
}

void RoutinesViewModel::cancel(const QString &botId, const QString &id)
{
    const QString key = botId + "|" + id;
    if (AcpClient *c = m_running.value(key))
        c->cancel();
}

void RoutinesViewModel::remove(const QString &botId, const QString &id)
{
    QJsonArray arr = routinesOf(botId);
    for (int i = 0; i < arr.size(); ++i) {
        if (arr.at(i).toObject().value("id").toString() == id) {
            arr.removeAt(i);
            break;
        }
    }
    setRoutines(botId, arr);
    const QString key = botId + "|" + id;
    if (m_running.contains(key))
        m_running.value(key)->cancel();
    m_next.remove(key);
    ++m_revision;
    emit removed(botId, id);
    emit revisionChanged();
}

void RoutinesViewModel::copyRunCommand(const QString &botId, const QString &id)
{
    const QString cmd = QStringLiteral("zabot-headless routine run --bot %1 --routine %2").arg(botId, id);
    if (auto *cb = QGuiApplication::clipboard())
        cb->setText(cmd);
    emit copied(cmd);
}

// ===========================================================================
// DraftsViewModel
// ===========================================================================
DraftsViewModel::DraftsViewModel(QObject *parent) : QObject(parent) {}

void DraftsViewModel::generate(const QString &description, const QString &agent)
{
    Q_UNUSED(agent);
    m_error.clear();
    if (description.trimmed().isEmpty())
        return;
    m_draft.clear();
    QString name = description.simplified().section(' ', 0, 5);
    if (name.size() > 40) name = name.left(40);
    m_draft.insert("name", name);
    m_draft.insert("title", name);
    m_draft.insert("instruction", description.trimmed());
    m_draft.insert("routines", QVariantList());
    m_draft.insert("connectors", QVariantList());
    m_draft.insert("skills", QVariantList());
    m_draft.insert("icon", "flabot");
    const QStringList parts = { "identity", "instruction", "routines", "connectors", "skills" };
    m_accepted.clear();
    for (const QString &p : parts)
        m_accepted.insert(p, p == "routines" || p == "connectors" || p == "skills");
    emit changed();
}

void DraftsViewModel::cancel() { emit changed(); }

void DraftsViewModel::clear()
{
    m_draft.clear();
    m_accepted.clear();
    m_error.clear();
    emit changed();
}

bool DraftsViewModel::readyToSave() const
{
    if (m_draft.isEmpty())
        return false;
    const QStringList parts = { "identity", "instruction", "routines", "connectors", "skills" };
    for (const QString &p : parts)
        if (!m_accepted.value(p, false).toBool())
            return false;
    return true;
}

void DraftsViewModel::create(const QString &agent, const QString &model, const QString &effort, const QString &timezone)
{
    Q_UNUSED(timezone);
    if (!readyToSave() || !m_bots) {
        emit failed(QStringLiteral("Aceite todas as partes antes de criar o agente."));
        return;
    }
    if (m_bots) {
        static bool wired = false;
        if (!wired) {
            wired = true;
            connect(m_bots, &BotsViewModel::saved, this, [this](const QString &id, int ticket) {
                if (ticket == m_pendingTicket) {
                    m_saving = false;
                    m_pendingTicket = 0;
                    m_draft.clear();
                    m_accepted.clear();
                    emit changed();
                    emit created(id);
                }
            });
            connect(m_bots, QOverload<const QString &, int>::of(&BotsViewModel::failed), this,
                    [this](const QString &msg, int ticket) {
                        if (ticket == m_pendingTicket) {
                            m_saving = false;
                            m_pendingTicket = 0;
                            m_error = msg;
                            emit changed();
                            emit failed(msg);
                        }
                    });
        }
    }
    m_saving = true;
    QVariantMap form;
    form.insert("name", m_draft.value("name"));
    form.insert("title", m_draft.value("title"));
    form.insert("instruction", m_draft.value("instruction"));
    form.insert("icon", m_draft.value("icon", "flabot"));
    form.insert("color", QStringLiteral("#fc5f4d"));
    form.insert("agent", agent);
    form.insert("model", model);
    form.insert("effort", effort);
    m_pendingTicket = m_bots->save(form, true);
    emit changed();
}

QString DraftsViewModel::connectorName(const QString &id) const
{
    return m_connectors ? m_connectors->nameOf(id) : id;
}

void DraftsViewModel::edit(const QString &part, const QVariantMap &copy)
{
    Q_UNUSED(part);
    for (auto it = copy.begin(); it != copy.end(); ++it)
        m_draft.insert(it.key(), it.value());
    emit changed();
}

void DraftsViewModel::redo(const QString &part, const QString &hint)
{
    Q_UNUSED(part); Q_UNUSED(hint);
    emit changed();
}

void DraftsViewModel::accept(const QString &part, bool accepted)
{
    if (m_draft.isEmpty())
        return;
    m_accepted.insert(part, accepted);
    emit changed();
}

// ===========================================================================
// UsageViewModel
// ===========================================================================
UsageViewModel::UsageViewModel(QObject *parent) : QObject(parent) {}

// ===========================================================================
// ApprovalsViewModel
// ===========================================================================
ApprovalsViewModel::ApprovalsViewModel(QObject *parent) : QObject(parent) {}

void ApprovalsViewModel::addPending(const QVariantMap &approval)
{
    m_pending.append(approval);
    emit pendingChanged();
}

void ApprovalsViewModel::approve(const QString &id, const QString &scope)
{
    for (int i = 0; i < m_pending.size(); ++i) {
        if (m_pending.at(i).toMap().value("id").toString() == id) {
            m_pending.removeAt(i);
            emit pendingChanged();
            emit approved(id, scope);
            return;
        }
    }
}

void ApprovalsViewModel::deny(const QString &id)
{
    for (int i = 0; i < m_pending.size(); ++i) {
        if (m_pending.at(i).toMap().value("id").toString() == id) {
            m_pending.removeAt(i);
            emit pendingChanged();
            emit denied(id);
            return;
        }
    }
}

void ApprovalsViewModel::reloadRules() { emit rulesChanged(); }
void ApprovalsViewModel::removeRule(const QString &id) { Q_UNUSED(id); emit rulesChanged(); }

// ===========================================================================
// RoomsViewModel
// ===========================================================================
RoomsViewModel::RoomsViewModel(BotsViewModel *bots, QObject *parent)
    : QObject(parent), m_bots(bots)
{
    load();
}

void RoomsViewModel::load()
{
    const QJsonDocument doc = readJsonFile(dataDir() + "/rooms.json");
    if (doc.isObject()) {
        m_rooms = doc.object().value("rooms").toArray();
        m_history = doc.object().value("history").toObject();
    }
}

void RoomsViewModel::save()
{
    QJsonObject o;
    o.insert("rooms", m_rooms);
    o.insert("history", m_history);
    writeJsonFile(dataDir() + "/rooms.json", o);
}

QVariantList RoomsViewModel::rooms() const
{
    QVariantList out;
    for (const QJsonValue &v : m_rooms) {
        const QJsonObject o = v.toObject();
        QVariantMap m;
        m.insert("id", o.value("id").toString());
        m.insert("title", o.value("title").toString());
        m.insert("state", o.value("state").toString("open"));
        m.insert("members", o.value("memberIds").toArray().size());
        m.insert("memberIds", o.value("memberIds").toArray().toVariantList());
        m.insert("taskOwner", o.value("taskOwner").toString());
        m.insert("busy", false);
        m.insert("turnName", QString());
        out << m;
    }
    return out;
}

QVariantMap RoomsViewModel::room(const QString &id) const
{
    for (const QJsonValue &v : m_rooms) {
        const QJsonObject o = v.toObject();
        if (o.value("id").toString() != id)
            continue;
        QVariantMap m;
        m.insert("id", id);
        m.insert("title", o.value("title").toString());
        m.insert("state", o.value("state").toString("open"));
        m.insert("taskOwner", o.value("taskOwner").toString());
        const QString th = o.value("turnHolder").toString();
        m.insert("turnHolder", th);
        m.insert("hasTurn", !th.isEmpty());
        m.insert("busy", !th.isEmpty());
        m.insert("turnName", th.isEmpty() ? QString() : (m_bots ? m_bots->bot(th).value("name", th).toString() : th));
        QVariantList members;
        for (const QJsonValue &mv : o.value("memberIds").toArray()) {
            const QString bid = mv.toString();
            const QVariantMap bot = m_bots ? m_bots->bot(bid) : QVariantMap();
            QVariantMap mm;
            mm.insert("botId", bid);
            mm.insert("name", bot.value("name", bid));
            mm.insert("color", bot.value("color"));
            mm.insert("icon", bot.value("icon", "flabot"));
            mm.insert("state", QStringLiteral("idle"));
            mm.insert("hasTurn", false);
            mm.insert("detail", QString());
            mm.insert("taskOwner", o.value("taskOwner").toString() == bid);
            members << mm;
        }
        m.insert("members", members);
        return m;
    }
    return {};
}

QVariantList RoomsViewModel::history(const QString &id) const
{
    QVariantList out;
    for (const QJsonValue &v : m_history.value(id).toArray()) {
        const QJsonObject o = v.toObject();
        QVariantMap m = o.toVariantMap();
        m.insert("fromOwner", o.value("author").toString() == QLatin1String("owner"));
        m.insert("fromZabot", o.value("author").toString() == QLatin1String("zabot"));
        m.insert("author", o.value("author").toString());
        m.insert("name", o.value("name").toString(o.value("author").toString()));
        out << m;
    }
    return out;
}

QVariantList RoomsViewModel::files(const QString &id) const
{
    Q_UNUSED(id);
    return {};
}

QString RoomsViewModel::create(const QString &title, const QVariantList &members, const QString &taskOwner)
{
    if (title.trimmed().isEmpty()) {
        emit failed(QStringLiteral("Dê um nome ao canal."));
        return QString();
    }
    const int max = maxMembers();
    if (members.isEmpty() || members.size() > max) {
        emit failed(QStringLiteral("Escolha de 1 a %1 agentes.").arg(max));
        return QString();
    }
    const QString id = "room_" + QUuid::createUuid().toString(QUuid::WithoutBraces).left(10);
    QJsonObject o;
    o.insert("id", id);
    o.insert("title", title.trimmed());
    o.insert("state", "open");
    o.insert("taskOwner", taskOwner.isEmpty() ? members.first().toString() : taskOwner);
    o.insert("turnHolder", "");
    QJsonArray ids;
    for (const QVariant &m : members)
        ids.append(m.toString());
    o.insert("memberIds", ids);
    m_rooms.append(o);
    save();
    ++m_revision;
    emit created(id);
    emit revisionChanged();
    return id;
}

void RoomsViewModel::archive(const QString &id)
{
    if (AcpClient *c = m_clients.take(id)) {
        c->disconnect(this);
        c->cancel();
        c->stopProcess();
        c->deleteLater();
    }
    for (int i = 0; i < m_rooms.size(); ++i) {
        QJsonObject o = m_rooms.at(i).toObject();
        if (o.value("id").toString() == id) {
            o.insert("state", "archived");
            m_rooms[i] = o;
        }
    }
    save();
    ++m_revision;
    emit revisionChanged();
}

void RoomsViewModel::reassign(const QString &id, const QString &bot)
{
    for (int i = 0; i < m_rooms.size(); ++i) {
        QJsonObject o = m_rooms.at(i).toObject();
        if (o.value("id").toString() == id) {
            o.insert("taskOwner", bot);
            m_rooms[i] = o;
        }
    }
    save();
    ++m_revision;
    emit revisionChanged();
}

void RoomsViewModel::folder(const QString &id)
{
    Q_UNUSED(id);
    QDesktopServices::openUrl(QUrl::fromLocalFile(dataDir()));
}

void RoomsViewModel::stop(const QString &id)
{
    if (AcpClient *c = m_clients.value(id))
        c->cancel();
    for (int i = 0; i < m_rooms.size(); ++i) {
        QJsonObject o = m_rooms.at(i).toObject();
        if (o.value("id").toString() == id) {
            o.insert("state", "stopped");
            m_rooms[i] = o;
        }
    }
    save();
    ++m_revision;
    emit revisionChanged();
}

void RoomsViewModel::resume(const QString &id)
{
    for (int i = 0; i < m_rooms.size(); ++i) {
        QJsonObject o = m_rooms.at(i).toObject();
        if (o.value("id").toString() == id) {
            o.insert("state", "open");
            m_rooms[i] = o;
        }
    }
    save();
    ++m_revision;
    emit revisionChanged();
}

static void appendRoomEntry(QJsonObject &history, const QString &roomId, const QString &author, const QString &text)
{
    QJsonArray arr = history.value(roomId).toArray();
    QJsonObject e;
    e.insert("seq", arr.size() + 1);
    e.insert("kind", "message");
    e.insert("author", author);
    e.insert("text", text);
    e.insert("atMs", double(nowMs()));
    arr.append(e);
    history.insert(roomId, arr);
}

void RoomsViewModel::reply(const QString &id, int seq, const QString &text)
{
    Q_UNUSED(seq);
    post(id, text);
}

void RoomsViewModel::post(const QString &id, const QString &text)
{
    if (text.trimmed().isEmpty())
        return;
    {
        QJsonArray arr = m_history.value(id).toArray();
        QJsonObject e;
        e.insert("seq", arr.size() + 1);
        e.insert("kind", "message");
        e.insert("author", "owner");
        e.insert("name", QStringLiteral("Você"));
        e.insert("text", text.trimmed());
        e.insert("atMs", double(nowMs()));
        arr.append(e);
        m_history.insert(id, arr);
    }
    save();
    ++m_revision;
    emit posted(id);
    emit revisionChanged();
    startRoomReply(id, text.trimmed());
}

void RoomsViewModel::startRoomReply(const QString &roomId, const QString &text)
{
    QJsonObject roomObj;
    for (const QJsonValue &v : m_rooms) {
        if (v.toObject().value("id").toString() == roomId) {
            roomObj = v.toObject();
            break;
        }
    }
    if (roomObj.isEmpty() || roomObj.value("state").toString("open") != QLatin1String("open"))
        return;
    if (m_clients.contains(roomId))
        return;
    const QJsonArray memberIds = roomObj.value("memberIds").toArray();
    QString botId = roomObj.value("taskOwner").toString();
    if (botId.isEmpty() || !memberIds.contains(QJsonValue(botId)))
        botId = memberIds.isEmpty() ? QString() : memberIds.first().toString();
    if (botId.isEmpty())
        return;
    const QVariantMap bot = m_bots ? m_bots->bot(botId) : QVariantMap();
    const QString agent = bot.value("agent").toString();
    const QVariantMap launch = m_bots ? m_bots->launchFor(agent, botId) : QVariantMap();
    const QString program = launch.value("program").toString();
    if (program.isEmpty()) {
        QJsonArray arr = m_history.value(roomId).toArray();
        QJsonObject e;
        e.insert("seq", arr.size() + 1);
        e.insert("kind", "message");
        e.insert("author", "zabot");
        e.insert("name", "zabot");
        e.insert("text", QStringLiteral("O agente %1 não está instalado neste computador.").arg(bot.value("name", botId).toString()));
        e.insert("atMs", double(nowMs()));
        arr.append(e);
        m_history.insert(roomId, arr);
        save();
        ++m_revision;
        emit revisionChanged();
        return;
    }
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("PATH", QStringLiteral("/opt/zabot/node/bin:%1/.local/bin:%2").arg(QDir::homePath(), env.value("PATH")));
    if (!launch.value("envName").toString().isEmpty())
        env.insert(launch.value("envName").toString(), launch.value("envValue").toString());
    const QString cwd = launch.value("cwd").toString();
    QDir().mkpath(cwd);
    AcpClient *client = new AcpClient(this);
    m_clients.insert(roomId, client);
    m_chunks.insert(roomId, QString());

    QString context = QStringLiteral("Você é o bot \"%1\" e participa do canal \"%2\" junto com outros agentes. Responda de forma direta e breve.\n\n## Função\n%3\n\n## Conversa até agora\n")
            .arg(bot.value("name", botId).toString(), roomObj.value("title").toString(), bot.value("instruction").toString());
    {
        QJsonArray arr = m_history.value(roomId).toArray();
        const int start = qMax(0, arr.size() - 12);
        for (int i = start; i < arr.size(); ++i) {
            const QJsonObject e = arr.at(i).toObject();
            context += QStringLiteral("%1: %2\n").arg(e.value("name").toString(e.value("author").toString()), e.value("text").toString());
        }
    }
    auto appendMember = [this, roomId, botId, bot](const QString &body) {
        QJsonArray arr = m_history.value(roomId).toArray();
        QJsonObject e;
        e.insert("seq", arr.size() + 1);
        e.insert("kind", "message");
        e.insert("author", "member");
        e.insert("name", bot.value("name", botId).toString());
        e.insert("botId", botId);
        e.insert("text", body);
        e.insert("atMs", double(nowMs()));
        arr.append(e);
        m_history.insert(roomId, arr);
        for (int i = 0; i < m_rooms.size(); ++i) {
            QJsonObject ro = m_rooms.at(i).toObject();
            if (ro.value("id").toString() == roomId) {
                ro.insert("turnHolder", "");
                m_rooms[i] = ro;
            }
        }
        save();
        ++m_revision;
        emit revisionChanged();
    };
    connect(client, &AcpClient::chunk, this, [this, roomId](const QString &chunk) { m_chunks[roomId] += chunk; });
    connect(client, &AcpClient::promptFinished, this, [this, roomId, client, appendMember](const QString &) {
        const QString body = m_chunks.take(roomId);
        m_clients.remove(roomId);
        client->disconnect(this);
        client->stopProcess();
        client->deleteLater();
        if (!body.trimmed().isEmpty())
            appendMember(body.trimmed());
        else {
            for (int i = 0; i < m_rooms.size(); ++i) {
                QJsonObject ro = m_rooms.at(i).toObject();
                if (ro.value("id").toString() == roomId) { ro.insert("turnHolder", ""); m_rooms[i] = ro; }
            }
            save();
            ++m_revision;
            emit revisionChanged();
        }
    });
    connect(client, &AcpClient::failed, this, [this, roomId, client](const QString &msg) {
        m_chunks.remove(roomId);
        m_clients.remove(roomId);
        client->disconnect(this);
        client->stopProcess();
        client->deleteLater();
        QJsonArray arr = m_history.value(roomId).toArray();
        QJsonObject e;
        e.insert("seq", arr.size() + 1);
        e.insert("kind", "message");
        e.insert("author", "zabot");
        e.insert("name", "zabot");
        e.insert("text", QStringLiteral("Falha do agente: %1").arg(msg));
        e.insert("atMs", double(nowMs()));
        arr.append(e);
        m_history.insert(roomId, arr);
        for (int i = 0; i < m_rooms.size(); ++i) {
            QJsonObject ro = m_rooms.at(i).toObject();
            if (ro.value("id").toString() == roomId) { ro.insert("turnHolder", ""); m_rooms[i] = ro; }
        }
        save();
        ++m_revision;
        emit revisionChanged();
    });
    client->connectSession(cwd, bot.value("model").toString(), bot.value("effort").toString(), QStringLiteral("auto"),
                           QJsonArray(), context);
    client->start(program, launch.value("args").toStringList(), cwd, env);
    QJsonArray blocks;
    QJsonObject tb;
    tb.insert("type", "text");
    tb.insert("text", text);
    blocks.append(tb);
    client->prompt(blocks);
    for (int i = 0; i < m_rooms.size(); ++i) {
        QJsonObject ro = m_rooms.at(i).toObject();
        if (ro.value("id").toString() == roomId) {
            ro.insert("turnHolder", botId);
            m_rooms[i] = ro;
        }
    }
    ++m_revision;
    emit revisionChanged();
}

// ===========================================================================
// RuntimesViewModel
// ===========================================================================
RuntimesViewModel::RuntimesViewModel(QObject *parent) : QObject(parent)
{
    load();
    buildRuntimes();
}

void RuntimesViewModel::load()
{
    const QJsonDocument doc = readJsonFile(dataDir() + "/runtimes-state.json");
    if (doc.isObject()) {
        m_managedFirst = doc.object().value("managedFirst").toBool(false);
        m_autoUpdate = doc.object().value("autoUpdate").toBool(true);
    }
}

void RuntimesViewModel::save()
{
    QJsonObject o;
    o.insert("managedFirst", m_managedFirst);
    o.insert("autoUpdate", m_autoUpdate);
    writeJsonFile(dataDir() + "/runtimes-state.json", o);
}

static QString runtimePackage(const QString &agent)
{
    static const QHash<QString, QString> pkgs = {
        { "claude-code", "@agentclientprotocol/claude-agent-acp" },
        { "codex", "@agentclientprotocol/codex-acp" },
        { "gemini", "@google/gemini-cli" },
        { "qwen", "@qwen-code/qwen-code" },
        { "copilot", "@github/copilot" }
    };
    return pkgs.value(agent);
}

static QString runtimeEntry(const QString &agent)
{
    static const QHash<QString, QString> entries = {
        { "claude-code", "node_modules/@agentclientprotocol/claude-agent-acp/dist/index.js" },
        { "codex", "node_modules/@agentclientprotocol/codex-acp/dist/index.js" },
        { "gemini", "node_modules/@google/gemini-cli/bundle/gemini.js" },
        { "qwen", "node_modules/@qwen-code/qwen-code/bin/qwen.js" }
    };
    return entries.value(agent);
}

void RuntimesViewModel::buildRuntimes()
{
    QHash<QString, QJsonObject> locked;
    const QJsonDocument lock = readJsonFile(dataDir() + "/runtimes/lock.json");
    for (const QJsonValue &v : lock.object().value("runtimes").toArray()) {
        const QJsonObject o = v.toObject();
        locked.insert(o.value("agent").toString(), o);
    }
    const QStringList agents = { "claude-code", "gemini", "codex", "opencode", "qwen", "copilot" };
    static const QHash<QString, QString> cmds = {
        { "claude-code", "claude" }, { "gemini", "gemini" }, { "codex", "codex" },
        { "opencode", "opencode" }, { "qwen", "qwen" }, { "copilot", "copilot" }
    };
    m_runtimes.clear();
    for (const QString &agent : agents) {
        QVariantMap m;
        const QJsonObject lo = locked.value(agent);
        const QString lockedVersion = lo.value("version").toString();
        const QString entry = lo.value("entry").toString();
        bool installed = false;
        QString version;
        if (!lockedVersion.isEmpty() && !entry.isEmpty()
            && QFileInfo::exists(QStringLiteral("%1/runtimes/%2/%3/%4").arg(dataDir(), agent, lockedVersion, entry))) {
            installed = true;
            version = lockedVersion;
        } else if (!QStandardPaths::findExecutable(cmds.value(agent)).isEmpty()) {
            installed = true;
            version = QStringLiteral("sistema");
        }
        const QString pkg = lo.value("package").toString().isEmpty() ? runtimePackage(agent) : lo.value("package").toString();
        const QString latest = m_latest.value(agent, lockedVersion);
        m.insert("agent", agent);
        m.insert("package", pkg.isEmpty() ? QStringLiteral("(comando do sistema)") : pkg);
        m.insert("installed", installed);
        m.insert("version", version);
        m.insert("latest", latest);
        m.insert("updateAvailable", installed && !lockedVersion.isEmpty() && !latest.isEmpty() && latest != lockedVersion);
        m.insert("busy", m_jobs.contains(agent));
        m.insert("error", m_errors.value(agent));
        m_runtimes << m;
    }
}

void RuntimesViewModel::detectLocal()
{
    if (m_detecting)
        return;
    m_detecting = true;
    emit changed();
    QTimer::singleShot(50, this, [this]() {
        m_localServers.clear();
        struct Srv { const char *name; const char *kind; quint16 port; };
        static const Srv servers[] = { { "Ollama", "ollama", 11434 }, { "LM Studio", "lmstudio", 1234 } };
        for (const Srv &s : servers) {
            QTcpSocket sock;
            sock.connectToHost("127.0.0.1", s.port);
            const bool up = sock.waitForConnected(80);
            sock.abort();
            QVariantMap m;
            m.insert("name", s.name);
            m.insert("kind", s.kind);
            m.insert("reachable", up);
            m.insert("models", QVariantList());
            m_localServers << m;
        }
        m_localAgents = QVariantList{ "opencode" };
        m_detecting = false;
        emit changed();
    });
}

void RuntimesViewModel::setManagedFirst(bool v)
{
    if (m_managedFirst == v) return;
    m_managedFirst = v;
    save();
    emit changed();
}

void RuntimesViewModel::setAutoUpdate(bool v)
{
    if (m_autoUpdate == v) return;
    m_autoUpdate = v;
    save();
    emit changed();
}

void RuntimesViewModel::install(const QString &agent)
{
    update(agent);
}

void RuntimesViewModel::update(const QString &agent)
{
    if (m_jobs.contains(agent))
        return;
    const QString pkg = runtimePackage(agent);
    const QString entry = runtimeEntry(agent);
    if (pkg.isEmpty() || entry.isEmpty()) {
        const QString msg = QStringLiteral("Instalação gerenciada não disponível para %1.").arg(agent);
        emit finished(agent, false, msg);
        emit failed(msg);
        return;
    }
    m_errors.remove(agent);
    // Fetch the latest version from the npm registry (short timeout), then install into
    // <data>/runtimes/<agent>/<version> with the embedded npm.
    QString version = m_latest.value(agent);
    if (version.isEmpty()) {
        QNetworkAccessManager nam;
        QNetworkRequest req(QUrl(QStringLiteral("https://registry.npmjs.org/%1/latest").arg(pkg)));
        req.setHeader(QNetworkRequest::UserAgentHeader, "zabot/0.6.4");
        QNetworkReply *reply = nam.get(req);
        QEventLoop loop;
        QTimer::singleShot(10000, &loop, &QEventLoop::quit);
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();
        if (reply->isFinished() && reply->error() == QNetworkReply::NoError) {
            const QJsonDocument d = QJsonDocument::fromJson(reply->readAll());
            version = d.object().value("version").toString();
        }
        reply->deleteLater();
    }
    if (version.isEmpty()) {
        const QString msg = QStringLiteral("Não foi possível consultar o registro npm para %1.").arg(pkg);
        m_errors.insert(agent, msg);
        buildRuntimes();
        emit changed();
        emit finished(agent, false, msg);
        emit failed(msg);
        return;
    }
    const QString dir = QStringLiteral("%1/runtimes/%2/%3").arg(dataDir(), agent, version);
    QDir().mkpath(dir);
    const QString npm = QFileInfo::exists(QStringLiteral("/opt/zabot/node/bin/npm"))
            ? QStringLiteral("/opt/zabot/node/bin/npm") : QStandardPaths::findExecutable("npm");
    if (npm.isEmpty()) {
        const QString msg = QStringLiteral("npm não encontrado.");
        m_errors.insert(agent, msg);
        buildRuntimes();
        emit changed();
        emit finished(agent, false, msg);
        emit failed(msg);
        return;
    }
    QProcess *proc = new QProcess(this);
    m_jobs.insert(agent, proc);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("PATH", QStringLiteral("/opt/zabot/node/bin:") + env.value("PATH"));
    proc->setProcessEnvironment(env);
    proc->setWorkingDirectory(dir);
    // npm install --prefix <dir> --no-save <pkg>@<version>
    proc->setProgram(npm);
    proc->setArguments({ "install", "--prefix", dir, "--no-save", "--no-audit", "--no-fund",
                         QStringLiteral("%1@%2").arg(pkg, version) });
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, agent, proc, dir, version, pkg, entry](int code, QProcess::ExitStatus) {
        m_jobs.remove(agent);
        proc->deleteLater();
        if (code != 0) {
            const QString msg = QStringLiteral("Falha ao instalar %1 (código %2).").arg(pkg).arg(code);
            m_errors.insert(agent, msg);
            buildRuntimes();
            emit changed();
            emit finished(agent, false, msg);
            emit failed(msg);
            return;
        }
        if (!QFileInfo::exists(dir + "/" + entry)) {
            // Try to locate the package entry anyway.
            const QString msg = QStringLiteral("Pacote instalado, mas o executável não foi encontrado.");
            m_errors.insert(agent, msg);
            buildRuntimes();
            emit changed();
            emit finished(agent, false, msg);
            emit failed(msg);
            return;
        }
        // Update lock.json.
        QJsonObject lock = readJsonFile(dataDir() + "/runtimes/lock.json").object();
        QJsonArray arr = lock.value("runtimes").toArray();
        QJsonObject item;
        for (int i = 0; i < arr.size(); ++i) {
            const QJsonObject o = arr.at(i).toObject();
            if (o.value("agent").toString() == agent) {
                item = o;
                arr.removeAt(i);
                break;
            }
        }
        item.insert("agent", agent);
        item.insert("entry", entry);
        item.insert("package", pkg);
        item.insert("version", version);
        item.insert("installed_at_ms", double(nowMs()));
        arr.append(item);
        lock.insert("format", 1);
        lock.insert("runtimes", arr);
        writeJsonFile(dataDir() + "/runtimes/lock.json", lock);
        m_latest.remove(agent);
        buildRuntimes();
        emit changed();
        emit finished(agent, true, QStringLiteral("%1 %2 instalado.").arg(pkg, version));
    });
    connect(proc, &QProcess::errorOccurred, this, [this, agent](QProcess::ProcessError) {
        if (m_jobs.contains(agent)) {
            QProcess *p = m_jobs.take(agent);
            p->deleteLater();
            const QString msg = QStringLiteral("Falha ao iniciar o npm.");
            m_errors.insert(agent, msg);
            buildRuntimes();
            emit changed();
            emit finished(agent, false, msg);
            emit failed(msg);
        }
    });
    buildRuntimes();
    emit changed();
}

void RuntimesViewModel::cancel(const QString &agent)
{
    if (QProcess *p = m_jobs.take(agent)) {
        p->kill();
        p->deleteLater();
        m_errors.insert(agent, QStringLiteral("Instalação cancelada."));
        buildRuntimes();
        emit changed();
    }
}

void RuntimesViewModel::checkNow()
{
    QNetworkAccessManager nam;
    QHash<QString, QNetworkReply *> replies;
    for (const QString &agent : { "claude-code", "codex", "gemini", "qwen", "copilot" }) {
        const QString pkg = runtimePackage(agent);
        if (pkg.isEmpty())
            continue;
        QNetworkRequest req(QUrl(QStringLiteral("https://registry.npmjs.org/%1/latest").arg(pkg)));
        req.setHeader(QNetworkRequest::UserAgentHeader, "zabot/0.6.4");
        replies.insert(agent, nam.get(req));
    }
    QEventLoop loop;
    QTimer::singleShot(8000, &loop, &QEventLoop::quit);
    int pending = replies.size();
    for (auto it = replies.begin(); it != replies.end(); ++it) {
        QObject::connect(it.value(), &QNetworkReply::finished, &loop, [&]() {
            if (--pending <= 0)
                loop.quit();
        });
    }
    if (pending > 0)
        loop.exec();
    for (auto it = replies.begin(); it != replies.end(); ++it) {
        QNetworkReply *r = it.value();
        if (r->isFinished() && r->error() == QNetworkReply::NoError) {
            const QString v = QJsonDocument::fromJson(r->readAll()).object().value("version").toString();
            if (!v.isEmpty())
                m_latest.insert(it.key(), v);
        }
        r->deleteLater();
    }
    buildRuntimes();
    emit changed();
}

void RuntimesViewModel::remove(const QString &agent)
{
    QJsonObject lock = readJsonFile(dataDir() + "/runtimes/lock.json").object();
    QJsonArray arr = lock.value("runtimes").toArray();
    for (int i = 0; i < arr.size(); ++i) {
        const QJsonObject o = arr.at(i).toObject();
        if (o.value("agent").toString() == agent) {
            const QString dir = QStringLiteral("%1/runtimes/%2/%3").arg(dataDir(), agent, o.value("version").toString());
            QDir(dir).removeRecursively();
            arr.removeAt(i);
            break;
        }
    }
    lock.insert("runtimes", arr);
    writeJsonFile(dataDir() + "/runtimes/lock.json", lock);
    buildRuntimes();
    emit changed();
}

QString RuntimesViewModel::localEnvironment(const QString &agent, const QString &kind, const QVariantMap &model) const
{
    Q_UNUSED(agent);
    const quint16 port = kind == QLatin1String("ollama") ? 11434 : 1234;
    const QString id = model.value("id").toString();
    return QStringLiteral("OPENAI_BASE_URL=http://127.0.0.1:%1/v1 OPENAI_MODEL=%2").arg(port).arg(id);
}

// ===========================================================================
// KnowledgeViewModel
// ===========================================================================
KnowledgeViewModel::KnowledgeViewModel(QObject *parent)
    : QObject(parent), m_path(dataDir() + "/knowledge.json")
{
    load();
}

void KnowledgeViewModel::load()
{
    const QJsonDocument doc = readJsonFile(m_path);
    m_data = doc.isObject() ? doc.object() : QJsonObject();
    if (!m_data.contains("skills")) m_data.insert("skills", QJsonArray());
    if (!m_data.contains("instructions")) m_data.insert("instructions", QJsonObject());
    if (!m_data.contains("notes")) m_data.insert("notes", QJsonObject());
}

void KnowledgeViewModel::save() { writeJsonFile(m_path, m_data); }

QVariantList KnowledgeViewModel::skills() const
{
    return m_data.value("skills").toArray().toVariantList();
}

QString KnowledgeViewModel::instructions(const QString &botId) const
{
    return m_data.value("instructions").toObject().value(botId).toString();
}

void KnowledgeViewModel::saveInstructions(const QString &botId, const QString &text)
{
    QJsonObject ins = m_data.value("instructions").toObject();
    if (text.trimmed().isEmpty())
        ins.remove(botId);
    else
        ins.insert(botId, text);
    m_data.insert("instructions", ins);
    save();
    ++m_revision;
    emit saved(QStringLiteral("instructions"));
    emit revisionChanged();
    emit changed();
}

QVariantList KnowledgeViewModel::notes(const QString &botId) const
{
    QVariantList out;
    for (const QJsonValue &v : m_data.value("notes").toObject().value(botId).toArray()) {
        const QJsonObject o = v.toObject();
        QVariantMap m;
        m.insert("key", o.value("key").toString());
        m.insert("text", o.value("text").toString());
        m.insert("time", relativeWhen(qint64(o.value("atMs").toDouble())));
        m.insert("byBot", o.value("byBot").toBool(false));
        out << m;
    }
    return out;
}

void KnowledgeViewModel::addNote(const QString &botId, const QString &text)
{
    if (text.trimmed().isEmpty())
        return;
    QJsonObject notes = m_data.value("notes").toObject();
    QJsonArray arr = notes.value(botId).toArray();
    QJsonObject n;
    n.insert("key", "note_" + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8));
    n.insert("text", text.trimmed());
    n.insert("atMs", double(nowMs()));
    arr.append(n);
    notes.insert(botId, arr);
    m_data.insert("notes", notes);
    save();
    ++m_revision;
    emit revisionChanged();
    emit changed();
}

void KnowledgeViewModel::removeNote(const QString &botId, const QString &key)
{
    QJsonObject notes = m_data.value("notes").toObject();
    QJsonArray arr = notes.value(botId).toArray();
    for (int i = 0; i < arr.size(); ++i) {
        if (arr.at(i).toObject().value("key").toString() == key) {
            arr.removeAt(i);
            break;
        }
    }
    notes.insert(botId, arr);
    m_data.insert("notes", notes);
    save();
    ++m_revision;
    emit revisionChanged();
    emit changed();
}

void KnowledgeViewModel::removeSkill(const QString &skillId)
{
    QJsonArray arr = m_data.value("skills").toArray();
    for (int i = 0; i < arr.size(); ++i) {
        if (arr.at(i).toObject().value("id").toString() == skillId) {
            arr.removeAt(i);
            break;
        }
    }
    m_data.insert("skills", arr);
    save();
    ++m_revision;
    emit changed();
    emit revisionChanged();
}

void KnowledgeViewModel::saveSkill(const QVariantMap &skill)
{
    if (skill.value("name").toString().trimmed().isEmpty()) {
        emit failed(QStringLiteral("Dê um nome à habilidade."), QStringLiteral("skill"));
        return;
    }
    QJsonObject o = QJsonObject::fromVariantMap(skill);
    QString id = o.value("id").toString();
    if (id.isEmpty()) {
        id = o.value("name").toString().toLower();
        id.replace(QRegularExpression(QStringLiteral("[^a-z0-9]+")), "-");
        while (id.startsWith('-')) id.remove(0, 1);
        while (id.endsWith('-')) id.chop(1);
        if (id.isEmpty()) id = "skill_" + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
        o.insert("id", id);
    }
    QJsonArray arr = m_data.value("skills").toArray();
    bool replaced = false;
    for (int i = 0; i < arr.size(); ++i) {
        if (arr.at(i).toObject().value("id").toString() == id) {
            arr[i] = o;
            replaced = true;
            break;
        }
    }
    if (!replaced)
        arr.append(o);
    m_data.insert("skills", arr);
    save();
    ++m_revision;
    emit skillSaved(id);
    emit saved(QStringLiteral("skill"));
    emit changed();
    emit revisionChanged();
}

void KnowledgeViewModel::installFromCatalog(const QVariantMap &skill)
{
    if (hasSkill(skill.value("id").toString()))
        return;
    QJsonArray arr = m_data.value("skills").toArray();
    arr.append(QJsonObject::fromVariantMap(skill));
    m_data.insert("skills", arr);
    save();
    ++m_revision;
    emit changed();
    emit revisionChanged();
}

bool KnowledgeViewModel::hasSkill(const QString &id) const
{
    for (const QJsonValue &v : m_data.value("skills").toArray())
        if (v.toObject().value("id").toString() == id)
            return true;
    return false;
}

// ===========================================================================
// StoreViewModel
// ===========================================================================
StoreViewModel::StoreViewModel(KnowledgeViewModel *knowledge, QObject *parent)
    : QObject(parent), m_knowledge(knowledge)
{
    load();
}

void StoreViewModel::load()
{
    const QJsonDocument doc = QJsonDocument::fromJson(readResource(":/assets/store/catalog.json"));
    if (doc.isObject()) {
        m_agents = doc.object().value("agents").toArray().toVariantList();
        m_catalogSkills = doc.object().value("skills").toArray().toVariantList();
        for (QVariant &v : m_agents) {
            QVariantMap m = v.toMap();
            m.insert("icon", m.value("icon", "flabot"));
            v = m;
        }
    }
}

QVariantList StoreViewModel::skills() const
{
    QVariantList out;
    for (const QVariant &v : m_catalogSkills) {
        QVariantMap m = v.toMap();
        m.insert("installed", m_knowledge && m_knowledge->hasSkill(m.value("id").toString()));
        out << m;
    }
    return out;
}

void StoreViewModel::prepareAgent(const QString &id)
{
    for (const QVariant &v : m_agents) {
        const QVariantMap a = v.toMap();
        if (a.value("id").toString() != id)
            continue;
        QVariantMap form;
        form.insert("name", a.value("name"));
        form.insert("instruction", a.value("instruction"));
        form.insert("icon", a.value("icon", "flabot"));
        form.insert("agent", QString());
        form.insert("model", QString());
        form.insert("effort", QString());
        form.insert("color", QString());
        form.insert("timezone", QString());
        form.insert("skills", a.value("skills", QVariantList()));
        emit agentReady(form);
        return;
    }
    emit failed(QStringLiteral("Modelo de agente não encontrado."));
    emit changed();
}

void StoreViewModel::installSkill(const QString &id)
{
    for (const QVariant &v : m_catalogSkills) {
        const QVariantMap s = v.toMap();
        if (s.value("id").toString() != id)
            continue;
        if (m_knowledge)
            m_knowledge->installFromCatalog(s);
        emit installed(id);
        emit changed();
        return;
    }
    emit failed(QStringLiteral("Habilidade não encontrada."));
    emit changed();
}

// ===========================================================================
// Search
// ===========================================================================
QVariant SearchResultsModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return {};
    const QVariantMap &r = m_rows.at(index.row());
    switch (role) {
    case BotRole: return r.value("bot");
    case BotNameRole: return r.value("botName");
    case TopicRole: return r.value("topic");
    case TopicTitleRole: return r.value("topicTitle");
    case MessageIdRole: return r.value("messageId");
    case SnippetRole: return r.value("snippet");
    case WhenRole: return r.value("when");
    default: return {};
    }
}

QHash<int, QByteArray> SearchResultsModel::roleNames() const
{
    return {
        { BotRole, "bot" }, { BotNameRole, "botName" }, { TopicRole, "topic" },
        { TopicTitleRole, "topicTitle" }, { MessageIdRole, "messageId" },
        { SnippetRole, "snippet" }, { WhenRole, "when" }
    };
}

QVariantMap SearchResultsModel::get(int row) const
{
    return (row >= 0 && row < m_rows.size()) ? m_rows.at(row) : QVariantMap();
}

void SearchResultsModel::setRows(const QList<QVariantMap> &rows)
{
    beginResetModel();
    m_rows = rows;
    endResetModel();
    emit countChanged();
}

SearchViewModel::SearchViewModel(BotsViewModel *bots, QObject *parent)
    : QObject(parent), m_bots(bots)
{
    m_results = new SearchResultsModel(this);
}

void SearchViewModel::search(const QString &query)
{
    const QString needle = query.trimmed();
    if (needle.isEmpty()) {
        clear();
        return;
    }
    m_searching = true;
    m_truncated = false;
    emit changed();

    QList<QVariantMap> rows;
    const QString path = dbPath();
    if (QFileInfo::exists(path)) {
        const QString conn = QStringLiteral("zabot-search");
        {
            QSqlDatabase db = QSqlDatabase::contains(conn) ? QSqlDatabase::database(conn) : QSqlDatabase::addDatabase("QSQLITE", conn);
            db.setDatabaseName(path);
            db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=200");
            if (db.isOpen() || db.open()) {
                QSqlQuery q(db);
                q.prepare("SELECT c.message_id, c.topic_id, c.role, c.text, c.at_ms, t.title, t.bot_id "
                          "FROM bt_chat c JOIN bt_topics t ON t.topic_id = c.topic_id "
                          "WHERE c.role IN ('owner','bot') AND c.text LIKE ? ORDER BY c.at_ms DESC LIMIT 101");
                q.addBindValue("%" + needle + "%");
                if (q.exec()) {
                    while (q.next()) {
                        if (rows.size() >= 100) {
                            m_truncated = true;
                            break;
                        }
                        const QString botId = q.value(6).toString();
                        const QString text = q.value(3).toString();
                        const int at = text.toLower().indexOf(needle.toLower());
                        QString snippet = text.simplified();
                        if (at >= 0) {
                            const int from = qMax(0, text.toLower().indexOf(needle.toLower()) - 30);
                            snippet = text.mid(from, needle.size() + 140).simplified();
                            if (from > 0) snippet.prepend("…");
                            if (from + needle.size() + 140 < text.size()) snippet.append("…");
                        }
                        if (snippet.size() > 200)
                            snippet = snippet.left(200) + "…";
                        QVariantMap m;
                        m.insert("bot", botId);
                        m.insert("botName", m_bots ? m_bots->bot(botId).value("name", botId) : botId);
                        m.insert("topic", q.value(1).toString());
                        m.insert("topicTitle", q.value(5).toString());
                        m.insert("messageId", q.value(0).toString());
                        m.insert("id", q.value(0).toString());
                        m.insert("snippet", snippet);
                        m.insert("when", relativeWhen(q.value(4).toLongLong()));
                        rows << m;
                    }
                }
            }
        }
        QSqlDatabase::removeDatabase(conn);
    }
    // Local overlay messages (sent/received in this build).
    const QJsonDocument localDoc = readJsonFile(dataDir() + "/local-chat.json");
    if (localDoc.isObject() && rows.size() < 100) {
        const QJsonObject local = localDoc.object();
        const QJsonObject msgsByTopic = local.value("messages").toObject();
        const QJsonObject topicsByBot = local.value("topics").toObject();
        QHash<QString, QPair<QString, QString>> topicInfo; // topicId -> {botId, title}
        for (auto it = topicsByBot.begin(); it != topicsByBot.end(); ++it) {
            for (const QJsonValue &tv : it.value().toArray()) {
                const QJsonObject to = tv.toObject();
                topicInfo.insert(to.value("id").toString(), { it.key(), to.value("title").toString() });
            }
        }
        QList<QVariantMap> localHits;
        for (auto it = msgsByTopic.begin(); it != msgsByTopic.end(); ++it) {
            const QString tid = it.key();
            if (!topicInfo.contains(tid))
                continue;
            const QString botId = topicInfo.value(tid).first;
            const QString topicTitle = topicInfo.value(tid).second;
            for (const QJsonValue &mv : it.value().toArray()) {
                const QJsonObject mo = mv.toObject();
                const QString kind = mo.value("kind").toString();
                if (kind != QLatin1String("owner") && kind != QLatin1String("bot"))
                    continue;
                const QString text = mo.value("text").toString();
                const int at = text.toLower().indexOf(needle.toLower());
                if (at < 0)
                    continue;
                const int from = qMax(0, at - 30);
                QString snippet = text.mid(from, needle.size() + 140).simplified();
                if (from > 0) snippet.prepend("…");
                if (from + needle.size() + 140 < text.size()) snippet.append("…");
                if (snippet.size() > 200) snippet = snippet.left(200) + "…";
                QVariantMap m;
                m.insert("bot", botId);
                m.insert("botName", m_bots ? m_bots->bot(botId).value("name", botId) : botId);
                m.insert("topic", tid);
                m.insert("topicTitle", topicTitle);
                m.insert("messageId", mo.value("messageId").toString());
                m.insert("id", mo.value("messageId").toString());
                m.insert("snippet", snippet);
                m.insert("when", relativeWhen(qint64(mo.value("atMs").toDouble())));
                m.insert("_ms", mo.value("atMs").toDouble());
                localHits << m;
            }
        }
        std::sort(localHits.begin(), localHits.end(), [](const QVariantMap &a, const QVariantMap &b) {
            return a.value("_ms").toDouble() > b.value("_ms").toDouble();
        });
        for (const QVariantMap &m : localHits) {
            if (rows.size() >= 100) { m_truncated = true; break; }
            QVariantMap clean = m;
            clean.remove("_ms");
            rows << clean;
        }
    }
    m_results->setRows(rows);
    m_searching = false;
    emit changed();
}

void SearchViewModel::clear()
{
    m_results->setRows({});
    m_truncated = false;
    m_searching = false;
    emit changed();
}

// ===========================================================================
// Activity
// ===========================================================================
QVariant ActivityItemsModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return {};
    const QVariantMap &r = m_rows.at(index.row());
    switch (role) {
    case KindRole: return r.value("kind");
    case BotRole: return r.value("bot");
    case BotNameRole: return r.value("botName");
    case BotColorRole: return r.value("botColor");
    case BotIconRole: return r.value("botIcon");
    case TopicRole: return r.value("topic");
    case TitleRole: return r.value("title");
    case ActivityRole: return r.value("activity");
    case WaitingRole: return r.value("waiting");
    case SinceRole: return r.value("since");
    case ToolRole: return r.value("tool");
    case RunRole: return r.value("run");
    default: return {};
    }
}

QHash<int, QByteArray> ActivityItemsModel::roleNames() const
{
    return {
        { KindRole, "kind" }, { BotRole, "bot" }, { BotNameRole, "botName" },
        { BotColorRole, "botColor" }, { BotIconRole, "botIcon" }, { TopicRole, "topic" },
        { TitleRole, "title" }, { ActivityRole, "activity" }, { WaitingRole, "waiting" },
        { SinceRole, "since" }, { ToolRole, "tool" }, { RunRole, "run" }
    };
}

void ActivityItemsModel::setRows(const QList<QVariantMap> &rows)
{
    beginResetModel();
    m_rows = rows;
    endResetModel();
    emit countChanged();
}

ActivityViewModel::ActivityViewModel(QObject *parent) : QObject(parent)
{
    m_items = new ActivityItemsModel(this);
}
void ActivityViewModel::refresh()
{
    QList<QVariantMap> rows;
    m_working = 0;
    m_waiting = 0;
    if (m_chat && m_chat->busy() && !m_chat->botId().isEmpty()) {
        const QVariantMap bot = m_bots ? m_bots->bot(m_chat->botId()) : QVariantMap();
        QVariantMap r;
        r.insert("kind", "topic");
        r.insert("bot", m_chat->botId());
        r.insert("botName", bot.value("name", m_chat->botId()));
        r.insert("botColor", bot.value("color").toString());
        r.insert("botIcon", bot.value("icon", QStringLiteral("flabot")));
        r.insert("topic", m_chat->topicId());
        r.insert("title", bot.value("name", m_chat->botId()).toString());
        r.insert("activity", m_chat->activity());
        const bool waiting = m_chat->cardOpen() || m_chat->activity() == QLatin1String("awaiting_approval");
        r.insert("waiting", waiting);
        r.insert("since", m_chat->turnStarted());
        r.insert("tool", m_chat->currentTool());
        r.insert("run", QString());
        rows << r;
        if (waiting) ++m_waiting; else ++m_working;
    }
    m_items->setRows(rows);
    emit changed();
}

void ActivityViewModel::stopTopic(const QString &topic)
{
    if (m_chat && m_chat->topicId() == topic)
        m_chat->stop();
}

void ActivityViewModel::stopRoutine(const QString &run) { Q_UNUSED(run); }

ChannelViewModel::ChannelViewModel(const QString &platform, const QString &name, QObject *parent)
    : QObject(parent), m_platform(platform), m_name(name)
{
}

QVariantMap ChannelViewModel::linkStatus() const
{
    QVariantMap m;
    m.insert("active", false);
    m.insert("error", QString());
    m.insert("code", QString());
    m.insert("matrix", QVariantList());
    m.insert("linked", false);
    return m;
}

void ChannelViewModel::copy(const QString &text)
{
    if (auto *cb = QGuiApplication::clipboard())
        cb->setText(text);
}

// ===========================================================================
// ConsolesViewModel (real PTY terminals)
// ===========================================================================
ConsolesViewModel::ConsolesViewModel(QObject *parent) : QObject(parent) {}

ConsolesViewModel::~ConsolesViewModel()
{
    const QStringList ids = m_terms.keys();
    for (const QString &id : ids)
        close(id);
}

QVariantList ConsolesViewModel::list(const QString &botId) const
{
    QVariantList out;
    for (const QString &id : m_order) {
        const Term *t = m_terms.value(id);
        if (!t)
            continue;
        if (!botId.isEmpty() && t->botId != botId)
            continue;
        QVariantMap m;
        m.insert("id", t->id);
        m.insert("title", t->title);
        m.insert("exited", t->exited);
        m.insert("exitCode", t->exitCode);
        out << m;
    }
    return out;
}

QString ConsolesViewModel::open(const QString &botId, const QString &path, int columns, int lines)
{
    if (botId.isEmpty()) {
        emit failed(botId, QStringLiteral("Agente inválido."));
        return QString();
    }
    QString cwd = path;
    if (cwd.isEmpty())
        cwd = dataDir();
    QDir().mkpath(cwd);

    struct winsize ws{};
    ws.ws_col = quint16(qBound(20, columns > 0 ? columns : 80, 400));
    ws.ws_row = quint16(qBound(5, lines > 0 ? lines : 24, 200));

    int master = -1;
    const pid_t pid = forkpty(&master, nullptr, nullptr, &ws);
    if (pid < 0) {
        emit failed(botId, QStringLiteral("Não foi possível abrir o terminal (forkpty)."));
        return QString();
    }
    if (pid == 0) {
        // Child: shell in the bot workdir.
        if (chdir(cwd.toLocal8Bit().constData()) != 0) { /* keep cwd */ }
        QByteArray shell = qgetenv("SHELL");
        if (shell.isEmpty()) shell = "/bin/bash";
        setenv("TERM", "xterm-256color", 1);
        setenv("COLORTERM", "truecolor", 1);
        const QByteArray name = QFileInfo(QString::fromLocal8Bit(shell)).fileName().toLocal8Bit();
        execl(shell.constData(), name.constData(), nullptr);
        _exit(127);
    }
    ::fcntl(master, F_SETFL, ::fcntl(master, F_GETFL) | O_NONBLOCK);

    Term *t = new Term;
    t->id = QStringLiteral("term_%1").arg(++m_counter);
    t->botId = botId;
    t->title = QStringLiteral("Terminal %1").arg(m_counter);
    t->path = cwd;
    t->pid = pid;
    t->fd = master;
    t->notifier = new QSocketNotifier(master, QSocketNotifier::Read, this);
    const QString id = t->id;
    connect(t->notifier, &QSocketNotifier::activated, this, [this, id]() {
        Term *term = m_terms.value(id);
        if (!term)
            return;
        char buf[8192];
        for (;;) {
            const ssize_t n = ::read(term->fd, buf, sizeof(buf));
            if (n > 0) {
                term->output.append(buf, int(n));
                if (term->output.size() > 512 * 1024)
                    term->output.remove(0, term->output.size() - 256 * 1024);
                emit dataChanged(id);
            } else if (n == 0) {
                term->notifier->setEnabled(false);
                pollExit(term);
                break;
            } else {
                if (errno == EAGAIN || errno == EWOULDBLOCK)
                    break;
                term->notifier->setEnabled(false);
                pollExit(term);
                break;
            }
        }
    });
    m_terms.insert(t->id, t);
    m_order.append(t->id);
    emit listChanged();
    const QString openedId = t->id;
    QTimer::singleShot(0, this, [this, botId, openedId]() { emit opened(botId, openedId); });
    return t->id;
}

void ConsolesViewModel::pollExit(Term *t)
{
    if (!t || t->exited)
        return;
    int status = 0;
    const pid_t r = waitpid(pid_t(t->pid), &status, WNOHANG);
    if (r == 0)
        return;
    t->exited = true;
    if (WIFEXITED(status))
        t->exitCode = WEXITSTATUS(status);
    else if (WIFSIGNALED(status))
        t->exitCode = 128 + WTERMSIG(status);
    emit listChanged();
}

void ConsolesViewModel::sendText(const QString &id, const QString &data)
{
    Term *t = m_terms.value(id);
    if (!t || t->fd < 0 || t->exited)
        return;
    const QByteArray bytes = data.toUtf8();
    const ssize_t w = ::write(t->fd, bytes.constData(), size_t(bytes.size()));
    Q_UNUSED(w);
}

QString ConsolesViewModel::text(const QString &id) const
{
    const Term *t = m_terms.value(id);
    if (!t)
        return QString();
    return QString::fromUtf8(t->output);
}

void ConsolesViewModel::close(const QString &id)
{
    Term *t = m_terms.take(id);
    if (!t)
        return;
    m_order.removeAll(id);
    if (t->notifier) {
        t->notifier->setEnabled(false);
        t->notifier->deleteLater();
    }
    if (!t->exited && t->pid > 0) {
        ::kill(pid_t(t->pid), SIGHUP);
        int status = 0;
        bool reaped = false;
        for (int i = 0; i < 10; ++i) {
            if (waitpid(pid_t(t->pid), &status, WNOHANG) > 0) { reaped = true; break; }
            usleep(10000);
        }
        if (!reaped) {
            ::kill(pid_t(t->pid), SIGKILL);
            waitpid(pid_t(t->pid), &status, 0);
        }
    }
    if (t->fd >= 0)
        ::close(t->fd);
    delete t;
    emit closed(id);
    emit listChanged();
}

} // namespace zabot
