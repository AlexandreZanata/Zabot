#include "Chat.h"
#include "MarkdownSupport.h"
#include "Bots.h"
#include "Features.h"
#include "AcpClient.h"
#include "Util.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQuickItem>
#include <QSet>
#include <QDate>
#include <QProcessEnvironment>
#include <QPainter>
#include <QKeyEvent>
#include <QWheelEvent>
#include <QMouseEvent>
#include <QGuiApplication>
#include <functional>
#include <QClipboard>
#include <QPointer>
#include <QJsonArray>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTimer>
#include <QUuid>

namespace zabot {

// ===========================================================================
// MessagesModel
// ===========================================================================
MessagesModel::MessagesModel(MarkdownSupport *markdown, QObject *parent)
    : QAbstractListModel(parent), m_markdown(markdown)
{
}

int MessagesModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_rows.size();
}

QVariant MessagesModel::rowData(const QVariantMap &row, int role) const
{
    switch (role) {
    case MessageIdRole: return row.value("messageId");
    case KindRole: return row.value("kind");
    case TextRole: return row.value("text");
    case OptionsRole: return row.value("options", QVariantList());
    case CardRole: return row.value("card");
    case AnswerRole: return row.value("answer");
    case StampRole: return row.value("stamp");
    case FirstNewRole: return row.value("firstNew", false);
    case BlocksRole: return row.value("blocks", QVariantList());
    case CardKindRole: return row.value("cardKind");
    case SubjectRole: return row.value("subject");
    case MentionsRole: return row.value("mentions", QVariantList());
    case HeldRole: return row.value("held", false);
    case TimeRole: return row.value("time");
    case RelayRole: return row.value("relay");
    case RequestStateRole: return row.value("requestState");
    case GroupRole: return row.value("group", QVariantMap());
    case AttachmentsRole: return row.value("attachments", QVariantList());
    case ToolsRole: return row.value("tools", QVariantList());
    case FilesRole: return row.value("files", QVariantList());
    case PinnedRole: return row.value("pinned", false);
    case ReplyRole: return row.value("reply", QVariantMap());
    default: return {};
    }
}

QVariant MessagesModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return {};
    return rowData(m_rows.at(index.row()), role);
}

QHash<int, QByteArray> MessagesModel::roleNames() const
{
    return {
        { MessageIdRole, "messageId" }, { KindRole, "kind" }, { TextRole, "text" },
        { OptionsRole, "options" }, { CardRole, "card" }, { AnswerRole, "answer" },
        { StampRole, "stamp" }, { FirstNewRole, "firstNew" }, { BlocksRole, "blocks" },
        { CardKindRole, "cardKind" }, { SubjectRole, "subject" }, { MentionsRole, "mentions" },
        { HeldRole, "held" }, { TimeRole, "time" }, { RelayRole, "relay" },
        { RequestStateRole, "requestState" }, { GroupRole, "group" }, { AttachmentsRole, "attachments" },
        { ToolsRole, "tools" }, { FilesRole, "files" }, { PinnedRole, "pinned" }, { ReplyRole, "reply" }
    };
}

QVariantMap MessagesModel::lastOf(const QString &kind) const
{
    for (int i = m_rows.size() - 1; i >= 0; --i) {
        const QVariantMap &r = m_rows.at(i);
        if (r.value("kind").toString() == kind ||
            (kind == QLatin1String("bot") && r.value("kind").toString() == QLatin1String("card")))
            return r;
    }
    return {};
}

QVariantMap MessagesModel::openQuestion() const
{
    for (int i = m_rows.size() - 1; i >= 0; --i) {
        const QVariantMap &r = m_rows.at(i);
        if (r.value("kind").toString() == QLatin1String("card")
            && r.value("card").toString() == QLatin1String("open")
            && r.value("cardKind").toString().isEmpty()) {
            QVariantMap q;
            q.insert("messageId", r.value("messageId"));
            q.insert("text", r.value("text"));
            q.insert("options", r.value("options"));
            return q;
        }
    }
    return {};
}

int MessagesModel::rowOf(const QString &id) const
{
    for (int i = 0; i < m_rows.size(); ++i)
        if (m_rows.at(i).value("messageId").toString() == id)
            return i;
    return -1;
}

QVariantList MessagesModel::find(const QString &text) const
{
    QVariantList out;
    const QString needle = text.trimmed().toLower();
    if (needle.isEmpty())
        return out;
    for (int i = 0; i < m_rows.size(); ++i) {
        const QVariantMap &r = m_rows.at(i);
        if (r.value("kind").toString() != QLatin1String("owner") && r.value("kind").toString() != QLatin1String("bot"))
            continue;
        const QString t = r.value("text").toString();
        const int at = t.toLower().indexOf(needle);
        if (at < 0)
            continue;
        QVariantMap hit;
        hit.insert("messageId", r.value("messageId"));
        hit.insert("kind", r.value("kind"));
        hit.insert("time", r.value("time"));
        hit.insert("text", t);
        hit.insert("snippet", t.mid(qMax(0, at - 40), needle.size() + 80));
        out << hit;
    }
    return out;
}

void MessagesModel::setRows(const QList<QVariantMap> &rows)
{
    beginResetModel();
    m_rows = rows;
    endResetModel();
}

void MessagesModel::appendRow(const QVariantMap &row)
{
    beginInsertRows(QModelIndex(), m_rows.size(), m_rows.size());
    m_rows.append(row);
    endInsertRows();
}

void MessagesModel::updateRow(const QString &messageId, const QVariantMap &changes)
{
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows.at(i).value("messageId").toString() == messageId) {
            for (auto it = changes.begin(); it != changes.end(); ++it)
                m_rows[i].insert(it.key(), it.value());
            const QModelIndex mi = index(i);
            emit dataChanged(mi, mi);
            return;
        }
    }
}

// ===========================================================================
// ChatViewModel
// ===========================================================================
static QJsonArray browserToolSchemas()
{
    QJsonArray tools;
    auto schema = [](const QJsonObject &props, const QJsonArray &required = {}) {
        QJsonObject s;
        s.insert("type", "object");
        s.insert("properties", props);
        if (!required.isEmpty())
            s.insert("required", required);
        return s;
    };
    auto str = [](const QString &desc) {
        QJsonObject p;
        p.insert("type", "string");
        p.insert("description", desc);
        return p;
    };
    auto num = [](const QString &desc) {
        QJsonObject p;
        p.insert("type", "integer");
        p.insert("description", desc);
        return p;
    };
    auto boolean = [](const QString &desc) {
        QJsonObject p;
        p.insert("type", "boolean");
        p.insert("description", desc);
        return p;
    };

    {
        QJsonObject props;
        QJsonArray actions{ "open", "new_tab", "list_tabs", "switch_tab", "close_tab", "back", "forward", "reload" };
        QJsonObject action;
        action.insert("type", "string");
        action.insert("enum", actions);
        action.insert("description", "Ação de navegação. Padrão: open.");
        props.insert("action", action);
        props.insert("url", str("Endereço ou busca (para open/new_tab)."));
        props.insert("tab", num("Índice da aba (para switch_tab/close_tab)."));
        QJsonObject t;
        t.insert("name", "browser_navigate");
        t.insert("description", QStringLiteral("Abre uma página ou controla as abas do navegador interno do zabot, na tela que o dono vê. Use open com url para navegar, list_tabs para listar, new_tab para abrir outra aba, switch_tab/close_tab com tab, e back/forward/reload. Depois de abrir, use browser_snapshot para ler a página e obter as referências (ref) dos elementos."));
        t.insert("inputSchema", schema(props));
        tools.append(t);
    }
    {
        QJsonObject props;
        QJsonObject mode;
        mode.insert("type", "string");
        mode.insert("enum", QJsonArray{ "interactive", "text", "screenshot" });
        mode.insert("description", "interactive (padrão) traz título, URL, texto e elementos interativos com ref; text traz o texto da página; screenshot tira uma foto da tela.");
        props.insert("mode", mode);
        props.insert("max_chars", num("Limite de caracteres do conteúdo (padrão 30000)."));
        QJsonObject t;
        t.insert("name", "browser_snapshot");
        t.insert("description", QStringLiteral("Lê a aba atual do navegador interno: elementos interativos com referências (ref) para usar em browser_act, texto ou captura de tela (mode=screenshot). Chame antes de agir para obter os refs e de novo se a página mudar."));
        t.insert("inputSchema", schema(props));
        tools.append(t);
    }
    {
        QJsonObject props;
        QJsonArray actions{ "click", "type", "select", "check", "hover", "upload", "press", "scroll", "wait", "dialog" };
        QJsonObject action;
        action.insert("type", "string");
        action.insert("enum", actions);
        action.insert("description", "Ação a executar. click/type/select/check/hover/upload usam ref do browser_snapshot; press usa key; scroll usa direction/amount; wait usa text/timeout_ms; dialog aceita/recusa um alerta.");
        props.insert("action", action);
        props.insert("ref", str("Referência do elemento vinda de browser_snapshot (ex.: e12)."));
        props.insert("text", str("Texto a digitar (type), opção a escolher (select), texto a esperar (wait) ou texto do alerta (dialog)."));
        props.insert("key", str("Tecla para press (Enter, Tab, Escape, ArrowDown, Control+a...)."));
        QJsonObject dir;
        dir.insert("type", "string");
        dir.insert("enum", QJsonArray{ "up", "down", "left", "right" });
        dir.insert("description", "Direção para scroll (padrão down).");
        props.insert("direction", dir);
        props.insert("amount", num("Quantidade em pixels para scroll."));
        props.insert("timeout_ms", num("Tempo máximo em milissegundos para wait (padrão 5000)."));
        QJsonObject files;
        files.insert("type", "array");
        files.insert("items", QJsonObject{ { "type", "string" } });
        files.insert("description", "Arquivos para upload: caminhos relativos à pasta de trabalho do agente.");
        props.insert("files", files);
        props.insert("accept", boolean("Para dialog: false recusa o alerta; padrão aceita."));
        QJsonObject t;
        t.insert("name", "browser_act");
        t.insert("description", QStringLiteral("Age na página aberta no navegador interno usando o ref obtido em browser_snapshot: click, type (com text), select (com text), check, hover, upload (com files), press (com key), scroll (direction/amount), wait (text/timeout_ms) ou dialog (accept). Depois de agir, leia o retorno e chame browser_snapshot se a página mudou."));
        t.insert("inputSchema", schema(props, QJsonArray{ QStringLiteral("action") }));
        tools.append(t);
    }
    {
        QJsonObject props;
        props.insert("script", str("Código JavaScript assíncrono a executar na página. Use return para devolver um valor."));
        QJsonObject t;
        t.insert("name", "browser_evaluate");
        t.insert("description", QStringLiteral("Executa um script JavaScript na página aberta no navegador interno e devolve o resultado em JSON (até 20000 caracteres). Use para ler dados que o snapshot não mostra ou interagir quando não há ref."));
        t.insert("inputSchema", schema(props, QJsonArray{ QStringLiteral("script") }));
        tools.append(t);
    }
    return tools;
}

