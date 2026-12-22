#pragma once

#include <QAbstractListModel>
#include <QProcess>
#include <QSocketNotifier>
class QTcpServer;
class QNetworkAccessManager;
#include <QDateTime>
#include <QNetworkAccessManager>
#include <QTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <functional>

namespace zabot {

namespace core { class CoreApi; }
class BotsViewModel;
class KnowledgeViewModel;
class ChatViewModel;
class AcpClient;
class RuntimesViewModel;

// ---------------------------------------------------------------------------
// Connectors
// ---------------------------------------------------------------------------
class ConnectorsViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool durable READ durable CONSTANT)
public:
    explicit ConnectorsViewModel(QObject *parent = nullptr);
    int revision() const { return m_revision; }
    bool available() const { return true; }
    bool durable() const { return true; }

    Q_INVOKABLE QVariantList all();
    Q_INVOKABLE QVariantMap connector(const QString &id);
    Q_INVOKABLE void connectTo(const QString &id, const QVariantMap &values, const QString &access);
    Q_INVOKABLE void copy(const QString &text);
    Q_INVOKABLE void setEnabled(const QString &id, bool enabled);
    Q_INVOKABLE void setAccess(const QString &id, const QString &access);
    Q_INVOKABLE void setAgent(const QString &id, const QString &botId, bool on);
    Q_INVOKABLE void approvePending(const QString &id);
    Q_INVOKABLE void open(const QString &url);
    Q_INVOKABLE void disconnectFrom(const QString &id);
    Q_INVOKABLE void removeCustom(const QString &id);
    Q_INVOKABLE void beginLogin(const QString &id, const QString &access);
    Q_INVOKABLE void cancelLogin(const QString &id);
    Q_INVOKABLE void openLogin(const QString &id);
    Q_INVOKABLE void finishLogin(const QString &id, const QString &code);
    Q_INVOKABLE void cliConnect(const QString &id, const QString &access);
    Q_INVOKABLE void cliLogin(const QString &id, const QString &access);
    Q_INVOKABLE void cliCancel();
    Q_INVOKABLE void addCustom(const QVariantMap &spec);
    Q_INVOKABLE QVariantList mcpServersFor(const QString &botId);
    QString nameOf(const QString &id) const;
    // For the connector gate (ADR-0021): the manifest rules and the access the owner chose.
    QJsonObject manifest(const QString &id) const;
    QString accessOf(const QString &id) const;

signals:
    void revisionChanged();
    void changed();
    void failed(const QString &message = QString());
    void notice(const QString &message);
    void pendingApproved(const QString &id);
    void connected(const QString &id);
    void loginChanged(const QString &id);
    void cliState(const QString &id, const QString &state, const QString &code, const QString &url);
    void customAdded(const QString &id);
    void customRemoved(const QString &id);

private:
    void load();
    QVariantMap buildInfo(const QJsonObject &manifest) const;
    void saveState();
    void saveCustom();

    void startOAuth(const QString &id, const QString &access);
    void completeOAuth(const QString &id, const QString &code, const QString &error);
    void failOAuth(const QString &id, const QString &message);
    QJsonObject httpGetJson(const QString &url, QByteArray *rawOut = nullptr, int *statusOut = nullptr);
    QJsonObject httpPostJson(const QString &url, const QByteArray &body, const QByteArray &contentType,
                             QByteArray *rawOut = nullptr, int *statusOut = nullptr);

    QList<QJsonObject> m_manifests;
    QJsonObject m_state;
    QJsonObject m_origState;
    QJsonObject m_secrets;
    QJsonObject m_login;
    int m_revision = 0;
    QString m_statePath;
    QString m_origStatePath;
    QString m_secretsPath;
    QString m_customPath;
    // Pending OAuth (one flow at a time).
    QTcpServer *m_oauthServer = nullptr;
    QString m_oauthId, m_oauthAccess, m_oauthVerifier, m_oauthClientId, m_oauthRedirect,
            m_oauthResource, m_oauthTokenEndpoint, m_oauthRefresh, m_oauthRevoke, m_oauthState;
};

