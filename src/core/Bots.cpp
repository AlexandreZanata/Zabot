#include "Bots.h"
#include "Util.h"
#include "AcpClient.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTimer>
#include <QProcessEnvironment>
#include <QTimeZone>
#include <algorithm>

namespace zabot {

BotsViewModel::BotsViewModel(QObject *parent)
    : QAbstractListModel(parent), m_statePath(dataDir() + "/providers-state.json")
{
    buildCatalog();
    loadAgentCatalog();
    loadProvidersState();
    loadBots();
    refreshPreviewFromDb();
    rebuildRows();
    reloadAgents();
}

void BotsViewModel::buildCatalog()
{
    auto add = [this](const QString &id, const QString &name, const QString &desc, const QString &cmd,
                      const QString &pkg, const QString &logo, const QString &logoColor,
                      const QStringList &models, const QString &defModel, const QStringList &efforts,
                      const QString &defEffort, const QString &envVar = QString(), const QString &docs = QString()) {
        Provider p;
        p.id = id; p.name = name; p.description = desc; p.command = cmd; p.pkg = pkg;
        p.logo = logo; p.logoColor = logoColor; p.models = models; p.defaultModel = defModel;
        p.efforts = efforts; p.defaultEffort = defEffort; p.envVar = envVar; p.docsUrl = docs;
        m_catalog.append(p);
    };

    add("claude-code", "Claude Code", "Agente de código da Anthropic.", "claude",
        "@anthropic-ai/claude-code", "claude", "#d97757",
        { "sonnet", "opus", "haiku" }, "sonnet",
        { "low", "medium", "high", "xhigh", "max" }, "high",
        "ANTHROPIC_API_KEY", "https://docs.anthropic.com/claude-code");
    add("codex", "Codex", "Agente de código da OpenAI.", "codex",
        "@openai/codex", "openai", "",
        { "gpt-5-codex", "gpt-5", "o4-mini" }, "gpt-5-codex",
        { "low", "medium", "high" }, "medium",
        "OPENAI_API_KEY", "https://developers.openai.com/codex");
    add("gemini", "Gemini CLI", "Agente do Google Gemini.", "gemini",
        "@google/gemini-cli", "gemini", "#4d8df7",
        { "gemini-2.5-pro", "gemini-2.5-flash" }, "gemini-2.5-pro",
        { "low", "medium", "high" }, "medium",
        "GEMINI_API_KEY", "https://github.com/google-gemini/gemini-cli");
    add("opencode", "OpenCode", "Agente de código open source.", "opencode",
        "opencode-ai", "opencode", "",
        { "opencode-go/muse-ember-1.1-free", "opencode-go/default" }, "opencode-go/muse-ember-1.1-free",
        { "low", "medium", "high" }, "medium",
        "OPENCODE_API_KEY", "https://opencode.ai/docs");
    add("cursor", "Cursor Agent", "Agente do Cursor.", "cursor-agent",
        "", "cursor", "",
        { "auto", "sonnet", "gpt-5" }, "auto",
        {}, "",
        "CURSOR_API_KEY", "https://cursor.com/install");
    add("copilot", "GitHub Copilot", "Agente do GitHub Copilot.", "copilot",
        "@github/copilot", "copilot", "",
        { "default" }, "default", {}, "",
        "COPILOT_GITHUB_TOKEN", "https://github.com/features/copilot");
    add("cline", "Cline", "Agente Cline.", "cline",
        "", "cline", "",
        { "default" }, "default", {}, "",
        "CLINE_API_KEY", "");
    add("qwen", "Qwen Code", "Agente Qwen Code.", "qwen",
        "@qwen-code/qwen-code", "agent", "",
        { "qwen3-coder-plus", "qwen3-coder" }, "qwen3-coder-plus",
        {}, "", "DASHSCOPE_API_KEY", "");
    add("grok", "Grok", "Agente Grok da xAI.", "grok",
        "", "grok", "",
        { "grok-code-fast-1" }, "grok-code-fast-1", {}, "",
        "XAI_API_KEY", "https://x.ai/cli");
    add("kimi", "Kimi", "Agente Kimi da Moonshot.", "kimi",
        "", "kimi", "",
        { "kimi-k2" }, "kimi-k2", {}, "",
        "MOONSHOT_API_KEY", "");
    add("devin", "Devin", "Agente Devin da Cognition.", "devin",
        "", "devin", "",
        { "devin" }, "devin", {}, "",
        "DEVIN_API_KEY", "https://docs.devin.ai");
    add("mistral", "Mistral Vibe", "Agente Mistral Vibe.", "vibe-acp",
        "", "mistral", "",
        { "devstral" }, "devstral", {}, "",
        "MISTRAL_API_KEY", "");
    add("hermes", "Hermes", "Agente Hermes.", "hermes",
        "", "hermes", "",
        { "hermes" }, "hermes", {}, "",
        "OPENROUTER_API_KEY", "");
    add("antigravity", "Antigravity", "Agente Antigravity.", "antigravity",
        "", "agent", "",
        { "default" }, "default", {}, "", "", "");
    add("freebuff", "Freebuff", "Agente Freebuff.", "freebuff",
        "", "agent", "",
        { "default" }, "default", {}, "",
        "CODEBUFF_API_KEY", "");
}

void BotsViewModel::loadAgentCatalog()
{
    m_managed.clear();
    m_dbOptions.clear();

    // Managed runtimes (node packages installed under <data>/runtimes).
    const QJsonDocument lock = readJsonFile(dataDir() + "/runtimes/lock.json");
    for (const QJsonValue &v : lock.object().value("runtimes").toArray()) {
        const QJsonObject o = v.toObject();
        RuntimeInfo ri;
        ri.version = o.value("version").toString();
        ri.entry = o.value("entry").toString();
        ri.package = o.value("package").toString();
        const QString path = QStringLiteral("%1/runtimes/%2/%3/%4").arg(dataDir(), o.value("agent").toString(), ri.version, ri.entry);
        ri.valid = !ri.version.isEmpty() && !ri.entry.isEmpty() && QFileInfo::exists(path);
        m_managed.insert(o.value("agent").toString(), ri);
    }

    // Agents, trust and probed options recorded by the original app in zabot.db.
    if (!QFileInfo::exists(dbPath()))
        return;
    const QString conn = QStringLiteral("zabot-agent-catalog");
    {
        QSqlDatabase db = QSqlDatabase::contains(conn) ? QSqlDatabase::database(conn) : QSqlDatabase::addDatabase("QSQLITE", conn);
        db.setDatabaseName(dbPath());
        db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=200");
        if (db.isOpen() || db.open()) {
            QSqlQuery q(db);
            if (q.exec("SELECT agent_id, name, provider, launch_json, trusted, source FROM ag_agents")) {
                while (q.next()) {
                    const QString id = q.value(0).toString();
                    Provider *prov = nullptr;
                    for (Provider &p : m_catalog) {
                        if (p.id == id) { prov = &p; break; }
                    }
                    if (!prov) {
                        Provider p;
                        p.id = id;
                        { QString nm = q.value(1).toString(); p.name = nm.isEmpty() ? id : nm; }
                        p.logo = QStringLiteral("agent");
                        m_catalog.append(p);
                        prov = &m_catalog.last();
                    }
                    const QString name = q.value(1).toString();
                    if (!name.isEmpty())
                        prov->name = name;
                    prov->providerName = q.value(2).toString();
                    prov->trustedDefault = q.value(4).toInt() != 0;
                    { QString srcv = q.value(5).toString(); prov->source = srcv.isEmpty() ? QStringLiteral("builtin") : srcv; }
                    const QJsonDocument ld = QJsonDocument::fromJson(q.value(3).toString().toUtf8());
                    if (ld.isObject()) {
                        prov->launchJson = ld.object();
                        prov->command = prov->launchJson.value("command").toString(prov->command);
                        prov->envVars.clear();
                        for (const QJsonValue &ev : prov->launchJson.value("env_vars").toArray())
                            prov->envVars << ev.toString();
                    }
                }
            }
            QSqlQuery q2(db);
            if (q2.exec("SELECT agent_id, options FROM bt_agent_options")) {
                while (q2.next()) {
                    const QString raw = q2.value(1).toString();
                    QVariantMap parsed;
                    QVariantMap currents;
                    QVariantList groups;
                    for (const QString &g : raw.split(QChar(0x1e), Qt::SkipEmptyParts)) {
                        const QStringList parts = g.split(QChar(0x1f));
                        if (parts.size() < 6)
                            continue;
                        QVariantMap group;
                        group.insert("id", parts.at(0));
                        group.insert("category", parts.at(1));
                        group.insert("name", parts.at(2));
                        group.insert("current", parts.at(3));
                        currents.insert(parts.at(0), parts.at(3));
                        QVariantList items;
                        for (const QString &it : parts.mid(5).join(QChar(0x1f)).split(QChar(0x1d), Qt::SkipEmptyParts)) {
                            const QStringList kv = it.split(QChar(0x1c));
                            const QString head = kv.value(0);
                            const int eq = head.indexOf('=');
                            QVariantMap item;
                            item.insert("value", eq >= 0 ? head.left(eq) : head);
                            item.insert("name", eq >= 0 ? head.mid(eq + 1) : head);
                            item.insert("description", kv.value(1));
                            items << item;
                        }
                        group.insert("items", items);
                        groups << group;
                    }
                    parsed.insert("groups", groups);
                    parsed.insert("currents", currents);
                    m_dbOptions.insert(q2.value(0).toString(), parsed);
                }
            }
        }
    }
    QSqlDatabase::removeDatabase(conn);
}

void BotsViewModel::loadProvidersState()
{
    m_defaultChoice = { { "agent", QString() }, { "model", QString() }, { "effort", QString() } };
    const QJsonDocument doc = readJsonFile(m_statePath);
    if (!doc.isObject())
        return;
    const QJsonObject o = doc.object();
    const QJsonObject tr = o.value("trusted").toObject();
    for (auto it = tr.begin(); it != tr.end(); ++it)
        m_trusted.insert(it.key(), it.value().toBool());
    const QJsonObject dis = o.value("disabled").toObject();
    for (auto it = dis.begin(); it != dis.end(); ++it)
        m_disabled.insert(it.key(), it.value().toBool());
    const QJsonObject hm = o.value("hiddenModels").toObject();
    for (auto it = hm.begin(); it != hm.end(); ++it) {
        QStringList list;
        for (const QJsonValue &v : it.value().toArray())
            list << v.toString();
        m_hiddenModels.insert(it.key(), list);
    }
    m_defaultChoice = o.value("default").toObject().toVariantMap();
    if (m_defaultChoice.isEmpty()) {
        m_defaultChoice.insert("agent", "");
        m_defaultChoice.insert("model", "");
        m_defaultChoice.insert("effort", "");
    }
}

void BotsViewModel::saveProvidersState()
{
    QJsonObject o;
    QJsonObject tr;
    for (auto it = m_trusted.begin(); it != m_trusted.end(); ++it)
        tr.insert(it.key(), it.value());
    o.insert("trusted", tr);
    QJsonObject dis;
    for (auto it = m_disabled.begin(); it != m_disabled.end(); ++it)
        dis.insert(it.key(), it.value());
    o.insert("disabled", dis);
    QJsonObject hm;
    for (auto it = m_hiddenModels.begin(); it != m_hiddenModels.end(); ++it)
        hm.insert(it.key(), QJsonArray::fromStringList(it.value()));
    o.insert("hiddenModels", hm);
    o.insert("default", QJsonObject::fromVariantMap(m_defaultChoice));
    writeJsonFile(m_statePath, o);
}

QString BotsViewModel::detectInstalled(const Provider &p) const
{
    const RuntimeInfo ri = m_managed.value(p.id);
    if (ri.valid) {
        const QString path = QStringLiteral("%1/runtimes/%2/%3/%4").arg(dataDir(), p.id, ri.version, ri.entry);
        if (QFileInfo::exists(path))
            return path;
    }
    QString cmd = p.command;
    if (p.launchJson.contains("command"))
        cmd = p.launchJson.value("command").toString(cmd);
    if (!cmd.isEmpty()) {
        if (cmd == QLatin1String("npx")) {
            // npx-only agents are fetched on demand; treat as installed when npx exists.
            const QString npx = QFileInfo::exists(QStringLiteral("/opt/zabot/node/bin/npx"))
                    ? QStringLiteral("/opt/zabot/node/bin/npx") : QStandardPaths::findExecutable("npx");
            if (!npx.isEmpty())
                return npx;
        }
        const QString exe = QStandardPaths::findExecutable(cmd);
        if (!exe.isEmpty())
            return exe;
    }
    return QString();
}

void BotsViewModel::loadBots()
{
    m_bots.clear();
    QDir dir(botsDir());
    const QStringList files = dir.entryList({ "*.json" }, QDir::Files, QDir::Name);
    for (const QString &fn : files) {
        const QJsonDocument doc = readJsonFile(dir.filePath(fn));
        if (!doc.isObject())
            continue;
        const QJsonObject o = doc.object();
        Bot b;
        b.id = QFileInfo(fn).completeBaseName();
        b.raw = o;
        b.name = o.value("name").toString(b.id);
        b.instruction = o.value("instruction").toString();
        const QJsonObject look = o.value("appearance").toObject();
        b.color = look.value("color").toString(defaultBotColor());
        b.icon = look.value("icon").toString(QStringLiteral("flabot"));
        b.agent = o.value("agent").toString();
        b.model = o.value("model").toString();
        b.effort = o.value("effort").toString();
        b.enabled = o.value("enabled").toBool(true);
        b.pinned = o.value("pinned").toBool(false);
        b.muted = o.value("muted").toBool(false);
        b.hidden = o.value("hidden").toBool(false);
        b.unread = o.value("unread").toBool(false);
        b.preview = o.value("lastPreview").toString();
        b.lastMs = qint64(o.value("lastMs").toDouble(0));
        if (b.lastMs <= 0)
            b.lastMs = QFileInfo(dir.filePath(fn)).lastModified().toMSecsSinceEpoch();
        bool knownAgent = false;
        for (const Provider &p : m_catalog) {
            if (p.id == b.agent) { knownAgent = true; break; }
        }
        if (b.agent.isEmpty() || !knownAgent) {
            b.status = QStringLiteral("invalid");
            b.reason = b.agent.isEmpty() ? QStringLiteral("Definição sem agente") : QStringLiteral("Agente desconhecido: %1").arg(b.agent);
        } else {
            b.busy = o.value("busy").toBool(false);
        }
        m_bots.append(b);
    }
}

void BotsViewModel::saveBot(const Bot &b)
{
    QJsonObject o = b.raw;
    o.insert("format", o.value("format").toInt(1));
    o.insert("name", b.name);
    o.insert("instruction", b.instruction);
    o.insert("agent", b.agent);
    o.insert("model", b.model);
    o.insert("effort", b.effort);
    o.insert("enabled", b.enabled);
    QJsonObject look = o.value("appearance").toObject();
    look.insert("color", b.color);
    look.insert("icon", b.icon);
    o.insert("appearance", look);
    if (!o.contains("approvals")) {
        QJsonObject ap; ap.insert("mode", "ask"); ap.insert("ttl_minutes", 1440);
        o.insert("approvals", ap);
    }
    if (!o.contains("budget")) {
        QJsonObject bg; bg.insert("max_seconds", 900); bg.insert("max_tokens", 200000);
        o.insert("budget", bg);
    }
    if (!o.contains("limits")) {
        QJsonObject lm; lm.insert("daily_tokens", 2000000); lm.insert("max_consecutive_failures", 5); lm.insert("runs_per_hour", 12);
        o.insert("limits", lm);
    }
    if (!o.contains("timezone"))
        o.insert("timezone", systemZone());
    if (!o.contains("recipes"))
        o.insert("recipes", QJsonArray());
    if (!o.contains("routines"))
        o.insert("routines", QJsonArray());
    // Extra UI state.
    if (b.pinned) o.insert("pinned", true); else o.remove("pinned");
    if (b.muted) o.insert("muted", true); else o.remove("muted");
    if (b.hidden) o.insert("hidden", true); else o.remove("hidden");
    if (b.unread) o.insert("unread", true); else o.remove("unread");
    const QString path = botsDir() + "/" + b.id + ".json";
    writeJsonFile(path, o);
    QDir().mkpath(workdirPath(b.id));
}

void BotsViewModel::refreshPreviewFromDb()
{
    const QString path = dbPath();
    if (QFileInfo::exists(path)) {
        const QString conn = QStringLiteral("zabot-bots");
        {
            QSqlDatabase db = QSqlDatabase::contains(conn) ? QSqlDatabase::database(conn) : QSqlDatabase::addDatabase("QSQLITE", conn);
            db.setDatabaseName(path);
            db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=200");
            if (db.isOpen() || db.open()) {
                for (Bot &b : m_bots) {
                    QSqlQuery q(db);
                    q.prepare("SELECT t.updated_at_ms, (SELECT c.text FROM bt_chat c WHERE c.topic_id = t.topic_id ORDER BY c.at_ms DESC LIMIT 1) "
                              "FROM bt_topics t WHERE t.bot_id = ? ORDER BY t.updated_at_ms DESC LIMIT 1");
                    q.addBindValue(b.id);
                    if (q.exec() && q.next()) {
                        const qint64 ms = q.value(0).toLongLong();
                        const QString txt = q.value(1).toString();
                        if (ms > b.lastMs)
                            b.lastMs = ms;
                        if (!txt.isEmpty()) {
                            QString one = txt.simplified();
                            if (one.size() > 140)
                                one = one.left(140) + QStringLiteral("…");
                            b.preview = one;
                        }
                    }
                }
            }
        }
        QSqlDatabase::removeDatabase(conn);
    }
    // Local overlay (messages sent/received in this reconstruction build).
    const QJsonDocument localDoc = readJsonFile(dataDir() + "/local-chat.json");
    if (localDoc.isObject()) {
        const QJsonObject local = localDoc.object();
        const QJsonObject topicsByBot = local.value("topics").toObject();
        const QJsonObject msgsByTopic = local.value("messages").toObject();
        for (Bot &b : m_bots) {
            qint64 bestMs = -1;
            QString bestPreview;
            for (const QJsonValue &tv : topicsByBot.value(b.id).toArray()) {
                const QString tid = tv.toObject().value("id").toString();
                for (const QJsonValue &mv : msgsByTopic.value(tid).toArray()) {
                    const QJsonObject mo = mv.toObject();
                    const qint64 mms = qint64(mo.value("atMs").toDouble(0));
                    if (mms >= bestMs && !mo.value("text").toString().isEmpty()) {
                        bestMs = mms;
                        bestPreview = mo.value("text").toString();
                    }
                }
            }
            if (!bestPreview.isEmpty() && bestMs >= b.lastMs) {
                b.lastMs = bestMs;
                QString one = bestPreview.simplified();
                if (one.size() > 140) one = one.left(140) + QStringLiteral("…");
                b.preview = one;
            }
        }
    }
}

void BotsViewModel::noteLocalMessage(const QString &botId, const QString &text, qint64 atMs, bool unread)
{
    Bot *b = findBotMutable(botId);
    if (!b)
        return;
    QString one = text.simplified();
    if (one.size() > 140)
        one = one.left(140) + QStringLiteral("…");
    if (!one.isEmpty())
        b->preview = one;
    if (atMs > b->lastMs)
        b->lastMs = atMs;
    if (unread)
        b->unread = true;
    rebuildRows();
    emit revisionChanged();
}

const BotsViewModel::Bot *BotsViewModel::findBot(const QString &id) const
{
    for (const Bot &b : m_bots)
        if (b.id == id)
            return &b;
    return nullptr;
}

BotsViewModel::Bot *BotsViewModel::findBotMutable(const QString &id)
{
    for (Bot &b : m_bots)
        if (b.id == id)
            return &b;
    return nullptr;
}

static QString relativeTime(qint64 ms)
{
    if (ms <= 0)
        return QString();
    const QDateTime dt = QDateTime::fromMSecsSinceEpoch(ms);
    const QDate today = QDate::currentDate();
    if (dt.date() == today)
        return dt.toString("HH:mm");
    if (dt.date() == today.addDays(-1))
        return QStringLiteral("Ontem");
    return dt.toString("dd/MM");
}

QVariantMap BotsViewModel::flatBot(const Bot &b) const
{
    QVariantMap m;
    const QJsonObject o = b.raw;
    m.insert("botId", b.id);
    m.insert("name", b.name);
    m.insert("title", o.value("title").toString());
    m.insert("instruction", b.instruction);
    m.insert("color", b.color);
    m.insert("icon", b.icon);
    m.insert("avatarIcon", b.icon);
    m.insert("agent", b.agent);
    m.insert("model", b.model);
    m.insert("effort", b.effort);
    m.insert("account", o.value("account").toString());
    m.insert("chatColor", o.value("chatColor").toString());
    m.insert("enabled", b.enabled);
    m.insert("pinned", b.pinned);
    m.insert("muted", b.muted);
    m.insert("hidden", b.hidden);
    m.insert("unread", b.unread);
    m.insert("busy", b.busy);
    m.insert("status", b.status);
    m.insert("reason", b.reason);
    m.insert("preview", b.preview);
    m.insert("time", relativeTime(b.lastMs));
    const QJsonObject ap = o.value("approvals").toObject();
    m.insert("approvalsMode", ap.value("mode").toString("ask"));
    m.insert("approvalsTtl", ap.value("ttl_minutes").toInt(1440));
    const QJsonObject bg = o.value("budget").toObject();
    m.insert("budgetTokens", bg.value("max_tokens").toInt(200000));
    m.insert("budgetMinutes", qMax(1, bg.value("max_seconds").toInt(900) / 60));
    const QJsonObject lm = o.value("limits").toObject();
    m.insert("dailyTokens", lm.value("daily_tokens").toInt(2000000));
    m.insert("maxFailures", lm.value("max_consecutive_failures").toInt(5));
    m.insert("runsPerHour", lm.value("runs_per_hour").toInt(12));
    m.insert("timezone", o.value("timezone").toString("UTC"));
    m.insert("notifyWhen", o.value("notifyWhen").toString("needs_me"));
    m.insert("notifyChannel", o.value("notifyChannel").toString());
    m.insert("fallback", o.value("fallback").toString());
    m.insert("fallbackAsk", o.value("fallbackAsk").toBool(false));
    m.insert("finishCheck", o.value("finishCheck").toBool(false));
    m.insert("skills", o.value("skills").toVariant());
    m.insert("permissions", o.value("permissions").toVariant());
    return m;
}

QVariantMap BotsViewModel::bot(const QString &id) const
{
    const Bot *b = findBot(id);
    return b ? flatBot(*b) : QVariantMap();
}

QVariantList BotsViewModel::everyone() const
{
    QVariantList out;
    for (const Bot &b : m_bots)
        out << flatBot(b);
    return out;
}

void BotsViewModel::rebuildRows()
{
    QList<int> old = m_rows;
    m_rows.clear();
    const QString needle = m_search.trimmed().toLower();
    for (int i = 0; i < m_bots.size(); ++i) {
        const Bot &b = m_bots.at(i);
        if (b.hidden && !m_showHidden)
            continue;
        if (m_busyOnly && !b.busy)
            continue;
        if (m_unreadOnly && !b.unread)
            continue;
        if (!needle.isEmpty()) {
            const QString hay = (b.name + " " + b.instruction + " " + b.preview).toLower();
            if (!hay.contains(needle))
                continue;
        }
        m_rows.append(i);
    }
    std::sort(m_rows.begin(), m_rows.end(), [this](int a, int b) {
        const Bot &x = m_bots.at(a);
        const Bot &y = m_bots.at(b);
        if (x.pinned != y.pinned)
            return x.pinned;
        if (m_sort == QLatin1String("name"))
            return QString::localeAwareCompare(x.name, y.name) < 0;
        if (x.lastMs != y.lastMs)
            return x.lastMs > y.lastMs;
        return QString::localeAwareCompare(x.name, y.name) < 0;
    });
    beginResetModel();
    endResetModel();
    if (m_rows.size() != old.size())
        emit totalChanged();
    emit hiddenCountChanged();
    emit unreadCountChanged();
}

int BotsViewModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_rows.size();
}