ChatViewModel::ChatViewModel(MarkdownSupport *markdown, BotsViewModel *bots, ApprovalsViewModel *approvals,
                             ConnectorsViewModel *connectors, KnowledgeViewModel *knowledge,
                             RoutinesViewModel *routines, QObject *parent)
    : QObject(parent), m_markdown(markdown), m_bots(bots), m_approvals(approvals),
      m_connectors(connectors), m_knowledge(knowledge), m_routines(routines)
{
    m_messages = new MessagesModel(markdown, this);
    loadLocal();
    if (m_approvals) {
        connect(m_approvals, &ApprovalsViewModel::approved, this, &ChatViewModel::onApprovalApproved);
        connect(m_approvals, &ApprovalsViewModel::denied, this, &ChatViewModel::onApprovalDenied);
    }
}

void ChatViewModel::loadLocal()
{
    const QJsonDocument doc = readJsonFile(dataDir() + "/local-chat.json");
    m_local = doc.isObject() ? doc.object() : QJsonObject();
    if (!m_local.contains("topics")) m_local.insert("topics", QJsonObject());
    if (!m_local.contains("messages")) m_local.insert("messages", QJsonObject());
    if (!m_local.contains("pinned")) m_local.insert("pinned", QJsonObject());
    if (!m_local.contains("drafts")) m_local.insert("drafts", QJsonObject());
}

void ChatViewModel::saveLocal()
{
    writeJsonFile(dataDir() + "/local-chat.json", m_local);
}

static QString chatRelativeTime(qint64 ms)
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

static QString stampForDate(qint64 ms)
{
    const QDate d = QDateTime::fromMSecsSinceEpoch(ms).date();
    const QDate today = QDate::currentDate();
    if (d == today)
        return QStringLiteral("Hoje");
    if (d == today.addDays(-1))
        return QStringLiteral("Ontem");
    return d.toString("dd/MM/yyyy");
}

static bool withChatDb(const std::function<void(QSqlDatabase &)> &fn)
{
    if (!QFileInfo::exists(dbPath()))
        return false;
    const QString conn = QStringLiteral("zabot-chat-write");
    bool ok = false;
    {
        QSqlDatabase db = QSqlDatabase::contains(conn) ? QSqlDatabase::database(conn) : QSqlDatabase::addDatabase("QSQLITE", conn);
        db.setDatabaseName(dbPath());
        db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=500");
        if (db.isOpen() || db.open()) {
            fn(db);
            ok = true;
        }
    }
    QSqlDatabase::removeDatabase(conn);
    return ok;
}

static QString encodeOptions(const QVariantList &options)
{
    QStringList parts;
    for (const QVariant &ov : options) {
        const QVariantMap o = ov.toMap();
        parts << o.value("label").toString() + QChar(0x1f) + o.value("description").toString();
    }
    return parts.join(QChar(0x1e));
}

static void dbEnsureTopic(const QString &topicId, const QString &botId, const QString &title, qint64 createdMs)
{
    if (topicId.isEmpty() || botId.isEmpty())
        return;
    withChatDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare("INSERT OR IGNORE INTO bt_topics (topic_id, bot_id, title, created_at_ms, updated_at_ms) VALUES (?, ?, ?, ?, ?)");
        q.addBindValue(topicId);
        q.addBindValue(botId);
        q.addBindValue(title);
        q.addBindValue(createdMs);
        q.addBindValue(createdMs);
        q.exec();
        QSqlQuery u(db);
        u.prepare("UPDATE bt_topics SET title = ?, updated_at_ms = MAX(updated_at_ms, ?) WHERE topic_id = ?");
        u.addBindValue(title);
        u.addBindValue(createdMs);
        u.addBindValue(topicId);
        u.exec();
    });
}

static void dbUpdateTopicTitle(const QString &topicId, const QString &title, qint64 updatedMs)
{
    withChatDb([&](QSqlDatabase &db) {
        QSqlQuery u(db);
        u.prepare("UPDATE bt_topics SET title = ?, updated_at_ms = MAX(updated_at_ms, ?) WHERE topic_id = ?");
        u.addBindValue(title);
        u.addBindValue(updatedMs);
        u.addBindValue(topicId);
        u.exec();
    });
}

static qint64 rowAtMs(const QVariantMap &row)
{
    const QVariant v = row.value("atMs");
    return v.isValid() && !v.isNull() ? static_cast<qint64>(v.toDouble()) : QDateTime::currentMSecsSinceEpoch();
}

static void dbSaveMessage(const QVariantMap &row, const QString &topicId)
{
    const qint64 atMs = rowAtMs(row);
    const QString kind = row.value("kind").toString();
    const QString role = kind == QLatin1String("card") ? QStringLiteral("card") : kind;
    withChatDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare("INSERT OR REPLACE INTO bt_chat (message_id, topic_id, role, text, options, card, answer, at_ms, kind, subject, mentions, held, attachments, pinned_at_ms) "
                  "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
        q.addBindValue(row.value("messageId").toString());
        q.addBindValue(topicId);
        q.addBindValue(role);
        q.addBindValue(row.value("text").toString());
        q.addBindValue(encodeOptions(row.value("options").toList()));
        { QString card = row.value("card").toString(); if (card.isEmpty()) card = QStringLiteral("open"); q.addBindValue(card); }
        q.addBindValue(row.value("answer").toString());
        q.addBindValue(atMs);
        q.addBindValue(kind == QLatin1String("card") ? row.value("cardKind").toString() : QString());
        q.addBindValue(row.value("subject").toString());
        q.addBindValue(QString::fromUtf8(QJsonDocument::fromVariant(row.value("mentions")).toJson(QJsonDocument::Compact)));
        q.addBindValue(row.value("held").toBool() ? 1 : 0);
        q.addBindValue(QString::fromUtf8(QJsonDocument::fromVariant(row.value("attachments")).toJson(QJsonDocument::Compact)));
        const qint64 pinMs = row.value("pinned").toBool() ? atMs : 0;
        q.addBindValue(pinMs);
        q.exec();
        QSqlQuery u(db);
        u.prepare("UPDATE bt_topics SET updated_at_ms = MAX(updated_at_ms, ?) WHERE topic_id = ?");
        u.addBindValue(atMs);
        u.addBindValue(topicId);
        u.exec();
    });
}

static void dbUpdateCard(const QString &messageId, const QString &card, const QString &answer)
{
    withChatDb([&](QSqlDatabase &db) {
        QSqlQuery u(db);
        u.prepare("UPDATE bt_chat SET card = ?, answer = ? WHERE message_id = ?");
        u.addBindValue(card);
        u.addBindValue(answer);
        u.addBindValue(messageId);
        u.exec();
    });
}

static void dbUpdatePinned(const QString &messageId, bool pinned)
{
    withChatDb([&](QSqlDatabase &db) {
        QSqlQuery u(db);
        u.prepare("UPDATE bt_chat SET pinned_at_ms = ? WHERE message_id = ?");
        u.addBindValue(pinned ? nowMs() : 0);
        u.addBindValue(messageId);
        u.exec();
    });
}

void ChatViewModel::loadTopicsFromDb()
{
    m_allTopics.clear();
    QSet<QString> seen;
    const QString path = dbPath();
    if (QFileInfo::exists(path)) {
        const QString conn = QStringLiteral("zabot-chat-topics");
        {
            QSqlDatabase db = QSqlDatabase::contains(conn) ? QSqlDatabase::database(conn) : QSqlDatabase::addDatabase("QSQLITE", conn);
            db.setDatabaseName(path);
            db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=200");
            if (db.isOpen() || db.open()) {
                QSqlQuery q(db);
                q.prepare("SELECT topic_id, title, updated_at_ms FROM bt_topics WHERE bot_id = ? ORDER BY updated_at_ms DESC");
                q.addBindValue(m_botId);
                if (q.exec()) {
                    while (q.next()) {
                        QVariantMap t;
                        const QString id = q.value(0).toString();
                        t.insert("id", id);
                        t.insert("title", q.value(1).toString());
                        const qint64 ms = q.value(2).toLongLong();
                        t.insert("updatedMs", ms);
                        t.insert("updated", chatRelativeTime(ms));
                        m_allTopics.append(t);
                        seen.insert(id);
                    }
                }
            }
        }
        QSqlDatabase::removeDatabase(conn);
    }
    // Merge local topics.
    const QJsonObject topicsObj = m_local.value("topics").toObject();
    const QJsonArray localTopics = topicsObj.value(m_botId).toArray();
    for (const QJsonValue &v : localTopics) {
        const QJsonObject o = v.toObject();
        const QString id = o.value("id").toString();
        if (id.isEmpty() || seen.contains(id))
            continue;
        QVariantMap t;
        const qint64 ms = qint64(o.value("updatedMs").toDouble(nowMs()));
        t.insert("id", id);
        t.insert("title", o.value("title").toString("Nova conversa"));
        t.insert("updatedMs", ms);
        t.insert("updated", chatRelativeTime(ms));
        m_allTopics.append(t);
        seen.insert(id);
    }
    std::sort(m_allTopics.begin(), m_allTopics.end(), [](const QVariantMap &a, const QVariantMap &b) {
        return a.value("updatedMs").toLongLong() > b.value("updatedMs").toLongLong();
    });
}