// ---------------------------------------------------------------------------
// Setup (install/login accounts for agent CLIs)
// ---------------------------------------------------------------------------
class SetupViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
public:
    explicit SetupViewModel(QObject *parent = nullptr);
    void setRuntimes(RuntimesViewModel *runtimes);
    bool available() const { return true; }
    Q_INVOKABLE QVariantMap status(const QString &agent) const;
    Q_INVOKABLE bool accountsSupported(const QString &agent) const;
    Q_INVOKABLE QString loginKind(const QString &agent) const;
    Q_INVOKABLE void check(const QString &agent);
    Q_INVOKABLE void refreshAccounts(const QString &agent);
    Q_INVOKABLE void install(const QString &agent);
    Q_INVOKABLE void cancelInstall(const QString &agent);
    Q_INVOKABLE QVariantList accounts(const QString &agent) const;
    Q_INVOKABLE void createAccount(const QString &agent, const QString &label);
    Q_INVOKABLE void setDefaultAccount(const QString &agent, const QString &id);
    Q_INVOKABLE QVariantMap loginState(const QString &id) const;
    Q_INVOKABLE void login(const QString &id);
    Q_INVOKABLE void sendLoginCode(const QString &id, const QString &code);
    Q_INVOKABLE void cancelLogin(const QString &id);
    Q_INVOKABLE QString loginCommand(const QString &id) const;
    Q_INVOKABLE QString accountDir(const QString &id) const;
    Q_INVOKABLE void removeAccount(const QString &id);
    Q_INVOKABLE void renameAccount(const QString &id, const QString &label);
    Q_INVOKABLE QString accountLabel(const QString &id) const;
    Q_INVOKABLE QString defaultAccount(const QString &agent) const;
signals:
    void statusChanged(const QString &agent);
    void accountsChanged(const QString &agent);
    void loginChanged(const QString &id);
    void installFinished(const QString &agent, bool ok, const QString &message);
    void failed(const QString &message);
private:
    void load();
    void save();
    void handleLoginOutput();
    void finishLoginProcess(int exitCode);
    QJsonObject m_data;
    QString m_path;
    QProcess *m_loginProc = nullptr;
    RuntimesViewModel *m_runtimes = nullptr;
    QString m_loginAccount;
    QString m_loginAgent;
    QByteArray m_loginBuf;
    QHash<QString, QVariantMap> m_loginStates;
};

// ---------------------------------------------------------------------------
// Routines
// ---------------------------------------------------------------------------
class RoutinesViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
    Q_PROPERTY(bool live READ live CONSTANT)
public:
    explicit RoutinesViewModel(BotsViewModel *bots, QObject *parent = nullptr);
    int revision() const { return m_revision; }
    bool live() const { return true; }

    Q_INVOKABLE QVariantList forBot(const QString &botId) const;
    Q_INVOKABLE QVariantMap routine(const QString &botId, const QString &id) const;
    Q_INVOKABLE QVariantList all() const;
    Q_INVOKABLE QVariantList runs(const QString &botId, const QString &id) const;
    Q_INVOKABLE QVariantMap usage(const QString &botId) const;
    Q_INVOKABLE QVariantMap blank(const QString &botId) const;
    Q_INVOKABLE int save(const QString &botId, const QVariantMap &form);
    Q_INVOKABLE void setEnabled(const QString &botId, const QString &id, bool enabled);
    Q_INVOKABLE void runNow(const QString &botId, const QString &id);
    Q_INVOKABLE void cancel(const QString &botId, const QString &id);
    Q_INVOKABLE void remove(const QString &botId, const QString &id);
    Q_INVOKABLE void copyRunCommand(const QString &botId, const QString &id);
    void fireEvent(const QString &source, const QString &kind, const QVariantMap &data);
signals:
    void revisionChanged();
    void changed();
    void failed(const QString &message);
    void saved(const QString &bot, const QString &id);
    void removed(const QString &bot, const QString &id);
    void copied(const QString &command);
private:
    QJsonArray routinesOf(const QString &botId) const;
    void setRoutines(const QString &botId, const QJsonArray &arr);
    QString pathFor(const QString &botId) const;
    void scheduleTick();
    void startRun(const QString &botId, const QString &routineId, const QString &cause);
    QDateTime nextFire(const QVariantMap &routine, const QDateTime &from) const;
    QVariantList runsOf(const QString &botId, const QString &routineId) const;
    void appendRun(const QString &botId, const QString &routineId, const QVariantMap &run);
    BotsViewModel *m_bots = nullptr;
    int m_revision = 0;
    QHash<QString, AcpClient *> m_running;
    QHash<QString, QDateTime> m_next;
    QHash<QString, QString> m_chunks;
    QHash<QString, qint64> m_started;
    QHash<QString, QString> m_causes;
    QHash<QString, QString> m_runIds;
    QTimer *m_timer = nullptr;
};