QVariant BotsViewModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return {};
    const Bot &b = m_bots.at(m_rows.at(index.row()));
    switch (role) {
    case BotIdRole: return b.id;
    case NameRole: return b.name;
    case ColorRole: return b.color;
    case AvatarIconRole: return b.icon;
    case StatusRole: return b.status;
    case ReasonRole: return b.reason;
    case PreviewRole: return b.preview;
    case TimeRole: return relativeTime(b.lastMs);
    case BusyRole: return b.busy;
    case UnreadRole: return b.unread;
    case PinnedRole: return b.pinned;
    case MutedRole: return b.muted;
    case HiddenRole: return b.hidden;
    case LastMsRole: return b.lastMs;
    default: return {};
    }
}

QHash<int, QByteArray> BotsViewModel::roleNames() const
{
    return {
        { BotIdRole, "botId" }, { NameRole, "name" }, { ColorRole, "color" },
        { AvatarIconRole, "avatarIcon" }, { StatusRole, "status" }, { ReasonRole, "reason" },
        { PreviewRole, "preview" }, { TimeRole, "time" }, { BusyRole, "busy" },
        { UnreadRole, "unread" }, { PinnedRole, "pinned" }, { MutedRole, "muted" },
        { HiddenRole, "hidden" }, { LastMsRole, "lastMs" }
    };
}

