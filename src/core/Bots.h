#pragma once

#include <QAbstractListModel>
#include <QJsonObject>
#include <QObject>
#include <QVariantList>
#include <QVariantMap>

namespace zabot {

// Context property "Bots": provider catalog, persisted bots (definitions in <data>/bots/*.json),
// list model for the agents column and bot operations.
class BotsViewModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
    Q_PROPERTY(QVariantList agents READ agents NOTIFY agentsChanged)
    Q_PROPERTY(bool agentsLoading READ agentsLoading NOTIFY agentsLoadingChanged)
    Q_PROPERTY(QVariantMap defaultChoice READ defaultChoice NOTIFY defaultChoiceChanged)
    Q_PROPERTY(QString current READ current WRITE setCurrent NOTIFY currentChanged)
    Q_PROPERTY(int total READ total NOTIFY totalChanged)
    Q_PROPERTY(int hiddenCount READ hiddenCount NOTIFY hiddenCountChanged)
    Q_PROPERTY(int unreadCount READ unreadCount NOTIFY unreadCountChanged)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY searchChanged)
    Q_PROPERTY(QString sort READ sort WRITE setSort NOTIFY sortChanged)
    Q_PROPERTY(bool busyOnly READ busyOnly WRITE setBusyOnly NOTIFY busyOnlyChanged)
    Q_PROPERTY(bool unreadOnly READ unreadOnly WRITE setUnreadOnly NOTIFY unreadOnlyChanged)
    Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY showHiddenChanged)
public:
    enum Roles {
        BotIdRole = Qt::UserRole + 1,
        NameRole,
        ColorRole,
        AvatarIconRole,
        StatusRole,
        ReasonRole,
        PreviewRole,
        TimeRole,
        BusyRole,
        UnreadRole,
        PinnedRole,
        MutedRole,
        HiddenRole,
        LastMsRole
    };

    explicit BotsViewModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int revision() const { return m_revision; }
    QVariantList agents() const;
    bool agentsLoading() const { return m_agentsLoading; }
    QVariantMap defaultChoice() const { return m_defaultChoice; }
    QString current() const { return m_current; }
    void setCurrent(const QString &v);
    int total() const { return m_rows.size(); }
    int hiddenCount() const;
    int unreadCount() const;
    QString search() const { return m_search; }
    void setSearch(const QString &v);
    QString sort() const { return m_sort; }
    void setSort(const QString &v);
    bool busyOnly() const { return m_busyOnly; }
    void setBusyOnly(bool v);
    bool unreadOnly() const { return m_unreadOnly; }
    void setUnreadOnly(bool v);
    bool showHidden() const { return m_showHidden; }
    void setShowHidden(bool v);

    Q_INVOKABLE QVariantMap bot(const QString &id) const;
    Q_INVOKABLE QVariantList everyone() const;
    Q_INVOKABLE int patch(const QString &botId, const QVariantMap &patch);
    Q_INVOKABLE int save(const QVariantMap &values, bool create);
    Q_INVOKABLE QString workdirPath(const QString &botId) const;
    Q_INVOKABLE QUrl workdir(const QString &botId) const;
    Q_INVOKABLE void reloadAgents();
    Q_INVOKABLE void probeMissing();
    Q_INVOKABLE void probe(const QString &agent);
    Q_INVOKABLE void trust(const QString &agent);
    Q_INVOKABLE void setDefaultChoice(const QString &agent, const QString &model, const QString &effort);
    Q_INVOKABLE void setAgentEnabled(const QString &agent, bool enabled);
    Q_INVOKABLE void setModelHidden(const QString &agent, const QString &model, bool hidden);
    Q_INVOKABLE QVariantMap agentOptions(const QString &agent) const;
    Q_INVOKABLE QString takeUnread(const QString &id);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE int busyCount() const;
    Q_INVOKABLE QString idAt(int index) const;
    Q_INVOKABLE void setPinned(const QString &id, bool pinned);
    Q_INVOKABLE void setUnread(const QString &id, bool unread);
    Q_INVOKABLE void setMuted(const QString &id, bool muted);
    Q_INVOKABLE void setHidden(const QString &id, bool hidden);
    Q_INVOKABLE void setEnabled(const QString &id, bool enabled);
    Q_INVOKABLE void resume(const QString &id);
    Q_INVOKABLE void remove(const QString &id);
    Q_INVOKABLE void duplicate(const QString &id);
    Q_INVOKABLE QString exportJson(const QString &id) const;
    Q_INVOKABLE QString exportToFile(const QString &id);
    Q_INVOKABLE QString exportFolder() const;
    Q_INVOKABLE int measureWorkdir(const QString &botId);
    Q_INVOKABLE QString systemZone() const;
    Q_INVOKABLE QVariantMap launchFor(const QString &agent, const QString &botId) const;

    // Used by Chat notifications.
    void markBusy(const QString &id, bool busy);
    void noteLocalMessage(const QString &botId, const QString &text, qint64 atMs, bool unread);