// ---------------------------------------------------------------------------
// Drafts (create agent from a description)
// ---------------------------------------------------------------------------
class DraftsViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString working READ working NOTIFY changed)
    Q_PROPERTY(bool hasDraft READ hasDraft NOTIFY changed)
    Q_PROPERTY(bool saving READ saving NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QVariantMap draft READ draft NOTIFY changed)
    Q_PROPERTY(QVariantMap accepted READ accepted NOTIFY changed)
    Q_PROPERTY(bool readyToSave READ readyToSave NOTIFY changed)
    Q_PROPERTY(bool available READ available CONSTANT)
public:
    explicit DraftsViewModel(QObject *parent = nullptr);
    void setBots(BotsViewModel *b) { m_bots = b; }
    void setConnectors(ConnectorsViewModel *c) { m_connectors = c; }
    bool busy() const { return false; }
    QString working() const { return QString(); }
    bool hasDraft() const { return !m_draft.isEmpty(); }
    bool saving() const { return m_saving; }
    QString error() const { return m_error; }
    QVariantMap draft() const { return m_draft; }
    QVariantMap accepted() const { return m_accepted; }
    bool readyToSave() const;
    bool available() const { return true; }
    Q_INVOKABLE void generate(const QString &description, const QString &agent);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clear();
    Q_INVOKABLE void create(const QString &agent, const QString &model, const QString &effort, const QString &timezone);
    Q_INVOKABLE QString connectorName(const QString &id) const;
    Q_INVOKABLE void edit(const QString &part, const QVariantMap &copy);
    Q_INVOKABLE void redo(const QString &part, const QString &hint);
    Q_INVOKABLE void accept(const QString &part, bool accepted);
signals:
    void changed();
    void failed(const QString &message);
    void created(const QString &id);
private:
    BotsViewModel *m_bots = nullptr;
    ConnectorsViewModel *m_connectors = nullptr;
    QVariantMap m_draft;
    QVariantMap m_accepted;
    bool m_saving = false;
    QString m_error;
    int m_pendingTicket = 0;
};

// ---------------------------------------------------------------------------
// Usage
// ---------------------------------------------------------------------------
class UsageViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList providers READ providers NOTIFY changed)
    Q_PROPERTY(QString sort READ sort WRITE setSort NOTIFY changed)
    Q_PROPERTY(bool refreshing READ refreshing NOTIFY changed)
    Q_PROPERTY(QString updatedText READ updatedText NOTIFY changed)
    Q_PROPERTY(QString platform READ platform NOTIFY changed)
    Q_PROPERTY(bool available READ available CONSTANT)
public:
    explicit UsageViewModel(QObject *parent = nullptr);
    QVariantList providers() const;
    QString sort() const { return m_sort; }
    void setSort(const QString &v);
    bool refreshing() const { return m_refreshing; }
    QString updatedText() const { return m_updatedText; }
    QString platform() const { return QStringLiteral("Linux"); }
    bool available() const { return true; }
    Q_INVOKABLE QVariantMap provider(const QString &agent) const;
    Q_INVOKABLE void refreshProvider(const QString &agent);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE bool enabled(const QString &agent) const;
    Q_INVOKABLE void setEnabled(const QString &agent, bool on);
signals:
    void changed();
private:
    void loadState();
    void saveState();
    void buildInitial();
    void fetchProvider(const QString &agent);
    void applyAccountUsage(const QString &agent, const QString &accountId, const QJsonObject &usage, const QJsonObject &creds);
    void applyCodexUsage(const QString &agent, const QString &accountId, const QJsonObject &usage);
    void applyCopilotUsage(const QString &agent, const QString &accountId, const QJsonObject &usage);
    void applyCursorUsage(const QString &agent, const QString &accountId, const QJsonObject &usage, const QString &email);
    void failUsageProvider(const QString &agent, const QString &state, const QString &detail);
    void finishIfIdle();
    QVariantList m_providers;
    QString m_sort = QStringLiteral("used");
    bool m_refreshing = false;
    QString m_updatedText;
    QHash<QString, bool> m_enabled;
    QHash<QString, int> m_pendingByAgent;
    int m_pending = 0;
    QNetworkAccessManager *m_nam = nullptr;
    bool m_refreshingAll = false;
};