QVariantList ChatViewModel::topics() const
{
    QVariantList out;
    for (const QVariantMap &t : m_allTopics) {
        QVariantMap m;
        m.insert("id", t.value("id"));
        m.insert("title", t.value("title"));
        m.insert("updated", t.value("updated"));
        out << m;
    }
    return out;
}

QVariantList ChatViewModel::tabs() const
{
    QVariantList out;
    for (const QString &id : m_openTabs) {
        for (const QVariantMap &t : m_allTopics) {
            if (t.value("id").toString() == id) {
                QVariantMap m;
                m.insert("id", id);
                m.insert("title", t.value("title"));
                m.insert("busy", m_busy && id == m_topicId);
                m.insert("waiting", false);
                out << m;
                break;
            }
        }
    }
    return out;
}

QVariantMap ChatViewModel::makeMessage(const QString &id, const QString &kind, const QString &text, qint64 atMs) const
{
    QVariantMap row;
    row.insert("messageId", id);
    row.insert("kind", kind);
    row.insert("text", text);
    row.insert("options", QVariantList());
    row.insert("card", QStringLiteral("open"));
    row.insert("answer", QString());
    row.insert("cardKind", QString());
    row.insert("subject", QString());
    row.insert("mentions", QVariantList());
    row.insert("held", false);
    row.insert("attachments", QVariantList());
    row.insert("files", QVariantList());
    row.insert("tools", QVariantList());
    row.insert("relay", QString());
    row.insert("requestState", QString());
    row.insert("group", QVariantMap());
    row.insert("reply", QVariantMap());
    row.insert("pinned", false);
    row.insert("stamp", QString());
    row.insert("firstNew", false);
    row.insert("time", QDateTime::fromMSecsSinceEpoch(atMs).toString("HH:mm"));
    row.insert("atMs", atMs);
    row.insert("blocks", kind == QLatin1String("card") ? QVariantList() : m_markdown->blocks(text));
    return row;
}

static QVariantList parseOptionsString(const QString &raw)
{
    QVariantList out;
    if (raw.isEmpty())
        return out;
    const QStringList parts = raw.split(QChar(0x1e));
    for (const QString &p : parts) {
        if (p.isEmpty())
            continue;
        const QStringList kv = p.split(QChar(0x1f));
        QVariantMap m;
        m.insert("label", kv.value(0));
        m.insert("description", kv.value(1));
        out << m;
    }
    return out;
}

QVariantMap ChatViewModel::parseDbRow(const QJsonObject &o) const
{
    QString kind = o.value("role").toString();
    if (kind == QLatin1String("card"))
        kind = QStringLiteral("card");
    else if (kind != QLatin1String("owner") && kind != QLatin1String("bot")
             && kind != QLatin1String("notice") && kind != QLatin1String("relay"))
        kind = QStringLiteral("bot");
    const QString text = o.value("text").toString();
    QVariantMap row = makeMessage(o.value("messageId").toString(), kind, text, qint64(o.value("atMs").toDouble()));
    row.insert("options", parseOptionsString(o.value("rawOptions").toString()));
    row.insert("card", o.value("card").toString("open"));
    row.insert("answer", o.value("answer").toString());
    row.insert("cardKind", o.value("cardKind").toString());
    row.insert("subject", o.value("subject").toString());
    row.insert("held", o.value("held").toBool());
    const QString mentionsRaw = o.value("mentions").toString();
    QVariantList mentions;
    if (!mentionsRaw.trimmed().isEmpty()) {
        const QJsonDocument md = QJsonDocument::fromJson(mentionsRaw.toUtf8());
        if (md.isArray()) {
            mentions = md.array().toVariantList();
        } else {
            for (const QString &m : mentionsRaw.split(',', Qt::SkipEmptyParts)) {
                QVariantMap mm;
                mm.insert("kind", "bot");
                mm.insert("id", m.trimmed());
                mm.insert("name", m.trimmed());
                mentions << mm;
            }
        }
    }
    row.insert("mentions", mentions);
    if (o.contains("pinnedAtMs"))
        row.insert("pinned", qint64(o.value("pinnedAtMs").toDouble()) > 0);
    const QString attRaw = o.value("attachments").toString();
    if (!attRaw.trimmed().isEmpty()) {
        const QJsonDocument ad = QJsonDocument::fromJson(attRaw.toUtf8());
        if (ad.isArray())
            row.insert("attachments", ad.array().toVariantList());
    }
    return row;
}

void ChatViewModel::loadMessagesForTopic()
{
    QList<QVariantMap> rows;
    const QString path = dbPath();
    if (!m_topicId.isEmpty() && QFileInfo::exists(path)) {
        const QString conn = QStringLiteral("zabot-chat-msgs");
        {
            QSqlDatabase db = QSqlDatabase::contains(conn) ? QSqlDatabase::database(conn) : QSqlDatabase::addDatabase("QSQLITE", conn);
            db.setDatabaseName(path);
            db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=200");
            if (db.isOpen() || db.open()) {
                QSqlQuery q(db);
                q.prepare("SELECT message_id, role, text, options, card, answer, at_ms, kind, subject, mentions, held, attachments, pinned_at_ms "
                          "FROM bt_chat WHERE topic_id = ? ORDER BY at_ms ASC");
                q.addBindValue(m_topicId);
                if (q.exec()) {
                    while (q.next()) {
                        QJsonObject o;
                        o.insert("messageId", q.value(0).toString());
                        o.insert("role", q.value(1).toString());
                        o.insert("text", q.value(2).toString());
                        o.insert("rawOptions", q.value(3).toString());
                        { QString card = q.value(4).toString(); if (card.isEmpty()) card = QStringLiteral("open"); o.insert("card", card); }
                        o.insert("answer", q.value(5).toString());
                        o.insert("atMs", q.value(6).toLongLong());
                        o.insert("cardKind", q.value(7).toString());
                        o.insert("subject", q.value(8).toString());
                        o.insert("mentions", q.value(9).toString());
                        o.insert("held", q.value(10).toInt() != 0);
                        o.insert("attachments", q.value(11).toString());
                        o.insert("pinnedAtMs", q.value(12).toLongLong());
                        rows.append(parseDbRow(o));
                    }
                }
            }
        }
        QSqlDatabase::removeDatabase(conn);
    }

    QSet<QString> dbIds;
    for (const QVariantMap &r : rows)
        dbIds.insert(r.value("messageId").toString());
    // Local overlay messages (ordered by atMs); skip ids already loaded from the database.
    const QJsonArray localMsgs = m_local.value("messages").toObject().value(m_topicId).toArray();
    for (const QJsonValue &v : localMsgs) {
        const QJsonObject o = v.toObject();
        if (dbIds.contains(o.value("messageId").toString()))
            continue;
        QVariantMap row = makeMessage(o.value("messageId").toString(), o.value("kind").toString("owner"),
                                       o.value("text").toString(), qint64(o.value("atMs").toDouble()));
        row.insert("options", o.value("options").toArray().toVariantList());
        row.insert("card", o.value("card").toString("open"));
        row.insert("answer", o.value("answer").toString());
        row.insert("cardKind", o.value("cardKind").toString());
        row.insert("subject", o.value("subject").toString());
        row.insert("mentions", o.value("mentions").toArray().toVariantList());
        row.insert("tools", o.value("tools").toArray().toVariantList());
        row.insert("attachments", o.value("attachments").toArray().toVariantList());
        row.insert("reply", o.value("reply").toObject().toVariantMap());
        row.insert("held", o.value("held").toBool());
        rows.append(row);
    }
    std::stable_sort(rows.begin(), rows.end(), [](const QVariantMap &a, const QVariantMap &b) {
        return a.value("atMs").toLongLong() < b.value("atMs").toLongLong();
    });

    // Card overrides (answers given in this build for DB cards).
    const QJsonObject cardOverrides = m_local.value("cards").toObject().value(m_topicId).toObject();
    if (!cardOverrides.isEmpty()) {
        for (int i = 0; i < rows.size(); ++i) {
            const QString mid = rows.at(i).value("messageId").toString();
            if (cardOverrides.contains(mid)) {
                const QJsonObject ov = cardOverrides.value(mid).toObject();
                rows[i].insert("card", ov.value("card").toString());
                rows[i].insert("answer", ov.value("answer").toString());
            }
        }
    }

    // Pinned ids overlay.
    QSet<QString> pinnedIds;
    for (const QJsonValue &v : m_local.value("pinned").toObject().value(m_topicId).toArray())
        pinnedIds.insert(v.toString());

    // Stamps and pinned flags; firstNew marker.
    QDate lastDate;
    for (int i = 0; i < rows.size(); ++i) {
        const qint64 ms = rows.at(i).value("atMs").toLongLong();
        const QDate d = QDateTime::fromMSecsSinceEpoch(ms).date();
        if (d != lastDate) {
            rows[i].insert("stamp", stampForDate(ms));
            lastDate = d;
        }
        const QString id = rows.at(i).value("messageId").toString();
        rows[i].insert("pinned", pinnedIds.contains(id) || rows[i].value("pinned").toBool());
        rows[i].insert("firstNew", !m_newFrom.isEmpty() && id == m_newFrom);
    }
    m_messages->setRows(rows);
    recomputePinned();
    updateContextMetrics();
}