signals:
    void revisionChanged();
    void agentsChanged();
    void agentsLoadingChanged();
    void defaultChoiceChanged();
    void currentChanged();
    void totalChanged();
    void hiddenCountChanged();
    void unreadCountChanged();
    void searchChanged();
    void sortChanged();
    void busyOnlyChanged();
    void unreadOnlyChanged();
    void showHiddenChanged();
    void changed();
    void failed(const QString &message, int ticket);
    void saved(const QString &id, int ticket);
    void duplicated(const QString &id);
    void workdirMeasured(const QString &id, qint64 size);
    void agentOptionsChanged(const QString &agent);

private:
    struct Bot {
        QString id;
        QString name;
        QString color;
        QString icon;
        QString agent;
        QString model;
        QString effort;
        QString instruction;
        bool enabled = true;
        bool pinned = false;
        bool muted = false;
        bool hidden = false;
        bool unread = false;
        bool busy = false;
        QString status = QStringLiteral("ok");
        QString reason;
        QString preview;
        qint64 lastMs = 0;
        QJsonObject raw;
    };

    struct Provider {
        QString id, name, description, command, pkg, logo, logoColor, docsUrl, envVar;
        QStringList models, efforts;
        QString defaultModel, defaultEffort;
        bool installable = true;
        QString providerName;
        QStringList envVars;
        bool trustedDefault = false;
        QJsonObject launchJson;
        QString source = QStringLiteral("builtin");
    };
    struct RuntimeInfo {
        QString version;
        QString entry;
        QString package;
        bool valid = false;
    };

    void buildCatalog();
    void loadAgentCatalog();
    void loadBots();
    void loadProvidersState();
    void saveProvidersState();
    void saveBot(const Bot &b);
    void rebuildRows();
    const Bot *findBot(const QString &id) const;
    Bot *findBotMutable(const QString &id);
    QVariantMap flatBot(const Bot &b) const;
    QString detectInstalled(const Provider &p) const;
    void refreshPreviewFromDb();
    static QString defaultBotColor() { return QStringLiteral("#fc5f4d"); }

    QList<Provider> m_catalog;
    QList<Bot> m_bots;
    QList<int> m_rows;
    QVariantList m_agents;
    QHash<QString, bool> m_trusted;
    QHash<QString, bool> m_disabled;
    QHash<QString, QStringList> m_hiddenModels;
    QVariantMap m_defaultChoice;
    QString m_current;
    QString m_search;
    QString m_sort = QStringLiteral("recent");
    bool m_busyOnly = false;
    bool m_unreadOnly = false;
    bool m_showHidden = false;
    bool m_agentsLoading = false;
    int m_revision = 0;
    QString m_statePath;
    int m_ticket = 0;
    QHash<QString, RuntimeInfo> m_managed;
    QHash<QString, QVariantMap> m_dbOptions;
};

} // namespace zabot