// ---------------------------------------------------------------------------
// Approvals
// ---------------------------------------------------------------------------
class ApprovalsViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList pending READ pending NOTIFY pendingChanged)
    Q_PROPERTY(QVariantList rules READ rules NOTIFY rulesChanged)
public:
    explicit ApprovalsViewModel(QObject *parent = nullptr);
    void setCoreApi(core::CoreApi *core) { m_core = core; }
    QVariantList pending() const { return m_pending; }
    QVariantList rules() const { return m_rules; }
    Q_INVOKABLE void approve(const QString &id, const QString &scope = QString());
    Q_INVOKABLE void deny(const QString &id);
    Q_INVOKABLE void reloadRules();
    Q_INVOKABLE void removeRule(const QString &id);
    Q_INVOKABLE void addPending(const QVariantMap &approval);
signals:
    void pendingChanged();
    void rulesChanged();
    void changed();
    void failed(const QString &message);
    void approved(const QString &id, const QString &scope);
    void denied(const QString &id);
private:
    core::CoreApi *m_core = nullptr;
    QVariantList m_pending;
    QVariantList m_rules;
};

// ---------------------------------------------------------------------------
// Rooms (shared channels)
// ---------------------------------------------------------------------------
class RoomsViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
    Q_PROPERTY(int maxMembers READ maxMembers CONSTANT)
public:
    explicit RoomsViewModel(BotsViewModel *bots, QObject *parent = nullptr);
    int revision() const { return m_revision; }
    int maxMembers() const { return 8; }
    Q_INVOKABLE QVariantList rooms() const;
    Q_INVOKABLE QVariantMap room(const QString &id) const;
    Q_INVOKABLE QVariantList history(const QString &id) const;
    Q_INVOKABLE QVariantList files(const QString &id) const;
    Q_INVOKABLE QString create(const QString &title, const QVariantList &members, const QString &taskOwner);
    Q_INVOKABLE void archive(const QString &id);
    Q_INVOKABLE void reassign(const QString &id, const QString &bot);
    Q_INVOKABLE QString folder(const QString &id);
    Q_INVOKABLE void stop(const QString &id);
    Q_INVOKABLE void resume(const QString &id);
    Q_INVOKABLE void reply(const QString &id, int seq, const QString &text);
    Q_INVOKABLE void post(const QString &id, const QString &text);
signals:
    void revisionChanged();
    void changed();
    void failed(const QString &message = QString());
    void created(const QString &id);
    void posted(const QString &id);
private:
    void load();
    void save();
    void startRoomReply(const QString &roomId, const QString &botId, const QString &promptText);
    void finishRoomReply(const QString &roomId, const QString &botId, const QString &text, const QString &failure);
    void appendEntry(const QString &roomId, const QJsonObject &entry);
    void updateRoom(const QString &roomId, const std::function<void(QJsonObject &)> &fn);
    void setMemberState(const QString &roomId, const QString &botId, const QString &state, const QString &detail = QString());
    QJsonObject roomObject(const QString &roomId) const;
    QHash<QString, QString> memberNames(const QJsonObject &roomObj) const;
    QString resolveMember(const QJsonObject &roomObj, const QString &token, bool *isOwner = nullptr) const;
    QString handleRoomTool(const QString &roomId, const QString &botId, const QString &name,
                           const QJsonObject &args, bool *ok);
    QString buildRoomPrompt(const QString &roomId, const QString &botId, const QString &task);
    void returnTurnToOwner(const QString &roomId);
    BotsViewModel *m_bots = nullptr;
    QJsonArray m_rooms;
    QJsonObject m_history;
    int m_revision = 0;
    QHash<QString, AcpClient *> m_clients;
    QHash<QString, QString> m_chunks;
    QHash<QString, QString> m_roomBots;
    QHash<QString, QJsonObject> m_pendingHandoffs;
    QHash<QString, QHash<QString, QPair<QString, QString>>> m_memberStates;
};