int BotsViewModel::hiddenCount() const
{
    int n = 0;
    for (const Bot &b : m_bots)
        if (b.hidden) ++n;
    return n;
}

int BotsViewModel::unreadCount() const
{
    int n = 0;
    for (const Bot &b : m_bots)
        if (b.unread && !b.muted) ++n;
    return n;
}

void BotsViewModel::setCurrent(const QString &v)
{
    if (m_current == v) return;
    m_current = v;
    emit currentChanged();
}

void BotsViewModel::setSearch(const QString &v)
{
    if (m_search == v) return;
    m_search = v;
    emit searchChanged();
    rebuildRows();
}

void BotsViewModel::setSort(const QString &v)
{
    if (m_sort == v) return;
    m_sort = v;
    emit sortChanged();
    rebuildRows();
}

void BotsViewModel::setBusyOnly(bool v)
{
    if (m_busyOnly == v) return;
    m_busyOnly = v;
    emit busyOnlyChanged();
    rebuildRows();
}

void BotsViewModel::setUnreadOnly(bool v)
{
    if (m_unreadOnly == v) return;
    m_unreadOnly = v;
    emit unreadOnlyChanged();
    rebuildRows();
}

void BotsViewModel::setShowHidden(bool v)
{
    if (m_showHidden == v) return;
    m_showHidden = v;
    emit showHiddenChanged();
    rebuildRows();
}