double ChatViewModel::contextPercent() const
{
    if (m_contextSize <= 0)
        return 0.0;
    return qMin(100.0, m_contextUsed * 100.0 / m_contextSize);
}

QVariantList ChatViewModel::contextBreakdown() const
{
    QVariantList out;
    if (m_contextSize <= 0)
        return out;
    QVariantMap msgs;
    msgs.insert("part", "messages");
    msgs.insert("label", QStringLiteral("Mensagens"));
    msgs.insert("tokens", m_contextUsed);
    out << msgs;
    return out;
}

void ChatViewModel::updateContextMetrics()
{
    qint64 chars = m_partial.size();
    for (const QVariantMap &r : m_messages->rows())
        chars += r.value("text").toString().size();
    m_contextUsed = int(chars / 4) + 1200;
    const QVariantMap bot = m_bots ? m_bots->bot(m_botId) : QVariantMap();
    // Known context windows for common agents; 0 hides the ring when unknown.
    if (!bot.isEmpty())
        m_contextSize = 200000;
    else
        m_contextSize = 0;
    emit contextChanged();
}

void ChatViewModel::recomputePinned()
{
    QVariantList pins;
    for (const QVariantMap &r : m_messages->rows()) {
        if (!r.value("pinned").toBool())
            continue;
        QVariantMap p;
        p.insert("messageId", r.value("messageId"));
        p.insert("kind", r.value("kind"));
        p.insert("time", r.value("time"));
        p.insert("text", r.value("text"));
        pins << p;
    }
    m_pinned = pins;
    emit pinnedChanged();
}

void ChatViewModel::openBot(const QString &botId)
{
    m_botId = botId;
    m_topicId.clear();
    m_newFrom.clear();
    m_openTabs.clear();
    loadLocal();
    loadTopicsFromDb();
    if (!m_allTopics.isEmpty()) {
        m_topicId = m_allTopics.first().value("id").toString();
        m_openTabs << m_topicId;
    }
    loadMessagesForTopic();
    syncFromSession();
    emit topicChanged();
    emit topicsChanged();
    emit tabsChanged();
    emit newFromChanged();
    emit partialChanged();
    emit statusChanged();
}

void ChatViewModel::closeBot()
{
    m_botId.clear();
    m_topicId.clear();
    m_allTopics.clear();
    m_openTabs.clear();
    m_messages->setRows({});
    m_pinned.clear();
    syncFromSession();
    emit topicChanged();
    emit topicsChanged();
    emit tabsChanged();
    emit pinnedChanged();
    emit partialChanged();
    emit statusChanged();
}

void ChatViewModel::newTopic()
{
    if (m_botId.isEmpty())
        return;
    const QString id = "top_" + QUuid::createUuid().toString(QUuid::WithoutBraces).remove('-');
    const qint64 ms = nowMs();
    QVariantMap t;
    t.insert("id", id);
    t.insert("title", QStringLiteral("Nova conversa"));
    t.insert("updatedMs", ms);
    t.insert("updated", chatRelativeTime(ms));
    m_allTopics.prepend(t);
    QJsonObject topicsObj = m_local.value("topics").toObject();
    QJsonArray arr = topicsObj.value(m_botId).toArray();
    QJsonObject lt;
    lt.insert("id", id);
    lt.insert("title", QStringLiteral("Nova conversa"));
    lt.insert("updatedMs", double(ms));
    arr.prepend(lt);
    topicsObj.insert(m_botId, arr);
    m_local.insert("topics", topicsObj);
    saveLocal();
    if (!m_openTabs.contains(id))
        m_openTabs << id;
    m_topicId = id;
    dbEnsureTopic(id, m_botId, QStringLiteral("Nova conversa"), ms);
    m_newFrom.clear();
    loadMessagesForTopic();
    syncFromSession();
    emit topicChanged();
    emit topicsChanged();
    emit tabsChanged();
    emit newFromChanged();
    emit partialChanged();
    emit statusChanged();
}

void ChatViewModel::newChat()
{
    newTopic();
}

void ChatViewModel::selectTopic(const QString &id)
{
    if (id.isEmpty() || id == m_topicId)
        return;
    bool found = false;
    for (const QVariantMap &t : m_allTopics)
        if (t.value("id").toString() == id) { found = true; break; }
    if (!found)
        return;
    m_topicId = id;
    if (!m_openTabs.contains(id))
        m_openTabs << id;
    loadMessagesForTopic();
    syncFromSession();
    emit topicChanged();
    emit tabsChanged();
    emit pinnedChanged();
    emit partialChanged();
    emit statusChanged();
}

void ChatViewModel::closeTab(const QString &id)
{
    const int idx = m_openTabs.indexOf(id);
    if (idx <= 0)
        return; // never close the main tab
    m_openTabs.removeAt(idx);
    if (m_topicId == id && !m_openTabs.isEmpty())
        selectTopic(m_openTabs.first());
    emit tabsChanged();
}

void ChatViewModel::syncFromSession()
{
    const QString key = m_botId + "|" + m_topicId;
    ChatSession *s = m_sessions.value(key);
    if (s) {
        m_acpPromptActive = s->promptActive;
        m_busy = s->busy;
        m_partial = s->partial;
        m_partialBlocks = m_markdown->blocks(m_partial);
        m_tools = s->tools;
        m_activity = s->activity;
        m_activityText = s->activityText;
        m_failure = s->failure;
        m_currentTool = s->currentTool;
        m_turnStarted = s->turnStarted;
        m_cardOpen = s->cardOpen;
    } else {
        m_acpPromptActive = false;
        m_busy = false;
        m_partial.clear();
        m_partialBlocks.clear();
        m_tools.clear();
        m_activity.clear();
        m_activityText.clear();
        m_failure.clear();
        m_currentTool.clear();
        m_turnStarted = 0;
        m_cardOpen = false;
    }
}

void ChatViewModel::setShown(bool shown)
{
    m_shown = shown;
}

void ChatViewModel::setNewFrom(const QString &v)
{
    if (m_newFrom == v) return;
    m_newFrom = v;
    emit newFromChanged();
}

void ChatViewModel::setWarming(bool v)
{
    if (m_warming == v) return;
    m_warming = v;
    emit warmingChanged();
}

void ChatViewModel::setCompactAt(int v)
{
    v = qBound(0, v, 100);
    if (m_compactAt == v) return;
    m_compactAt = v;
    emit contextChanged();
}

static QJsonObject rowToLocalJson(const QVariantMap &r)
{
    QJsonObject o;
    o.insert("messageId", r.value("messageId").toString());
    o.insert("kind", r.value("kind").toString());
    o.insert("text", r.value("text").toString());
    o.insert("options", QJsonArray::fromVariantList(r.value("options").toList()));
    { QString card = r.value("card").toString(); if (card.isEmpty()) card = QStringLiteral("open"); o.insert("card", card); }
    o.insert("answer", r.value("answer").toString());
    o.insert("cardKind", r.value("cardKind").toString());
    o.insert("subject", r.value("subject").toString());
    o.insert("mentions", QJsonArray::fromVariantList(r.value("mentions").toList()));
    o.insert("tools", QJsonArray::fromVariantList(r.value("tools").toList()));
    o.insert("attachments", QJsonArray::fromVariantList(r.value("attachments").toList()));
    o.insert("reply", QJsonObject::fromVariantMap(r.value("reply").toMap()));
    o.insert("held", r.value("held").toBool());
    o.insert("atMs", double(r.value("atMs").toLongLong()));
    return o;
}

static QString newMessageId()
{
    return "msg_" + QUuid::createUuid().toString(QUuid::WithoutBraces).remove('-');
}

static void saveCardOverride(QJsonObject &local, const QString &topicId, const QString &messageId, const QString &card, const QString &answer)
{
    QJsonObject cards = local.value("cards").toObject();
    QJsonObject topicCards = cards.value(topicId).toObject();
    QJsonObject ov;
    ov.insert("card", card);
    ov.insert("answer", answer);
    topicCards.insert(messageId, ov);
    cards.insert(topicId, topicCards);
    local.insert("cards", cards);
}

void ChatViewModel::enqueue(const QString &text, const QVariantList &mentions)
{
    startAgentTurn(text, mentions, {});
}

void ChatViewModel::sendWithFiles(const QString &text, const QVariantList &files, const QString &workdir, const QVariantList &mentions)
{
    Q_UNUSED(workdir);
    startAgentTurn(text, mentions, files);
}

void ChatViewModel::persistMessageRow(const QVariantMap &row, const QString &botId, const QString &topicId)
{
    Q_UNUSED(botId);
    QJsonObject messagesObj = m_local.value("messages").toObject();
    QJsonArray arr = messagesObj.value(topicId).toArray();
    arr.append(rowToLocalJson(row));
    messagesObj.insert(topicId, arr);
    m_local.insert("messages", messagesObj);
    saveLocal();
    dbSaveMessage(row, topicId);
}