// ---------------------------------------------------------------------------
// Runtimes
// ---------------------------------------------------------------------------
class RuntimesViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool managedFirst READ managedFirst NOTIFY changed)
    Q_PROPERTY(bool autoUpdate READ autoUpdate NOTIFY changed)
    Q_PROPERTY(QVariantList runtimes READ runtimes NOTIFY changed)
    Q_PROPERTY(bool detecting READ detecting NOTIFY changed)
    Q_PROPERTY(QVariantList localAgents READ localAgents NOTIFY changed)
    Q_PROPERTY(QVariantList localServers READ localServers NOTIFY changed)
public:
    explicit RuntimesViewModel(QObject *parent = nullptr);
    bool available() const { return true; }
    bool managedFirst() const { return m_managedFirst; }
    bool autoUpdate() const { return m_autoUpdate; }
    QVariantList runtimes() const { return m_runtimes; }
    bool detecting() const { return m_detecting; }
    QVariantList localAgents() const { return m_localAgents; }
    QVariantList localServers() const { return m_localServers; }
    Q_INVOKABLE void detectLocal();
    Q_INVOKABLE void setManagedFirst(bool v);
    Q_INVOKABLE void setAutoUpdate(bool v);
    Q_INVOKABLE void install(const QString &agent);
    Q_INVOKABLE void update(const QString &agent);
    Q_INVOKABLE void cancel(const QString &agent);
    Q_INVOKABLE void checkNow();
    Q_INVOKABLE void remove(const QString &agent);
    Q_INVOKABLE QString localEnvironment(const QString &agent, const QString &kind, const QVariantMap &model) const;
signals:
    void changed();
    void failed(const QString &message);
    void finished(const QString &agent, bool ok, const QString &message);
private:
    void load();
    void save();
    void buildRuntimes();
    bool m_managedFirst = false;
    bool m_autoUpdate = true;
    bool m_detecting = false;
    QVariantList m_runtimes;
    QVariantList m_localAgents;
    QVariantList m_localServers;
    QHash<QString, QProcess *> m_jobs;
    QHash<QString, QString> m_latest;
    QHash<QString, QString> m_errors;
};

// ---------------------------------------------------------------------------
// Knowledge (instructions, notes, skills)
// ---------------------------------------------------------------------------
class KnowledgeViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
    Q_PROPERTY(QVariantList skills READ skills NOTIFY changed)
public:
    explicit KnowledgeViewModel(QObject *parent = nullptr);
    int revision() const { return m_revision; }
    QVariantList skills() const;
    Q_INVOKABLE QString instructions(const QString &botId) const;
    Q_INVOKABLE void saveInstructions(const QString &botId, const QString &text);
    Q_INVOKABLE QVariantList notes(const QString &botId) const;
    Q_INVOKABLE void addNote(const QString &botId, const QString &text);
    Q_INVOKABLE void removeNote(const QString &botId, const QString &key);
    Q_INVOKABLE void removeSkill(const QString &skillId);
    Q_INVOKABLE void saveSkill(const QVariantMap &skill);
    void installFromCatalog(const QVariantMap &skill);
    bool hasSkill(const QString &id) const;
signals:
    void revisionChanged();
    void changed();
    void failed(const QString &message, const QString &what = QString());
    void saved(const QString &what);
    void skillSaved(const QString &id);
private:
    void load();
    void save();
    QJsonObject m_data;
    QString m_path;
    int m_revision = 0;
};

// ---------------------------------------------------------------------------
// Store (catalog)
// ---------------------------------------------------------------------------
class StoreViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList agents READ agents NOTIFY changed)
    Q_PROPERTY(QVariantList skills READ skills NOTIFY changed)
public:
    explicit StoreViewModel(KnowledgeViewModel *knowledge, QObject *parent = nullptr);
    QVariantList agents() const { return m_agents; }
    QVariantList skills() const;
    Q_INVOKABLE void prepareAgent(const QString &id);
    Q_INVOKABLE void installSkill(const QString &id);
signals:
    void changed();
    void failed(const QString &message);
    void agentReady(const QVariantMap &form);
    void installed(const QString &id);