void BotsViewModel::reloadAgents()
{
    if (m_agentsLoading)
        return;
    m_agentsLoading = true;
    emit agentsLoadingChanged();
    loadAgentCatalog();
    QVariantList out;
    for (const Provider &p : m_catalog) {
        const QString exe = detectInstalled(p);
        QVariantMap m;
        m.insert("id", p.id);
        m.insert("name", p.name);
        m.insert("description", p.description);
        m.insert("command", p.command);
        m.insert("package", p.pkg.isEmpty() ? m_managed.value(p.id).package : p.pkg);
        m.insert("logo", p.logo);
        m.insert("logoColor", p.logoColor);
        m.insert("docsUrl", p.docsUrl);
        QVariantList envList;
        if (p.envVars.isEmpty()) {
            if (!p.envVar.isEmpty())
                envList << p.envVar;
        } else {
            for (const QString &e : p.envVars)
                envList << e;
        }
        m.insert("env", envList);
        m.insert("source", p.source);
        m.insert("provider", p.providerName);
        m.insert("installed", !exe.isEmpty());
        m.insert("trusted", m_trusted.value(p.id, p.trustedDefault));
        m.insert("enabled", !m_disabled.value(p.id, false));
        m.insert("kind", "agent");
        out << m;
    }
    m_agents = out;
    m_agentsLoading = false;
    emit agentsChanged();
    emit agentsLoadingChanged();
}