void ChatViewModel::startAgentTurn(const QString &text, const QVariantList &mentions, const QVariantList &files)
{
    if (text.trimmed().isEmpty() || m_botId.isEmpty())
        return;
    if (m_topicId.isEmpty()) {
        newTopic();
        if (m_topicId.isEmpty())
            return;
    }
    const qint64 ms = nowMs();
    const QString id = newMessageId();
    const QString botId = m_botId;
    const QString topicId = m_topicId;
    const QString key = botId + "|" + topicId;

    // Rename a brand-new topic after its first message.
    for (QVariantMap &t : m_allTopics) {
        if (t.value("id").toString() == m_topicId && t.value("title").toString() == QLatin1String("Nova conversa")) {
            QString title = text.simplified();
            if (title.size() > 48)
                title = title.left(48) + QStringLiteral("…");
            t.insert("title", title);
            QJsonObject topicsObj = m_local.value("topics").toObject();
            QJsonArray arr = topicsObj.value(m_botId).toArray();
            for (int i = 0; i < arr.size(); ++i) {
                QJsonObject lt = arr.at(i).toObject();
                if (lt.value("id").toString() == m_topicId) {
                    lt.insert("title", title);
                    lt.insert("updatedMs", double(ms));
                    arr[i] = lt;
                }
            }
            topicsObj.insert(m_botId, arr);
            m_local.insert("topics", topicsObj);
            dbUpdateTopicTitle(m_topicId, title, ms);
            emit topicsChanged();
            emit tabsChanged();
            break;
        }
    }

    QVariantMap row = makeMessage(id, QStringLiteral("owner"), text, ms);
    row.insert("mentions", mentions);
    {
        QVariantList atts;
        const QString wd = cwdPath();
        for (const QVariant &fv : files) {
            QVariantMap fm = fv.toMap();
            const QString abs = fm.value("path").toString();
            if (abs.isEmpty())
                continue;
            QVariantMap a = fm;
            if (!wd.isEmpty()) {
                const QString rel = QDir(wd).relativeFilePath(abs);
                if (!rel.startsWith(".."))
                    a.insert("path", rel);
            }
            atts << a;
        }
        row.insert("attachments", atts);
    }
    m_messages->appendRow(row);
    {
        QString topicTitle = QStringLiteral("Nova conversa");
        for (const QVariantMap &t : m_allTopics)
            if (t.value("id").toString() == m_topicId) { topicTitle = t.value("title").toString(); break; }
        dbEnsureTopic(topicId, botId, topicTitle, ms);
        dbUpdateTopicTitle(topicId, topicTitle, ms);
        dbSaveMessage(row, topicId);
    }
    if (m_bots)
        m_bots->noteLocalMessage(botId, text, ms, false);

    QJsonObject messagesObj = m_local.value("messages").toObject();
    QJsonArray arr = messagesObj.value(topicId).toArray();
    arr.append(rowToLocalJson(row));
    messagesObj.insert(topicId, arr);
    m_local.insert("messages", messagesObj);
    saveLocal();

    ChatSession *s = m_sessions.value(key);
    if (!s) {
        s = new ChatSession;
        s->botId = botId;
        s->topicId = topicId;
        m_sessions.insert(key, s);
    }
    const bool needClient = !s->client || !s->client->isRunning();
    if (needClient) {
        if (s->client) {
            s->client->disconnect(this);
            if (s->client->isPromptActive())
                s->client->cancel();
            s->client->stopProcess();
            s->client->deleteLater();
            s->client = nullptr;
        }
        const QVariantMap bot = m_bots ? m_bots->bot(botId) : QVariantMap();
        const QString agent = bot.value("agent").toString();
        const QVariantMap launch = m_bots ? m_bots->launchFor(agent, botId) : QVariantMap();
        const QString program = launch.value("program").toString();
        if (program.isEmpty()) {
            finalizeSessionTurn(key, QStringLiteral("error"),
                                QStringLiteral("O agente %1 não está instalado neste computador.").arg(agent));
            return;
        }
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        const QString oldPath = env.value("PATH");
        env.insert("PATH", QStringLiteral("/opt/zabot/node/bin:%1/.local/bin:%2").arg(QDir::homePath(), oldPath));
        const QString envName = launch.value("envName").toString();
        const QString envValue = launch.value("envValue").toString();
        if (!envName.isEmpty() && !envValue.isEmpty())
            env.insert(envName, envValue);
        env.insert("TERM", "xterm-256color");
        const QString cwd = launch.value("cwd").toString();
        QDir().mkpath(cwd);
        const QString logDir = dataDir() + "/logs";
        QDir().mkpath(logDir);
        const QString logPath = logDir + "/clone-acp-" + botId + ".log";

        AcpClient *client = new AcpClient(this);
        s->client = client;
        connect(client, &AcpClient::chunk, this, [this, key](const QString &chunk) { onSessionChunk(key, chunk); });
        connect(client, &AcpClient::thought, this, [this, key](const QString &thought) { onSessionThought(key, thought); });
        connect(client, &AcpClient::toolCall, this, [this, key](const QVariantMap &tool) { onSessionToolCall(key, tool); });
        connect(client, &AcpClient::toolUpdate, this, [this, key](const QVariantMap &tool) { onSessionToolUpdate(key, tool); });
        connect(client, &AcpClient::permissionRequested, this, [this, key](qint64 requestId, const QVariantMap &request) {
            onSessionPermission(key, requestId, request);
        });
        connect(client, &AcpClient::promptFinished, this, [this, key](const QString &stopReason) {
            finalizeSessionTurn(key, stopReason);
        });
        connect(client, &AcpClient::failed, this, [this, key](const QString &message) {
            finalizeSessionTurn(key, QStringLiteral("error"), message);
        });
        connect(client, &AcpClient::sessionReady, this, [this, key, agent](const QString &sid) {
            ChatSession *cs = m_sessions.value(key);
            if (!cs)
                return;
            QJsonObject sessions = m_local.value("sessions").toObject();
            QJsonObject so;
            so.insert("agent", agent);
            so.insert("sessionId", sid);
            sessions.insert(cs->topicId, so);
            m_local.insert("sessions", sessions);
            saveLocal();
        });

        QString mode = QStringLiteral("default");
        QString approvalsMode = bot.value("approvalsMode").toString();
        if (approvalsMode.isEmpty()) approvalsMode = QStringLiteral("ask");
        if (approvalsMode == QLatin1String("auto") || approvalsMode == QLatin1String("allow"))
            mode = QStringLiteral("auto");
        QJsonArray mcpServers;
        if (m_connectors)
            mcpServers = QJsonArray::fromVariantList(m_connectors->mcpServersFor(botId));
        QString systemPrompt;
        {
            QString bname = bot.value("name").toString(); if (bname.isEmpty()) bname = botId;
            const QString btitle = bot.value("title").toString();
            const QString binstruction = bot.value("instruction").toString();
            systemPrompt = QStringLiteral("Você é o bot \"%1\"%2.\n\n## Função\n%3\n\n## O que você sabe\n")
                    .arg(bname, btitle.isEmpty() ? QString() : QStringLiteral(" — %1").arg(btitle),
                         binstruction.isEmpty() ? QStringLiteral("(sem instrução específica)") : binstruction);
            systemPrompt += QStringLiteral("- Nome: %1\n").arg(bname);
            if (!btitle.isEmpty())
                systemPrompt += QStringLiteral("- Apresentação: %1\n").arg(btitle);
            QString ins;
            if (m_knowledge)
                ins = m_knowledge->instructions(botId);
            if (!ins.trimmed().isEmpty())
                systemPrompt += QStringLiteral("- Instruções:\n%1\n").arg(ins);
            QStringList routineNames;
            if (m_routines) {
                for (const QVariant &rv : m_routines->forBot(botId))
                    routineNames << rv.toMap().value("title").toString();
            }
            systemPrompt += QStringLiteral("- Rotinas: %1\n").arg(routineNames.isEmpty() ? QStringLiteral("nenhuma") : routineNames.join(", "));
            QStringList connNames;
            for (const QJsonValue &cv : mcpServers) {
                const QString cid = cv.toObject().value("name").toString();
                connNames << (m_connectors ? m_connectors->nameOf(cid) : cid);
            }
            systemPrompt += QStringLiteral("- Conectores: %1\n").arg(connNames.isEmpty() ? QStringLiteral("nenhum") : connNames.join(", "));
            QStringList skillNames;
            for (const QVariant &sv : bot.value("skills").toList())
                skillNames << sv.toString();
            systemPrompt += QStringLiteral("- Habilidades: %1\n").arg(skillNames.isEmpty() ? QStringLiteral("nenhuma") : skillNames.join(", "));
            systemPrompt += QStringLiteral("\n## Agora\n%1, fuso %2.\n")
                    .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")),
                         bot.value("timezone").toString().isEmpty() ? QStringLiteral("UTC") : bot.value("timezone").toString());
        }
        if (m_browsers && agent == QLatin1String("claude-code")) {
            client->setAcpMcpTools(QStringLiteral("hub"), browserToolSchemas());
            QPointer<AcpClient> guard(client);
            connect(client, &AcpClient::mcpToolCall, this,
                    [this, guard, botId](const QString &token, const QString &name, const QJsonObject &args) {
                if (!guard)
                    return;
                if (!m_browsers) {
                    guard->completeMcpToolCall(token, false, QStringLiteral("O navegador do zabot não está disponível."));
                    return;
                }
                m_browsers->request(botId, name, args,
                                    [guard, token](bool ok, const QString &text, const QByteArray &png) {
                    if (guard)
                        guard->completeMcpToolCall(token, ok, text, png);
                });
            });
        }
        QString resumeId;
        const QJsonObject savedSession = m_local.value("sessions").toObject().value(topicId).toObject();
        if (savedSession.value("agent").toString() == agent)
            resumeId = savedSession.value("sessionId").toString();
        client->connectSession(cwd, bot.value("model").toString(), bot.value("effort").toString(), mode,
                               mcpServers, systemPrompt, resumeId);
        client->start(program, launch.value("args").toStringList(), cwd, env, logPath);
    }

    s = m_sessions.value(key);
    if (!s)
        return;
    s->busy = true;
    s->promptActive = true;
    s->partial.clear();
    s->tools.clear();
    s->activity = QStringLiteral("thinking");
    s->activityText = QStringLiteral("Pensando no assunto…");
    s->turnStarted = double(nowMs());
    s->failure.clear();
    s->currentTool.clear();
    bool pendingHere = false;
    for (const PendingPermission &pp : m_permissions)
        if (pp.key == key) { pendingHere = true; break; }
    s->cardOpen = pendingHere;

    QJsonArray blocks;
    QJsonObject tb;
    tb.insert("type", "text");
    tb.insert("text", text);
    blocks.append(tb);
    for (const QVariant &fv : files) {
        QVariantMap fm = fv.toMap();
        QString path = fm.value("path").toString();
        if (path.isEmpty())
            path = fv.toString();
        if (path.isEmpty())
            continue;
        if (!path.startsWith('/'))
            path = cwdPath() + "/" + path;
        if (fm.value("image").toBool()) {
            QFile f(path);
            if (f.open(QIODevice::ReadOnly)) {
                QJsonObject ib;
                ib.insert("type", "image");
                ib.insert("data", QString::fromLatin1(f.readAll().toBase64()));
                QString mime = fm.value("mime").toString();
                if (mime.isEmpty()) {
                    const QString suf = QFileInfo(path).suffix().toLower();
                    mime = suf == "jpg" || suf == "jpeg" ? "image/jpeg" : suf == "gif" ? "image/gif" : suf == "webp" ? "image/webp" : "image/png";
                }
                ib.insert("mimeType", mime);
                blocks.append(ib);
            }
        } else {
            QJsonObject rl;
            rl.insert("type", "resource_link");
            rl.insert("uri", QUrl::fromLocalFile(path).toString());
            rl.insert("name", fm.value("name", QFileInfo(path).fileName()).toString());
            blocks.append(rl);
        }
    }
    if (s->client)
        s->client->prompt(blocks);
    else
        finalizeSessionTurn(key, QStringLiteral("error"), QStringLiteral("Falha ao iniciar o agente."));
    if (key == m_botId + "|" + m_topicId) {
        syncFromSession();
        emit statusChanged();
        emit partialChanged();
        updateContextMetrics();
    }
}