private:
    void load();
    KnowledgeViewModel *m_knowledge = nullptr;
    QVariantList m_agents;
    QVariantList m_catalogSkills;
};

// ---------------------------------------------------------------------------
// Search
// ---------------------------------------------------------------------------
class SearchResultsModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Roles { BotRole = Qt::UserRole + 1, BotNameRole, TopicRole, TopicTitleRole, MessageIdRole, SnippetRole, WhenRole };
    explicit SearchResultsModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}
    int rowCount(const QModelIndex &parent = QModelIndex()) const override { return parent.isValid() ? 0 : m_rows.size(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    Q_INVOKABLE QVariantMap get(int row) const;
    int count() const { return m_rows.size(); }
    void setRows(const QList<QVariantMap> &rows);
signals:
    void countChanged();
private:
    QList<QVariantMap> m_rows;
};

class SearchViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(SearchResultsModel *results READ results CONSTANT)
    Q_PROPERTY(bool searching READ searching NOTIFY changed)
    Q_PROPERTY(bool truncated READ truncated NOTIFY changed)
public:
    explicit SearchViewModel(BotsViewModel *bots, QObject *parent = nullptr);
    SearchResultsModel *results() const { return m_results; }
    bool searching() const { return m_searching; }
    bool truncated() const { return m_truncated; }
    Q_INVOKABLE void search(const QString &query);
    Q_INVOKABLE void clear();
signals:
    void changed();
private:
    BotsViewModel *m_bots = nullptr;
    SearchResultsModel *m_results = nullptr;
    bool m_searching = false;
    bool m_truncated = false;
};

// ---------------------------------------------------------------------------
// Activity
// ---------------------------------------------------------------------------
class ActivityItemsModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Roles { KindRole = Qt::UserRole + 1, BotRole, BotNameRole, BotColorRole, BotIconRole, TopicRole, TitleRole, ActivityRole, WaitingRole, SinceRole, ToolRole, RunRole };
    explicit ActivityItemsModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}
    int rowCount(const QModelIndex &parent = QModelIndex()) const override { return parent.isValid() ? 0 : m_rows.size(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return m_rows.size(); }
    void setRows(const QList<QVariantMap> &rows);
signals:
    void countChanged();
private:
    QList<QVariantMap> m_rows;
};

class ActivityViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int working READ working NOTIFY changed)
    Q_PROPERTY(int waiting READ waiting NOTIFY changed)
    Q_PROPERTY(ActivityItemsModel *items READ items CONSTANT)
public:
    explicit ActivityViewModel(QObject *parent = nullptr);
    void setChat(ChatViewModel *chat) { m_chat = chat; }
    void setBots(BotsViewModel *bots) { m_bots = bots; }
    int working() const { return m_working; }
    int waiting() const { return m_waiting; }
    ActivityItemsModel *items() const { return m_items; }
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void stopTopic(const QString &topic);
    Q_INVOKABLE void stopRoutine(const QString &run);
signals:
    void changed();
private:
    ActivityItemsModel *m_items = nullptr;
    ChatViewModel *m_chat = nullptr;
    BotsViewModel *m_bots = nullptr;
    int m_working = 0;
    int m_waiting = 0;
};

// ---------------------------------------------------------------------------
// Consoles
// ---------------------------------------------------------------------------
class ConsolesViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
public:
    explicit ConsolesViewModel(QObject *parent = nullptr);
    ~ConsolesViewModel() override;
    bool available() const { return true; }
    Q_INVOKABLE QVariantList list(const QString &botId) const;
    Q_INVOKABLE QString open(const QString &botId, const QString &path, int columns, int lines);
    Q_INVOKABLE void close(const QString &id);
    Q_INVOKABLE void sendText(const QString &id, const QString &data);
    Q_INVOKABLE QString text(const QString &id) const;
signals:
    void changed();
    void listChanged();
    void opened(const QString &botId, const QString &id);
    void failed(const QString &botId, const QString &message);
    void dataChanged(const QString &id);
    void closed(const QString &id);
private:
    struct Term {
        QString id, botId, title, path;
        qint64 pid = 0;
        int fd = -1;
        QSocketNotifier *notifier = nullptr;
        QByteArray output;
        bool exited = false;
        int exitCode = 0;
    };
    void pollExit(Term *t);
    QHash<QString, Term *> m_terms;
    QStringList m_order;
    int m_counter = 0;
};