QVariantList BotsViewModel::agents() const
{
    if (!m_agents.isEmpty())
        return m_agents;
    // Lazy initial population.
    QVariantList out;
    for (const Provider &p : m_catalog) {
        const QString exe = QStandardPaths::findExecutable(p.command);
        QVariantMap m;
        m.insert("id", p.id);
        m.insert("name", p.name);
        m.insert("description", p.description);
        m.insert("command", p.command);
        m.insert("package", p.pkg);
        m.insert("logo", p.logo);
        m.insert("logoColor", p.logoColor);
        m.insert("docsUrl", p.docsUrl);
        m.insert("source", "builtin");
        m.insert("installed", !exe.isEmpty());
        m.insert("trusted", m_trusted.value(p.id, p.trustedDefault));
        m.insert("enabled", !m_disabled.value(p.id, false));
        out << m;
    }
    return out;
}

void BotsViewModel::probeMissing()
{
    reloadAgents();
}

void BotsViewModel::probe(const QString &agent)
{
    const QVariantMap launch = launchFor(agent, QString());
    const QString program = launch.value("program").toString();
    if (program.isEmpty()) {
        emit agentOptionsChanged(agent);
        return;
    }
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("PATH", QStringLiteral("/opt/zabot/node/bin:%1/.local/bin:%2").arg(QDir::homePath(), env.value("PATH")));
    if (!launch.value("envName").toString().isEmpty())
        env.insert(launch.value("envName").toString(), launch.value("envValue").toString());
    const QString cwd = dataDir() + "/probes/" + agent;
    QDir().mkpath(cwd);
    AcpClient *client = new AcpClient(this);
    connect(client, &AcpClient::configOptionsReady, this, [this, agent, client](const QVariantList &configs, const QVariantList &) {
        QVariantList groups;
        QVariantMap currents;
        for (const QVariant &cv : configs) {
            const QVariantMap c = cv.toMap();
            QVariantMap g;
            const QString id = c.value("id").toString();
            g.insert("id", id);
            g.insert("category", c.value("category").toString());
            g.insert("name", c.value("name").toString());
            g.insert("current", c.value("currentValue"));
            currents.insert(id, c.value("currentValue"));
            QVariantList items;
            for (const QVariant &ov : c.value("options").toList()) {
                const QVariantMap o = ov.toMap();
                QVariantMap item;
                item.insert("value", o.value("value"));
                item.insert("name", o.value("name"));
                item.insert("description", o.value("description"));
                items << item;
            }
            g.insert("items", items);
            groups << g;
        }
        QVariantMap parsed;
        parsed.insert("groups", groups);
        parsed.insert("currents", currents);
        m_dbOptions.insert(agent, parsed);
        client->disconnect(this);
        client->stopProcess();
        client->deleteLater();
        emit agentOptionsChanged(agent);
    });
    connect(client, &AcpClient::failed, this, [this, agent, client](const QString &) {
        client->disconnect(this);
        client->stopProcess();
        client->deleteLater();
        emit agentOptionsChanged(agent);
    });
    QTimer::singleShot(20000, client, [client]() {
        if (client->isRunning() && !client->isReady())
            client->stopProcess();
    });
    client->connectSession(cwd, QString(), QString(), QString(), QJsonArray());
    client->start(program, launch.value("args").toStringList(), cwd, env);
    emit agentOptionsChanged(agent);
}

void BotsViewModel::trust(const QString &agent)
{
    m_trusted.insert(agent, true);
    saveProvidersState();
    reloadAgents();
    emit agentOptionsChanged(agent);
}

void BotsViewModel::setDefaultChoice(const QString &agent, const QString &model, const QString &effort)
{
    QString m = model;
    QString e = effort;
    for (const Provider &p : m_catalog) {
        if (p.id == agent) {
            if (m.isEmpty()) m = p.defaultModel;
            if (e.isEmpty()) e = p.defaultEffort;
            break;
        }
    }
    m_defaultChoice = { { "agent", agent }, { "model", m }, { "effort", e } };
    saveProvidersState();
    emit defaultChoiceChanged();
}