void ChatViewModel::stop()
{
    ChatSession *s = m_sessions.value(m_botId + "|" + m_topicId);
    if (!s)
        return;
    if (s->client && s->promptActive) {
        s->client->cancel();
        return;
    }
    if (s->busy) {
        s->busy = false;
        s->activity.clear();
        s->activityText.clear();
        if (s == m_sessions.value(m_botId + "|" + m_topicId)) {
            syncFromSession();
            emit statusChanged();
        }
    }
}

void ChatViewModel::stopTopic(const QString &topicId)
{
    for (ChatSession *s : m_sessions) {
        if (s->topicId == topicId && s->client && s->promptActive) {
            s->client->cancel();
        }
    }
}

QVariantList ChatViewModel::activeSessions() const
{
    QVariantList out;
    for (ChatSession *s : m_sessions) {
        if (!s || !s->busy)
            continue;
        QVariantMap m;
        m.insert("botId", s->botId);
        m.insert("topicId", s->topicId);
        m.insert("title", s->botId);
        for (const QVariantMap &t : m_allTopics) {
            if (t.value("id").toString() == s->topicId) {
                m.insert("title", t.value("title").toString());
                break;
            }
        }
        m.insert("activity", s->activity);
        m.insert("waiting", s->cardOpen || s->activity == QLatin1String("awaiting_approval"));
        m.insert("since", s->turnStarted);
        m.insert("tool", s->currentTool);
        out << m;
    }
    return out;
}

void ChatViewModel::answer(const QString &messageId, int index)
{
    const QVariantMap row = m_messages->lastOf(QStringLiteral("card"));
    Q_UNUSED(row);
    // Find the card by id.
    for (const QVariantMap &r : m_messages->rows()) {
        if (r.value("messageId").toString() != messageId)
            continue;
        const QVariantList opts = r.value("options").toList();
        if (index < 0 || index >= opts.size())
            return;
        const QString label = opts.at(index).toMap().value("label").toString();
        m_messages->updateRow(messageId, { { "card", "answered" }, { "answer", label } });
        saveCardOverride(m_local, m_topicId, messageId, QStringLiteral("answered"), label);
        saveLocal();
        dbUpdateCard(messageId, QStringLiteral("answered"), label);
        // Persist in local messages if it is a local row.
        QJsonObject messagesObj = m_local.value("messages").toObject();
        QJsonArray arr = messagesObj.value(m_topicId).toArray();
        for (int i = 0; i < arr.size(); ++i) {
            QJsonObject o = arr.at(i).toObject();
            if (o.value("messageId").toString() == messageId) {
                o.insert("card", "answered");
                o.insert("answer", label);
                arr[i] = o;
            }
        }
        messagesObj.insert(m_topicId, arr);
        m_local.insert("messages", messagesObj);
        saveLocal();
        enqueue(label, {});
        return;
    }
}

void ChatViewModel::skip(const QString &messageId)
{
    m_messages->updateRow(messageId, { { "card", "skipped" } });
    saveCardOverride(m_local, m_topicId, messageId, QStringLiteral("skipped"), QString());
    saveLocal();
    dbUpdateCard(messageId, QStringLiteral("skipped"), QString());
    QJsonObject messagesObj = m_local.value("messages").toObject();
    QJsonArray arr = messagesObj.value(m_topicId).toArray();
    for (int i = 0; i < arr.size(); ++i) {
        QJsonObject o = arr.at(i).toObject();
        if (o.value("messageId").toString() == messageId) {
            o.insert("card", "skipped");
            arr[i] = o;
        }
    }
    messagesObj.insert(m_topicId, arr);
    m_local.insert("messages", messagesObj);
    saveLocal();
    emit statusChanged();
}

void ChatViewModel::resolveApp(const QString &messageId, bool accepted)
{
    const QString card = accepted ? QStringLiteral("answered") : QStringLiteral("skipped");
    m_messages->updateRow(messageId, { { "card", card } });
    saveCardOverride(m_local, m_topicId, messageId, card, QString());
    saveLocal();
    dbUpdateCard(messageId, card, QString());
}

void ChatViewModel::pin(const QString &messageId, bool pinned)
{
    QJsonObject pinnedObj = m_local.value("pinned").toObject();
    QJsonArray arr = pinnedObj.value(m_topicId).toArray();
    QStringList ids;
    for (const QJsonValue &v : arr)
        if (v.toString() != messageId) ids << v.toString();
    if (pinned) ids << messageId;
    pinnedObj.insert(m_topicId, QJsonArray::fromStringList(ids));
    m_local.insert("pinned", pinnedObj);
    saveLocal();
    dbUpdatePinned(messageId, pinned);
    m_messages->updateRow(messageId, { { "pinned", pinned } });
    recomputePinned();
}

void ChatViewModel::branchFrom(const QString &messageId)
{
    Q_UNUSED(messageId);
    newTopic();
}

void ChatViewModel::reveal(const QString &messageId)
{
    emit revealRequested(messageId);
}

QVariantMap ChatViewModel::fileInfo(const QString &url) const
{
    QVariantMap out;
    QString path = url;
    if (path.startsWith("file://"))
        path = QUrl(path).toLocalFile();
    const QFileInfo fi(path);
    if (!fi.exists())
        return out;
    const qint64 bytes = fi.size();
    QString sizeText;
    if (bytes < 1024) sizeText = QStringLiteral("%1 B").arg(bytes);
    else if (bytes < 1024 * 1024) sizeText = QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    else sizeText = QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
    const QString suffix = fi.suffix().toLower();
    const bool image = QStringList({ "png", "jpg", "jpeg", "gif", "webp", "bmp", "svg" }).contains(suffix);
    out.insert("path", fi.absoluteFilePath());
    out.insert("name", fi.fileName());
    out.insert("size", sizeText);
    out.insert("image", image);
    out.insert("url", QUrl::fromLocalFile(fi.absoluteFilePath()).toString());
    return out;
}

void ChatViewModel::pasteImage() {}
QString ChatViewModel::saveAttachment(const QString &sha256, const QString &selectedFile)
{
    Q_UNUSED(sha256);
    QTimer::singleShot(0, this, [this, selectedFile]() { emit attachmentReady(selectedFile); });
    return selectedFile;
}
void ChatViewModel::openAttachment(const QString &sha256, const QString &name)
{
    Q_UNUSED(sha256); Q_UNUSED(name);
}
void ChatViewModel::cancelRequest(const QString &id) { Q_UNUSED(id); }

void ChatViewModel::steerQueued(const QString &id) { unqueue(id); }
void ChatViewModel::unqueue(const QString &id)
{
    for (int i = 0; i < m_queue.size(); ++i) {
        if (m_queue.at(i).toMap().value("id").toString() == id) {
            m_queue.removeAt(i);
            emit queueChanged();
            return;
        }
    }
}
void ChatViewModel::moveQueued(const QString &id, int position)
{
    for (int i = 0; i < m_queue.size(); ++i) {
        if (m_queue.at(i).toMap().value("id").toString() == id) {
            const QVariant item = m_queue.takeAt(i);
            m_queue.insert(qBound(0, position, m_queue.size()), item);
            emit queueChanged();
            return;
        }
    }
}
void ChatViewModel::pauseQueue() { m_queuePaused = true; emit queueChanged(); }
void ChatViewModel::takeQueued(const QString &id) { unqueue(id); }
void ChatViewModel::resumeQueue() { m_queuePaused = false; emit queueChanged(); }

void ChatViewModel::dismissAside()
{
    m_asideState.clear(); m_asideQuestion.clear(); m_asideAnswer.clear();
    emit asideChanged();
}
void ChatViewModel::askAside(const QString &text)
{
    m_asideState = "done";
    m_asideQuestion = text;
    m_asideAnswer = QStringLiteral("Pergunta registrada; nenhum runtime conectado neste build.");
    emit asideChanged();
}
void ChatViewModel::warm() {}

void ChatViewModel::saveDraft(const QString &text, const QVariantList &mentions)
{
    Q_UNUSED(mentions);
    QJsonObject drafts = m_local.value("drafts").toObject();
    if (text.isEmpty())
        drafts.remove(m_botId);
    else
        drafts.insert(m_botId, text);
    m_local.insert("drafts", drafts);
    saveLocal();
}

QString ChatViewModel::draft() const
{
    return m_local.value("drafts").toObject().value(m_botId).toString();
}