// ---------------------------------------------------------------------------
// Browsers (internal browser bridge: hub tool calls <-> BrowserView/BrowserAgent QML)
// ---------------------------------------------------------------------------
class BrowsersViewModel : public QObject
{
    Q_OBJECT
public:
    explicit BrowsersViewModel(QObject *parent = nullptr);
    Q_INVOKABLE void attach(const QString &botId, QObject *view);
    Q_INVOKABLE void detach(const QString &botId, QObject *view);
    Q_INVOKABLE void refuse(const QString &bot, const QString &message);
    Q_INVOKABLE void reply(const QVariant &id, bool ok, const QString &text);
    Q_INVOKABLE void replyImage(const QVariant &id, const QVariant &image, const QString &text);
    Q_INVOKABLE bool key(QObject *view, const QString &key);
    Q_INVOKABLE bool mouse(QObject *view, const QString &action, double x, double y);
    Q_INVOKABLE QVariantList uploadPaths(const QString &workdir, const QVariantList &files) const;
    Q_INVOKABLE bool typeText(QObject *view, const QString &text);
    // Delivers a `browser_*` tool call from a bot's agent to its attached BrowserView
    // (opening the browser panel through openRequested when it is not attached yet).
    void request(const QString &botId, const QString &tool, const QJsonObject &args,
                 std::function<void(bool ok, const QString &text, const QByteArray &imagePng)> done);
signals:
    void openRequested(const QString &bot);
    void failed(const QString &message);
private:
    struct PendingCall {
        QString bot;
        QString tool;
        QJsonObject args;
        bool dispatched = false;
        std::function<void(bool, const QString &, const QByteArray &)> done;
    };
    void dispatch(const QString &id);
    void failBot(const QString &botId, const QString &message);
    QHash<QString, QObject *> m_views;
    QHash<QString, PendingCall> m_calls;
    qint64 m_nextCallId = 1;
};

// ---------------------------------------------------------------------------
// Messaging channels (WhatsApp / Telegram / Discord) - no sidecar in this build.
// ---------------------------------------------------------------------------
class ChannelViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
    Q_PROPERTY(bool present READ present CONSTANT)
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool dedicatedOnly READ dedicatedOnly CONSTANT)
    Q_PROPERTY(QString platform READ platform CONSTANT)
    Q_PROPERTY(QString name READ name CONSTANT)
public:
    explicit ChannelViewModel(const QString &platform, const QString &name, QObject *parent = nullptr);
    ~ChannelViewModel() override;
    void setBots(BotsViewModel *bots);
    int revision() const { return m_revision; }
    bool present() const { return m_present; }
    bool available() const { return m_present; }
    bool dedicatedOnly() const { return m_platform != QLatin1String("whatsapp"); }
    QString platform() const { return m_platform; }
    QString name() const { return m_name; }
    Q_INVOKABLE QVariantList numbers() const;
    Q_INVOKABLE QVariantMap linkStatus() const;
    Q_INVOKABLE QString orchestrator() const;
    Q_INVOKABLE QString installUrl(const QString &phone) const;
    Q_INVOKABLE QString chatLinkUrl(const QString &number, bool group = false);
    Q_INVOKABLE void link(const QString &mode, const QString &value);
    Q_INVOKABLE void cancelLink();
    Q_INVOKABLE void setSetting(const QString &id, const QString &key, const QVariant &value);
    Q_INVOKABLE void setOrchestrator(const QString &agent, const QString &model, const QString &effort, const QString &extra);
    Q_INVOKABLE QVariantList groups(const QString &number) const;
    Q_INVOKABLE void loadGroups(const QString &number);
    Q_INVOKABLE void addGroup(const QString &number, const QString &jid, const QString &name);
    Q_INVOKABLE void addContact(const QString &number, const QString &phone, const QString &name, bool readOnly);
    Q_INVOKABLE void setReadOnly(const QString &number, const QString &jid, bool readOnly);
    Q_INVOKABLE void removeAllowed(const QString &number, const QString &jid);
    Q_INVOKABLE void approve(const QString &number, const QString &code);
    Q_INVOKABLE void decline(const QString &number, const QString &code);
    Q_INVOKABLE void pause(const QString &id, bool paused);
    Q_INVOKABLE void reconnect(const QString &id);
    Q_INVOKABLE void disconnect(const QString &id);
    Q_INVOKABLE void copy(const QString &text);
    Q_INVOKABLE void pair(const QString &number, const QString &code) { Q_UNUSED(number); Q_UNUSED(code); }
    Q_INVOKABLE void logout(const QString &number) { disconnect(number); }
    Q_INVOKABLE void removeNumber(const QString &number) { disconnect(number); }
    // Hub tools whatsapp_read / whatsapp_act for agents (chat and channel orchestrator).
    // `botId` is the calling bot (workdir for `file` arguments); result is text for the agent.
    void hubCall(const QString &tool, const QJsonObject &args, const QString &botId,
                 const std::function<void(bool, const QString &)> &done);
    // message_agent for the channel orchestrator: runs the target agent and delivers the
    // reply back into this chat's orchestrator session (which answers on the channel).
    void hubMessageAgent(const QString &numberId, const QString &chat, const QString &originBotId,
                         const QJsonObject &args, const std::function<void(bool, const QString &)> &done);