void BotsViewModel::setAgentEnabled(const QString &agent, bool enabled)
{
    m_disabled.insert(agent, !enabled);
    saveProvidersState();
    reloadAgents();
}

void BotsViewModel::setModelHidden(const QString &agent, const QString &model, bool hidden)
{
    QStringList list = m_hiddenModels.value(agent);
    if (hidden) {
        if (!list.contains(model)) list << model;
    } else {
        list.removeAll(model);
    }
    m_hiddenModels.insert(agent, list);
    saveProvidersState();
    emit agentOptionsChanged(agent);
}

QVariantMap BotsViewModel::agentOptions(const QString &agent) const
{
    QVariantMap out;
    const Provider *prov = nullptr;
    for (const Provider &p : m_catalog) {
        if (p.id == agent) { prov = &p; break; }
    }
    if (!prov) {
        out.insert("known", false); out.insert("probing", false);
        out.insert("model", QString()); out.insert("effort", QString());
        out.insert("models", QVariantList()); out.insert("efforts", QVariantList());
        return out;
    }
    const QString exe = detectInstalled(*prov);
    const bool installed = !exe.isEmpty();
    const bool trusted = m_trusted.value(agent, prov->trustedDefault);
    const bool known = installed && trusted;
    out.insert("known", known);
    out.insert("probing", false);

    const QStringList hiddenList = m_hiddenModels.value(agent);
    QString currentModel = prov->defaultModel;
    QString currentEffort = prov->defaultEffort;
    QVariantList models;
    QVariantList efforts;

    const QVariantMap dbOpts = m_dbOptions.value(agent);
    const QVariantList groups = dbOpts.value("groups").toList();
    const QVariantMap currents = dbOpts.value("currents").toMap();
    if (!groups.isEmpty()) {
        currentModel = currents.value("model", currentModel).toString();
        currentEffort = currents.value("effort", currentEffort).toString();
        for (const QVariant &gv : groups) {
            const QVariantMap g = gv.toMap();
            const QString id = g.value("id").toString();
            const QString category = g.value("category").toString();
            if (id == QLatin1String("model") || category == QLatin1String("model")) {
                for (const QVariant &iv : g.value("items").toList()) {
                    const QVariantMap item = iv.toMap();
                    QVariantMap m;
                    m.insert("id", item.value("value"));
                    m.insert("name", item.value("name"));
                    m.insert("description", item.value("description"));
                    m.insert("hidden", hiddenList.contains(item.value("value").toString()));
                    models << m;
                }
            } else if (category == QLatin1String("thought_level") || id.contains("effort")) {
                for (const QVariant &iv : g.value("items").toList()) {
                    const QVariantMap item = iv.toMap();
                    QVariantMap m;
                    m.insert("id", item.value("value"));
                    m.insert("name", item.value("name"));
                    efforts << m;
                }
            }
        }
        if (currentModel == QLatin1String("default") && !prov->defaultModel.isEmpty()
            && currents.contains("model")) {
            // "default" is a real option value in the selector; keep it as recorded.
        }
    }
    if (models.isEmpty()) {
        for (const QString &id : prov->models) {
            QVariantMap m;
            m.insert("id", id);
            QString pretty = id;
            if (id.contains('/')) pretty = id.section('/', -1);
            pretty.replace('-', ' ');
            if (!pretty.isEmpty()) pretty[0] = pretty[0].toUpper();
            m.insert("name", pretty);
            m.insert("hidden", hiddenList.contains(id));
            models << m;
        }
    }
    if (efforts.isEmpty()) {
        for (const QString &e : prov->efforts) {
            QVariantMap m;
            m.insert("id", e);
            m.insert("name", e.left(1).toUpper() + e.mid(1));
            efforts << m;
        }
    }
    out.insert("model", currentModel);
    out.insert("effort", currentEffort);
    out.insert("models", models);
    out.insert("efforts", efforts);
    return out;
}

QString BotsViewModel::idAt(int index) const
{
    if (index < 0 || index >= m_rows.size())
        return QString();
    return m_bots.at(m_rows.at(index)).id;
}

QString BotsViewModel::takeUnread(const QString &id)
{
    Bot *b = findBotMutable(id);
    if (!b || !b->unread)
        return QString();
    b->unread = false;
    saveBot(*b);
    rebuildRows();
    emit revisionChanged();
    return b->raw.value("lastUnreadId").toString();
}

void BotsViewModel::refresh()
{
    loadBots();
    refreshPreviewFromDb();
    rebuildRows();
    ++m_revision;
    emit revisionChanged();
    emit agentsChanged();
}

int BotsViewModel::busyCount() const
{
    int n = 0;
    for (const Bot &b : m_bots)
        if (b.busy) ++n;
    return n;
}

void BotsViewModel::setPinned(const QString &id, bool pinned)
{
    Bot *b = findBotMutable(id);
    if (!b || b->pinned == pinned) return;
    b->pinned = pinned;
    saveBot(*b);
    rebuildRows();
    emit revisionChanged();
}

void BotsViewModel::setUnread(const QString &id, bool unread)
{
    Bot *b = findBotMutable(id);
    if (!b || b->unread == unread) return;
    b->unread = unread;
    saveBot(*b);
    rebuildRows();
    emit revisionChanged();
}

void BotsViewModel::setMuted(const QString &id, bool muted)
{
    Bot *b = findBotMutable(id);
    if (!b || b->muted == muted) return;
    b->muted = muted;
    saveBot(*b);
    rebuildRows();
    emit revisionChanged();
}

void BotsViewModel::setHidden(const QString &id, bool hidden)
{
    Bot *b = findBotMutable(id);
    if (!b || b->hidden == hidden) return;
    b->hidden = hidden;
    saveBot(*b);
    rebuildRows();
    emit revisionChanged();
}

void BotsViewModel::setEnabled(const QString &id, bool enabled)
{
    Bot *b = findBotMutable(id);
    if (!b) return;
    b->enabled = enabled;
    saveBot(*b);
    emit revisionChanged();
}

void BotsViewModel::resume(const QString &id)
{
    Bot *b = findBotMutable(id);
    if (!b) return;
    b->raw.remove("paused");
    b->raw.remove("pausedReason");
    saveBot(*b);
    emit revisionChanged();
}

void BotsViewModel::remove(const QString &id)
{
    int idx = -1;
    for (int i = 0; i < m_bots.size(); ++i)
        if (m_bots.at(i).id == id) { idx = i; break; }
    if (idx < 0)
        return;
    const QString src = botsDir() + "/" + id + ".json";
    const QString trash = botsDir() + "/.trash";
    QDir().mkpath(trash);
    QFile::remove(trash + "/" + id + ".json");
    QFile::rename(src, trash + "/" + id + ".json");
    m_bots.removeAt(idx);
    rebuildRows();
    ++m_revision;
    emit revisionChanged();
}