void ChatViewModel::compactNow()
{
    ChatSession *s = m_sessions.value(m_botId + "|" + m_topicId);
    if (s && (s->busy || s->promptActive))
        return;
    if (s && s->client) {
        s->client->disconnect(this);
        s->client->stopProcess();
        s->client->deleteLater();
        s->client = nullptr;
    }
    QJsonObject sessions = m_local.value("sessions").toObject();
    sessions.remove(m_topicId);
    m_local.insert("sessions", sessions);
    saveLocal();
    ++m_compactions;
    updateContextMetrics();
    emit statusChanged();
}

ChatViewModel::~ChatViewModel()
{
    const auto sessions = m_sessions;
    for (ChatSession *s : sessions) {
        if (!s)
            continue;
        if (s->client) {
            s->client->disconnect(this);
            if (s->client->isPromptActive())
                s->client->cancel();
            s->client->stopProcess();
        }
        delete s;
    }
    m_sessions.clear();
}

QString ChatViewModel::cwdPath() const
{
    return m_bots ? m_bots->workdirPath(m_botId) : QString();
}

void ChatViewModel::onSessionChunk(const QString &key, const QString &text)
{
    ChatSession *s = m_sessions.value(key);
    if (!s || !s->promptActive)
        return;
    s->partial += text;
    if (key == m_botId + "|" + m_topicId) {
        m_partial = s->partial;
        m_partialBlocks = m_markdown->blocks(m_partial);
        emit partialChanged();
    }
}

void ChatViewModel::onSessionThought(const QString &key, const QString &text)
{
    Q_UNUSED(text);
    ChatSession *s = m_sessions.value(key);
    if (!s || !s->promptActive)
        return;
    if (s->activity != QLatin1String("awaiting_approval")) {
        s->activityText = QStringLiteral("Pensando no assunto…");
        if (key == m_botId + "|" + m_topicId) {
            m_activityText = s->activityText;
            emit statusChanged();
        }
    }
}

void ChatViewModel::onSessionToolCall(const QString &key, const QVariantMap &tool)
{
    ChatSession *s = m_sessions.value(key);
    if (!s || !s->promptActive)
        return;
    const QString id = tool.value("id").toString();
    bool found = false;
    for (int i = 0; i < s->tools.size(); ++i) {
        if (s->tools.at(i).toMap().value("id").toString() == id) {
            QVariantMap merged = s->tools.at(i).toMap();
            for (auto it = tool.begin(); it != tool.end(); ++it)
                if (it.value().isValid() && !it.value().isNull())
                    merged.insert(it.key(), it.value());
            s->tools[i] = merged;
            found = true;
            break;
        }
    }
    if (!found)
        s->tools.append(tool);
    s->currentTool = tool.value("title").toString();
    if (s->activity != QLatin1String("awaiting_approval"))
        s->activityText = QStringLiteral("Usando ferramentas…");
    if (key == m_botId + "|" + m_topicId) {
        m_tools = s->tools;
        m_currentTool = s->currentTool;
        m_activityText = s->activityText;
        emit statusChanged();
    }
}

void ChatViewModel::onSessionToolUpdate(const QString &key, const QVariantMap &tool)
{
    ChatSession *s = m_sessions.value(key);
    if (!s || !s->promptActive)
        return;
    const QString id = tool.value("id").toString();
    for (int i = 0; i < s->tools.size(); ++i) {
        if (s->tools.at(i).toMap().value("id").toString() == id) {
            QVariantMap merged = s->tools.at(i).toMap();
            for (auto it = tool.begin(); it != tool.end(); ++it)
                if (it.value().isValid() && !it.value().isNull())
                    merged.insert(it.key(), it.value());
            s->tools[i] = merged;
            break;
        }
    }
    if (key == m_botId + "|" + m_topicId) {
        m_tools = s->tools;
        emit statusChanged();
    }
}

void ChatViewModel::onSessionPermission(const QString &key, qint64 requestId, const QVariantMap &request)
{
    ChatSession *s = m_sessions.value(key);
    if (!m_approvals || !s || !s->client)
        return;
    const QVariantMap toolCall = request.value("toolCall").toMap();
    const QVariantList options = request.value("options").toList();
    const QString approvalId = "appr_" + QUuid::createUuid().toString(QUuid::WithoutBraces).remove('-');
    QString title = toolCall.value("title").toString();
    if (title.isEmpty())
        title = QStringLiteral("Usar ferramenta");
    QString target;
    const QVariantMap rawInput = toolCall.value("rawInput").toMap();
    if (!rawInput.isEmpty()) {
        if (rawInput.contains("command"))
            target = rawInput.value("command").toString();
        else if (rawInput.contains("file_path"))
            target = rawInput.value("file_path").toString();
        else if (rawInput.contains("path"))
            target = rawInput.value("path").toString();
        else if (rawInput.contains("url"))
            target = rawInput.value("url").toString();
        else
            target = QString::fromUtf8(QJsonDocument::fromVariant(rawInput).toJson(QJsonDocument::Compact)).left(300);
    }
    QString topicTitle;
    for (const QVariantMap &t : m_allTopics) {
        if (t.value("id").toString() == s->topicId) {
            topicTitle = t.value("title").toString();
            break;
        }
    }
    QVariantMap approval;
    approval.insert("id", approvalId);
    approval.insert("approvalId", approvalId);
    approval.insert("bot", s->botId);
    approval.insert("topic", s->topicId);
    approval.insert("topicTitle", topicTitle);
    approval.insert("title", title);
    approval.insert("target", target);
    approval.insert("detail", toolCall.value("kind").toString());
    approval.insert("irreversible", false);
    approval.insert("scopes", QVariantList());
    PendingPermission p;
    p.client = s->client;
    p.requestId = requestId;
    p.options = options;
    p.key = key;
    m_permissions.insert(approvalId, p);
    m_approvals->addPending(approval);
    s->cardOpen = true;
    s->activity = QStringLiteral("awaiting_approval");
    s->activityText = QStringLiteral("Aguardando sua aprovação");
    if (key == m_botId + "|" + m_topicId) {
        syncFromSession();
        emit statusChanged();
    }
}

void ChatViewModel::onApprovalApproved(const QString &id, const QString &scope)
{
    Q_UNUSED(scope);
    if (!m_permissions.contains(id))
        return;
    const PendingPermission p = m_permissions.take(id);
    QString optionId;
    for (const QVariant &ov : p.options) {
        const QVariantMap o = ov.toMap();
        if (o.value("kind").toString() == QLatin1String("allow_once")) {
            optionId = o.value("optionId").toString();
            break;
        }
    }
    if (optionId.isEmpty()) {
        for (const QVariant &ov : p.options) {
            const QVariantMap o = ov.toMap();
            if (o.value("kind").toString().startsWith("allow")) {
                optionId = o.value("optionId").toString();
                break;
            }
        }
    }
    if (optionId.isEmpty() && !p.options.isEmpty())
        optionId = p.options.first().toMap().value("optionId").toString();
    if (p.client)
        p.client->replyPermission(p.requestId, optionId, false);
    ChatSession *s = m_sessions.value(p.key);
    if (s) {
        bool pendingHere = false;
        for (const PendingPermission &pp : m_permissions)
            if (pp.key == p.key) { pendingHere = true; break; }
        s->cardOpen = pendingHere;
        if (!pendingHere && s->promptActive) {
            s->activity = QStringLiteral("in_turn");
            s->activityText = QStringLiteral("Pensando no assunto…");
        }
        if (p.key == m_botId + "|" + m_topicId) {
            syncFromSession();
            emit statusChanged();
        }
    }
}

void ChatViewModel::onApprovalDenied(const QString &id)
{
    if (!m_permissions.contains(id))
        return;
    const PendingPermission p = m_permissions.take(id);
    QString optionId;
    for (const QVariant &ov : p.options) {
        const QVariantMap o = ov.toMap();
        if (o.value("kind").toString() == QLatin1String("reject_once")) {
            optionId = o.value("optionId").toString();
            break;
        }
    }
    if (optionId.isEmpty()) {
        for (const QVariant &ov : p.options) {
            const QVariantMap o = ov.toMap();
            if (o.value("kind").toString().startsWith("reject")) {
                optionId = o.value("optionId").toString();
                break;
            }
        }
    }
    if (p.client) {
        if (optionId.isEmpty())
            p.client->replyPermission(p.requestId, QString(), true);
        else
            p.client->replyPermission(p.requestId, optionId, false);
    }
    ChatSession *s = m_sessions.value(p.key);
    if (s) {
        bool pendingHere = false;
        for (const PendingPermission &pp : m_permissions)
            if (pp.key == p.key) { pendingHere = true; break; }
        s->cardOpen = pendingHere;
        if (!pendingHere && s->promptActive) {
            s->activity = QStringLiteral("in_turn");
            s->activityText = QStringLiteral("Pensando no assunto…");
        }
        if (p.key == m_botId + "|" + m_topicId) {
            syncFromSession();
            emit statusChanged();
        }
    }
}

void ChatViewModel::finalizeSessionTurn(const QString &key, const QString &stopReason, const QString &failureMessage)
{
    Q_UNUSED(stopReason);
    ChatSession *s = m_sessions.value(key);
    if (!s)
        return;
    s->promptActive = false;
    s->busy = false;
    s->turnStarted = 0;
    s->activityText.clear();
    s->currentTool.clear();
    const QString text = s->partial;
    const QVariantList tools = s->tools;
    s->partial.clear();
    s->tools.clear();
    if (!failureMessage.isEmpty()) {
        s->activity = QStringLiteral("failed");
        s->failure = failureMessage;
    } else {
        s->activity = QStringLiteral("idle");
        s->failure.clear();
        if (!text.trimmed().isEmpty() || !tools.isEmpty()) {
            const qint64 ms = nowMs();
            const QString mid = newMessageId();
            QVariantMap row = makeMessage(mid, QStringLiteral("bot"), text, ms);
            row.insert("tools", tools);
            row.insert("blocks", m_markdown->blocks(text));
            const bool isCurrentTopic = key == m_botId + "|" + m_topicId;
            if (isCurrentTopic)
                m_messages->appendRow(row);
            persistMessageRow(row, s->botId, s->topicId);
            if (m_bots) {
                const bool isCurrent = isCurrentTopic && m_bots->current() == s->botId;
                m_bots->noteLocalMessage(s->botId, text, ms, !isCurrent);
            }
        }
    }
    bool pendingHere = false;
    for (const PendingPermission &pp : m_permissions)
        if (pp.key == key) { pendingHere = true; break; }
    s->cardOpen = pendingHere;
    if (key == m_botId + "|" + m_topicId) {
        syncFromSession();
        updateContextMetrics();
        emit partialChanged();
        emit statusChanged();
    }
}