signals:
    void changed();
    void revisionChanged();
    void failed(const QString &message);
    void added(const QString &number);
    void groupsLoaded(const QString &number, const QVariantList &list);
    void chatLinked(const QString &number, const QString &name, const QString &group);
    void orchestratorReady(const QString &id);
    void messageReceived(const QString &platform, const QString &number, const QJsonObject &event);
private:
    struct Proc;
    struct PendingContact { QString number, name, phone; bool readOnly = false; };
    bool sidecarsAllowed() const;
    void ensureStarted();
    void ensureSidecar(const QString &numberId);
    void stopSidecar(const QString &numberId);
    void sendOp(const QString &numberId, const QString &op, const QJsonObject &args,
                std::function<void(const QJsonObject &)> callback = {});
    void handleLine(const QString &numberId, const QByteArray &line);
    void handleEvent(const QString &numberId, const QJsonObject &ev);
    void handleReply(const QString &numberId, int reqId, const QJsonObject &msg);
    void handleIncoming(const QString &numberId, const QJsonObject &ev);
    void routeToBot(const QString &numberId, const QJsonObject &ev, const QString &text);
    QString teammatesText(const QString &selfId) const;
    QString resolveTeammateId(const QString &token, const QString &selfId) const;
    QString pickHubNumber(const QJsonObject &args);
    void sendChannelMessage(const QString &numberId, const QString &chat, const QString &text,
                            const QString &quote = QString(), const QString &quoteSender = QString(),
                            const QString &file = QString());
    void saveConfig();
    int numberIndex(const QString &id) const;
    bool updateNumber(const QString &id, const std::function<void(QJsonObject &)> &fn);
    void setProcState(const QString &id, const QString &state);
    void emitRevision();
    void finishNewNumber(const QString &numberId, const QJsonObject &ev);
    QString normalizePhone(const QString &raw) const;
    static QString maskPhone(const QString &phone);

    QString m_platform;
    QString m_name;
    bool m_present = false;
    int m_revision = 0;
    QJsonObject m_config;
    QString m_configPath;
    BotsViewModel *m_bots = nullptr;
    QHash<QString, Proc *> m_procs;
    QHash<QString, QString> m_procStates;
    QHash<QString, int> m_nextIds;
    QHash<QString, QHash<int, std::function<void(const QJsonObject &)>>> m_callbacks;
    QHash<QString, QByteArray> m_bufs;
    QVariantMap m_link;
    QString m_linkNumberId;
    bool m_linkNew = false;
    QHash<QString, QVariantMap> m_chatLinks;
    QHash<QString, AcpClient *> m_chatAgents;
    QHash<QString, QString> m_chatChunks;
    QHash<QString, QString> m_chatBotId;
    QHash<QString, bool> m_chatBusy;
    QHash<QString, QStringList> m_chatQueue;
    QHash<QString, QJsonObject> m_agentKeys;
    PendingContact m_pendingContact;
    int m_orchTicket = -1;
    QString m_orchAgent, m_orchModel, m_orchEffort;
    bool m_started = false;
};

} // namespace zabot