static QString slugify(const QString &name)
{
    QString s = name.toLower().normalized(QString::NormalizationForm_KD);
    s.replace(QRegularExpression(QStringLiteral("[^a-z0-9]+")), "-");
    while (s.startsWith('-')) s.remove(0, 1);
    while (s.endsWith('-')) s.chop(1);
    if (s.isEmpty()) s = QStringLiteral("agente");
    return s.left(32);
}

void BotsViewModel::duplicate(const QString &id)
{
    const Bot *b = findBot(id);
    if (!b) return;
    QString base = slugify(b->name) + "-copia";
    QString newId = base;
    int n = 2;
    while (findBot(newId) || QFileInfo::exists(botsDir() + "/" + newId + ".json"))
        newId = base + "-" + QString::number(n++);
    Bot copy = *b;
    copy.id = newId;
    copy.raw.remove("lastPreview");
    copy.raw.remove("lastMs");
    copy.raw.remove("lastUnreadId");
    copy.raw.remove("pinned");
    copy.preview.clear();
    copy.lastMs = nowMs();
    copy.pinned = false;
    copy.unread = false;
    copy.busy = false;
    m_bots.append(copy);
    saveBot(copy);
    rebuildRows();
    ++m_revision;
    emit revisionChanged();
    emit duplicated(newId);
}

QString BotsViewModel::exportJson(const QString &id) const
{
    const Bot *b = findBot(id);
    if (!b) return QString();
    const QJsonDocument doc(b->raw);
    return QString::fromUtf8(doc.toJson(QJsonDocument::Indented));
}

QString BotsViewModel::exportFolder() const
{
    const QString d = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    QDir().mkpath(d);
    return d.isEmpty() ? QDir::homePath() : d;
}

QString BotsViewModel::exportToFile(const QString &id)
{
    const Bot *b = findBot(id);
    if (!b) return QString();
    const QString path = exportFolder() + "/zabot-" + id + ".json";
    if (!writeJsonFile(path, b->raw))
        return QString();
    return path;
}

int BotsViewModel::measureWorkdir(const QString &botId)
{
    qint64 total = 0;
    const QString root = workdirPath(botId);
    QDirIterator it(root, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        total += it.fileInfo().size();
    }
    const int size = int(total);
    QTimer::singleShot(0, this, [this, botId, total]() { emit workdirMeasured(botId, total); });
    return size;
}

QString BotsViewModel::systemZone() const
{
    const QByteArray id = QTimeZone::systemTimeZoneId();
    return id.isEmpty() ? QStringLiteral("UTC") : QString::fromUtf8(id);
}

QVariantMap BotsViewModel::launchFor(const QString &agent, const QString &botId) const
{
    QVariantMap out;
    const Provider *prov = nullptr;
    for (const Provider &p : m_catalog) {
        if (p.id == agent) { prov = &p; break; }
    }
    if (!prov)
        return out;

    QString program;
    QStringList args;
    const RuntimeInfo ri = m_managed.value(agent);
    if (ri.valid) {
        const QString node = QFileInfo::exists(QStringLiteral("/opt/zabot/node/bin/node"))
                ? QStringLiteral("/opt/zabot/node/bin/node") : QStandardPaths::findExecutable("node");
        program = node.isEmpty() ? QStringLiteral("node") : node;
        args << QStringLiteral("%1/runtimes/%2/%3/%4").arg(dataDir(), agent, ri.version, ri.entry);
        if (agent == QLatin1String("gemini"))
            args << QStringLiteral("--experimental-acp");
    } else {
        QString cmd = prov->command;
        QJsonArray jargs;
        if (prov->launchJson.contains("command")) {
            cmd = prov->launchJson.value("command").toString(cmd);
            jargs = prov->launchJson.value("args").toArray();
        }
        for (const QJsonValue &a : jargs)
            args << a.toString();
        if (cmd == QLatin1String("npx")) {
            const QString npx = QFileInfo::exists(QStringLiteral("/opt/zabot/node/bin/npx"))
                    ? QStringLiteral("/opt/zabot/node/bin/npx") : QStandardPaths::findExecutable("npx");
            program = npx.isEmpty() ? cmd : npx;
        } else {
            const QString exe = QStandardPaths::findExecutable(cmd);
            program = exe.isEmpty() ? cmd : exe;
        }
    }
    if (program.isEmpty())
        return out;

    // Account directory: bot's chosen account, else the default in ag_accounts, else first dir.
    QString account;
    if (botId.size() > 0) {
        const Bot *b = findBot(botId);
        if (b)
            account = b->raw.value("account").toString();
    }
    QDir accRoot(dataDir() + "/accounts/" + agent);
    const QStringList accDirs = accRoot.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    if (account.isEmpty() && QFileInfo::exists(dbPath())) {
        const QString conn = QStringLiteral("zabot-acc");
        {
            QSqlDatabase db = QSqlDatabase::contains(conn) ? QSqlDatabase::database(conn) : QSqlDatabase::addDatabase("QSQLITE", conn);
            db.setDatabaseName(dbPath());
            db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=200");
            if (db.isOpen() || db.open()) {
                QSqlQuery q(db);
                q.prepare("SELECT account_id FROM ag_accounts WHERE agent_id = ? AND is_default = 1 LIMIT 1");
                q.addBindValue(agent);
                if (q.exec() && q.next())
                    account = q.value(0).toString();
            }
        }
        QSqlDatabase::removeDatabase(conn);
    }
    if (account.isEmpty() && accDirs.size() == 1)
        account = accDirs.first();
    QString envName, envValue;
    if (!account.isEmpty()) {
        const QString dir = accRoot.filePath(account);
        if (agent == QLatin1String("claude-code")) { envName = "CLAUDE_CONFIG_DIR"; envValue = dir; }
        else if (agent == QLatin1String("codex")) { envName = "CODEX_HOME"; envValue = dir; }
        else if (agent == QLatin1String("gemini")) { envName = "GEMINI_CLI_HOME"; envValue = dir; }
        else if (agent == QLatin1String("qwen")) { envName = "QWEN_HOME"; envValue = dir; }
    }
    out.insert("program", program);
    out.insert("args", args);
    out.insert("cwd", workdirPath(botId));
    out.insert("envName", envName);
    out.insert("envValue", envValue);
    return out;
}

QString BotsViewModel::workdirPath(const QString &botId) const
{
    const QString p = botsDir() + "/" + botId + "/work";
    return p;
}