// ===========================================================================
// TerminalView
// ===========================================================================
TerminalView::TerminalView(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setFlag(ItemIsFocusScope, false);
    setAcceptedMouseButtons(Qt::LeftButton);
    setFocus(true);
}

void TerminalView::setSource(QObject *v)
{
    if (m_source == v)
        return;
    if (m_source)
        m_source->disconnect(this);
    m_source = v;
    if (m_source) {
        connect(m_source, SIGNAL(dataChanged(QString)), this, SLOT(onSourceData(QString)));
        connect(m_source, SIGNAL(closed(QString)), this, SLOT(onSourceClosed(QString)));
    }
    refreshRaw();
    emit changed();
}

void TerminalView::setConsoleId(const QString &v)
{
    if (m_consoleId == v)
        return;
    m_consoleId = v;
    m_scroll = 0;
    refreshRaw();
    emit changed();
}

void TerminalView::onSourceData(const QString &id)
{
    if (id != m_consoleId || !m_source)
        return;
    QString text;
    if (QMetaObject::invokeMethod(m_source, "text", Q_RETURN_ARG(QString, text), Q_ARG(QString, id))) {
        const bool grew = text.size() > m_raw.size();
        const QString added = grew ? text.mid(m_raw.size()) : QString();
        m_raw = text;
        rebuildLines();
        if (grew && added.contains(QChar(0x07)))
            emit bell();
        update();
    }
}

void TerminalView::onSourceClosed(const QString &id)
{
    if (id == m_consoleId) {
        m_raw.clear();
        m_lines.clear();
        update();
    }
}

void TerminalView::refreshRaw()
{
    m_raw.clear();
    if (m_source && !m_consoleId.isEmpty()) {
        QString text;
        if (QMetaObject::invokeMethod(m_source, "text", Q_RETURN_ARG(QString, text), Q_ARG(QString, m_consoleId))) {
            m_raw = text;
            if (m_raw.contains(QChar(0x07)))
                emit bell();
        }
    }
    rebuildLines();
    update();
}

void TerminalView::rebuildLines()
{
    m_lines.clear();
    QString raw = m_raw;
    QStringList lines;
    QString cur;
    int col = 0;
    auto put = [&](QChar ch) {
        while (cur.size() < col)
            cur += ' ';
        if (col < cur.size())
            cur[col] = ch;
        else
            cur += ch;
        ++col;
    };
    auto newLine = [&]() {
        lines << cur;
        cur.clear();
        col = 0;
    };
    for (int i = 0; i < raw.size(); ++i) {
        const QChar ch = raw.at(i);
        if (ch == QChar(0x1b)) {
            if (i + 1 < raw.size() && raw.at(i + 1) == '[') {
                i += 2;
                while (i < raw.size() && !(raw.at(i) >= '@' && raw.at(i) <= '~'))
                    ++i;
                // Basic erase-line / erase-display handling.
                if (i < raw.size()) {
                    const QChar final = raw.at(i);
                    if (final == 'K' && !cur.isEmpty()) {
                        cur = cur.left(col);
                    } else if (final == 'J') {
                        newLine();
                    }
                }
                continue;
            }
            if (i + 1 < raw.size() && raw.at(i + 1) == ']') {
                // OSC sequence terminated by BEL or ST.
                i += 2;
                while (i < raw.size() && raw.at(i) != QChar(0x07) && raw.at(i) != QChar(0x1b))
                    ++i;
                if (i < raw.size() && raw.at(i) == QChar(0x1b) && i + 1 < raw.size() && raw.at(i + 1) == '\\')
                    ++i;
                continue;
            }
            ++i;
            continue;
        }
        if (ch == '\r') { col = 0; continue; }
        if (ch == '\n') { newLine(); continue; }
        if (ch == '\b') { if (col > 0) --col; continue; }
        if (ch == '\t') { col = ((col / 8) + 1) * 8; continue; }
        if (ch.unicode() < 32)
            continue;
        put(ch);
    }
    if (!cur.isEmpty() || lines.isEmpty())
        lines << cur;
    while (lines.size() > 3000)
        lines.removeFirst();
    m_lines = lines;
    if (m_scroll > m_lines.size())
        m_scroll = m_lines.size();
}

QStringList TerminalView::wrappedLines(int columns) const
{
    if (columns < 10)
        columns = 10;
    QStringList out;
    for (const QString &line : m_lines) {
        if (line.size() <= columns) {
            out << line;
            continue;
        }
        for (int i = 0; i < line.size(); i += columns)
            out << line.mid(i, columns);
    }
    if (out.isEmpty())
        out << QString();
    return out;
}

void TerminalView::paint(QPainter *painter)
{
    painter->fillRect(QRectF(0, 0, width(), height()), m_background);
    QFont font(QStringLiteral("monospace"));
    font.setStyleHint(QFont::Monospace);
    font.setPixelSize(qMax(6, m_fontSize));
    painter->setFont(font);
    painter->setPen(m_foreground);
    const QFontMetrics fm(font);
    const int charW = qMax(6, fm.horizontalAdvance('M'));
    const int lineH = qMax(10, fm.height());
    const int columns = qMax(10, int(width() - 8) / charW);
    const int rows = qMax(1, int(height() - 8) / lineH);
    QStringList wl = wrappedLines(columns);
    if (m_scroll > wl.size())
        m_scroll = wl.size();
    const int end = wl.size() - m_scroll;
    const int start = qMax(0, end - rows);
    int y = 4 + fm.ascent();
    for (int i = start; i < end; ++i) {
        painter->drawText(4, y, wl.at(i));
        y += lineH;
    }
}

int TerminalView::columns() const
{
    QFont font(QStringLiteral("monospace"));
    font.setStyleHint(QFont::Monospace);
    font.setPixelSize(qMax(6, m_fontSize));
    const QFontMetrics fm(font);
    return qMax(10, int(width() - 8) / qMax(6, fm.horizontalAdvance('M')));
}

int TerminalView::lines() const
{
    QFont font(QStringLiteral("monospace"));
    font.setStyleHint(QFont::Monospace);
    font.setPixelSize(qMax(6, m_fontSize));
    const QFontMetrics fm(font);
    return qMax(2, int(height() - 8) / qMax(10, fm.height()));
}

void TerminalView::sendInput(const QString &data)
{
    if (m_source && !m_consoleId.isEmpty())
        QMetaObject::invokeMethod(m_source, "sendText", Q_ARG(QString, m_consoleId), Q_ARG(QString, data));
}

void TerminalView::keyPressEvent(QKeyEvent *event)
{
    const int key = event->key();
    QString data;
    if (event->modifiers() & Qt::ControlModifier) {
        if (key >= Qt::Key_A && key <= Qt::Key_Z)
            data = QString(QChar(key - Qt::Key_A + 1));
        else
            data = event->text();
    } else {
        switch (key) {
        case Qt::Key_Return:
        case Qt::Key_Enter: data = QStringLiteral("\r"); break;
        case Qt::Key_Backspace: data = QStringLiteral("\x7f"); break;
        case Qt::Key_Tab: data = QStringLiteral("\t"); break;
        case Qt::Key_Escape: data = QStringLiteral("\x1b"); break;
        case Qt::Key_Up: data = QStringLiteral("\x1b[A"); break;
        case Qt::Key_Down: data = QStringLiteral("\x1b[B"); break;
        case Qt::Key_Right: data = QStringLiteral("\x1b[C"); break;
        case Qt::Key_Left: data = QStringLiteral("\x1b[D"); break;
        case Qt::Key_Home: data = QStringLiteral("\x1b[H"); break;
        case Qt::Key_End: data = QStringLiteral("\x1b[F"); break;
        case Qt::Key_PageUp: data = QStringLiteral("\x1b[5~"); break;
        case Qt::Key_PageDown: data = QStringLiteral("\x1b[6~"); break;
        default: data = event->text(); break;
        }
    }
    if (!data.isEmpty()) {
        sendInput(data);
        m_scroll = 0;
        update();
    }
    event->accept();
}

void TerminalView::wheelEvent(QWheelEvent *event)
{
    QFont font(QStringLiteral("monospace"));
    font.setPixelSize(qMax(6, m_fontSize));
    const QFontMetrics fm(font);
    const int rows = qMax(1, int(height() - 8) / qMax(10, fm.height()));
    const int delta = event->angleDelta().y() > 0 ? 3 : -3;
    m_scroll = qBound(0, m_scroll + delta, qMax(0, m_lines.size() - rows));
    update();
    event->accept();
}

void TerminalView::mousePressEvent(QMouseEvent *event)
{
    forceActiveFocus();
    event->accept();
}

void TerminalView::copy()
{
    QFont font(QStringLiteral("monospace"));
    font.setPixelSize(qMax(6, m_fontSize));
    const QFontMetrics fm(font);
    const int charW = qMax(6, fm.horizontalAdvance('M'));
    const int columns = qMax(10, int(width() - 8) / charW);
    const QStringList wl = wrappedLines(columns);
    if (auto *cb = QGuiApplication::clipboard())
        cb->setText(wl.join('\n'));
}

void TerminalView::scrollToBottom()
{
    m_scroll = 0;
    update();
}

} // namespace zabot