QUrl BotsViewModel::workdir(const QString &botId) const
{
    const QString p = workdirPath(botId);
    QDir().mkpath(p);
    return QUrl::fromLocalFile(p);
}

void BotsViewModel::markBusy(const QString &id, bool busy)
{
    Bot *b = findBotMutable(id);
    if (!b || b->busy == busy) return;
    b->busy = busy;
    const int botIndex = int(b - m_bots.data());
    const int rowIdx = m_rows.indexOf(botIndex);
    if (rowIdx >= 0) {
        const QModelIndex mi = index(rowIdx);
        emit dataChanged(mi, mi, { BusyRole });
    }
}

// ---------------------------------------------------------------------------
// save / patch
// ---------------------------------------------------------------------------
static void setNested(QJsonObject &o, const QString &key, const QJsonValue &value)
{
    if (key == "color") {
        QJsonObject a = o.value("appearance").toObject(); a.insert("color", value); o.insert("appearance", a);
    } else if (key == "icon") {
        QJsonObject a = o.value("appearance").toObject(); a.insert("icon", value); o.insert("appearance", a);
    } else if (key == "approvalsMode") {
        QJsonObject a = o.value("approvals").toObject(); a.insert("mode", value); o.insert("approvals", a);
    } else if (key == "approvalsTtl") {
        QJsonObject a = o.value("approvals").toObject(); a.insert("ttl_minutes", value); o.insert("approvals", a);
    } else if (key == "budgetTokens") {
        QJsonObject a = o.value("budget").toObject(); a.insert("max_tokens", value); o.insert("budget", a);
    } else if (key == "budgetMinutes") {
        QJsonObject a = o.value("budget").toObject(); a.insert("max_seconds", value.toInt() * 60); o.insert("budget", a);
    } else if (key == "dailyTokens") {
        QJsonObject a = o.value("limits").toObject(); a.insert("daily_tokens", value); o.insert("limits", a);
    } else if (key == "maxFailures") {
        QJsonObject a = o.value("limits").toObject(); a.insert("max_consecutive_failures", value); o.insert("limits", a);
    } else if (key == "runsPerHour") {
        QJsonObject a = o.value("limits").toObject(); a.insert("runs_per_hour", value); o.insert("limits", a);
    } else {
        o.insert(key, value);
    }
}

int BotsViewModel::patch(const QString &botId, const QVariantMap &patch)
{
    const int ticket = ++m_ticket;
    Bot *b = findBotMutable(botId);
    if (!b) {
        QTimer::singleShot(0, this, [this, ticket]() { emit failed(QStringLiteral("Agente não encontrado."), ticket); });
        return ticket;
    }
    for (auto it = patch.begin(); it != patch.end(); ++it)
        setNested(b->raw, it.key(), QJsonValue::fromVariant(it.value()));
    // Refresh cached fields.
    b->name = b->raw.value("name").toString(b->name);
    b->instruction = b->raw.value("instruction").toString(b->instruction);
    const QJsonObject look = b->raw.value("appearance").toObject();
    b->color = look.value("color").toString(b->color);
    b->icon = look.value("icon").toString(b->icon);
    b->agent = b->raw.value("agent").toString(b->agent);
    b->model = b->raw.value("model").toString(b->model);
    b->effort = b->raw.value("effort").toString(b->effort);
    b->enabled = b->raw.value("enabled").toBool(b->enabled);
    saveBot(*b);
    rebuildRows();
    ++m_revision;
    emit revisionChanged();
    emit saved(botId, ticket);
    return ticket;
}

int BotsViewModel::save(const QVariantMap &values, bool create)
{
    const int ticket = ++m_ticket;
    const QString name = values.value("name").toString().trimmed();
    const QString agent = values.value("agent").toString();
    if (name.isEmpty() || agent.isEmpty()) {
        const QString msg = name.isEmpty() ? QStringLiteral("Dê um nome ao agente.") : QStringLiteral("Escolha o agente.");
        QTimer::singleShot(0, this, [this, msg, ticket]() { emit failed(msg, ticket); });
        return ticket;
    }
    QString id = values.value("id").toString();
    if (create || id.isEmpty()) {
        const QString base = slugify(name);
        id = base;
        int n = 2;
        while (findBot(id) || QFileInfo::exists(botsDir() + "/" + id + ".json"))
            id = base + "-" + QString::number(n++);
        Bot b;
        b.id = id;
        b.name = name;
        b.instruction = values.value("instruction").toString();
        b.color = values.contains("color") ? values.value("color").toString() : defaultBotColor();
        b.icon = values.contains("icon") ? values.value("icon").toString() : QStringLiteral("flabot");
        b.agent = agent;
        b.model = values.value("model").toString();
        b.effort = values.value("effort").toString();
        b.enabled = true;
        b.raw = QJsonObject();
        if (values.contains("title")) b.raw.insert("title", values.value("title").toString());
        if (values.contains("timezone")) b.raw.insert("timezone", values.value("timezone").toString());
        if (values.contains("skills")) b.raw.insert("skills", QJsonArray::fromVariantList(values.value("skills").toList()));
        if (values.contains("account")) b.raw.insert("account", values.value("account").toString());
        saveBot(b);
        m_bots.append(b);
    } else {
        Bot *b = findBotMutable(id);
        if (!b) {
            const QString msg = QStringLiteral("Agente não encontrado.");
            QTimer::singleShot(0, this, [this, msg, ticket]() { emit failed(msg, ticket); });
            return ticket;
        }
        b->name = name;
        if (values.contains("title")) b->raw.insert("title", values.value("title").toString());
        if (values.contains("instruction")) b->instruction = values.value("instruction").toString();
        if (values.contains("color")) b->color = values.value("color").toString();
        if (values.contains("icon")) b->icon = values.value("icon").toString();
        b->agent = agent;
        b->model = values.value("model").toString();
        b->effort = values.value("effort").toString();
        if (values.contains("account")) b->raw.insert("account", values.value("account").toString());
        if (values.contains("chatColor")) b->raw.insert("chatColor", values.value("chatColor").toString());
        if (values.contains("timezone")) b->raw.insert("timezone", values.value("timezone").toString());
        if (values.contains("skills")) b->raw.insert("skills", QJsonArray::fromVariantList(values.value("skills").toList()));
        saveBot(*b);
    }
    rebuildRows();
    ++m_revision;
    emit revisionChanged();
    QTimer::singleShot(0, this, [this, id, ticket]() { emit saved(id, ticket); });
    return ticket;
}

} // namespace zabot
