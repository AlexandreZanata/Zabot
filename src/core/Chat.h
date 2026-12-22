#pragma once

#include <QAbstractListModel>
#include <QColor>
#include <QQuickItem>
#include <QQuickPaintedItem>
#include <QJsonObject>
#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <functional>

#include "policy/ConnectorGate.h"

namespace zabot::hub {
class HubServer;
}

namespace zabot {

class MarkdownSupport;
class BotsViewModel;
class ApprovalsViewModel;
class AcpClient;
class ConnectorsViewModel;
class KnowledgeViewModel;
class RoutinesViewModel;
class BrowsersViewModel;
class ChannelViewModel;

// Model behind Chat.messages; roles match MessageItem.qml's required properties.
class MessagesModel : public QAbstractListModel
{
    Q_OBJECT
public:
    enum Roles {
        MessageIdRole = Qt::UserRole + 1,
        KindRole,
        TextRole,
        OptionsRole,
        CardRole,
        AnswerRole,
        StampRole,
        FirstNewRole,
        BlocksRole,
        CardKindRole,
        SubjectRole,
        MentionsRole,
        HeldRole,
        TimeRole,
        RelayRole,
        RequestStateRole,
        GroupRole,
        AttachmentsRole,
        ToolsRole,
        FilesRole,
        PinnedRole,
        ReplyRole
    };

    explicit MessagesModel(MarkdownSupport *markdown, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE QVariantMap lastOf(const QString &kind) const;
    Q_INVOKABLE QVariantMap openQuestion() const;
    Q_INVOKABLE int rowOf(const QString &id) const;
    Q_INVOKABLE QVariantList find(const QString &text) const;

    void setRows(const QList<QVariantMap> &rows);
    void appendRow(const QVariantMap &row);
    void updateRow(const QString &messageId, const QVariantMap &changes);
    const QList<QVariantMap> &rows() const { return m_rows; }

private:
    QVariant rowData(const QVariantMap &row, int role) const;
    MarkdownSupport *m_markdown = nullptr;
    QList<QVariantMap> m_rows;
};

// Context property "Chat".
class ChatViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList topics READ topics NOTIFY topicsChanged)
    Q_PROPERTY(QString topicId READ topicId NOTIFY topicChanged)
    Q_PROPERTY(QString botId READ botId NOTIFY topicChanged)
    Q_PROPERTY(int accountRevision READ accountRevision NOTIFY accountRevisionChanged)
    Q_PROPERTY(QString accountLink READ accountLink NOTIFY accountRevisionChanged)
    Q_PROPERTY(bool warming READ warming WRITE setWarming NOTIFY warmingChanged)
    Q_PROPERTY(MessagesModel *messages READ messages CONSTANT)
    Q_PROPERTY(QVariantList tabs READ tabs NOTIFY tabsChanged)
    Q_PROPERTY(QString newFrom READ newFrom WRITE setNewFrom NOTIFY newFromChanged)
    Q_PROPERTY(QString partial READ partial NOTIFY partialChanged)
    Q_PROPERTY(QVariantList partialBlocks READ partialBlocks NOTIFY partialChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY statusChanged)
    Q_PROPERTY(QVariantList tools READ tools NOTIFY statusChanged)
    Q_PROPERTY(QString activityText READ activityText NOTIFY statusChanged)
    Q_PROPERTY(double turnStarted READ turnStarted NOTIFY statusChanged)
    Q_PROPERTY(QString currentTool READ currentTool NOTIFY statusChanged)
    Q_PROPERTY(QString activity READ activity NOTIFY statusChanged)
    Q_PROPERTY(QString failure READ failure NOTIFY statusChanged)
    Q_PROPERTY(bool cardOpen READ cardOpen NOTIFY statusChanged)
    Q_PROPERTY(QVariantList pinned READ pinned NOTIFY pinnedChanged)
    Q_PROPERTY(QVariantList requests READ requests NOTIFY queueChanged)
    Q_PROPERTY(QVariantList queue READ queue NOTIFY queueChanged)
    Q_PROPERTY(bool queuePaused READ queuePaused NOTIFY queueChanged)
    Q_PROPERTY(QString queueReason READ queueReason NOTIFY queueChanged)
    Q_PROPERTY(bool steerable READ steerable NOTIFY statusChanged)
    Q_PROPERTY(bool steering READ steering NOTIFY statusChanged)
    Q_PROPERTY(QString asideState READ asideState NOTIFY asideChanged)
    Q_PROPERTY(QString asideQuestion READ asideQuestion NOTIFY asideChanged)
    Q_PROPERTY(QString asideAnswer READ asideAnswer NOTIFY asideChanged)
    Q_PROPERTY(int contextSize READ contextSize NOTIFY contextChanged)
    Q_PROPERTY(double contextPercent READ contextPercent NOTIFY contextChanged)
    Q_PROPERTY(int contextUsed READ contextUsed NOTIFY contextChanged)
    Q_PROPERTY(QVariantList contextBreakdown READ contextBreakdown NOTIFY contextChanged)
    Q_PROPERTY(int compactAt READ compactAt WRITE setCompactAt NOTIFY contextChanged)
    Q_PROPERTY(int compactions READ compactions NOTIFY contextChanged)
    Q_PROPERTY(bool contextStalled READ contextStalled NOTIFY contextChanged)
    Q_PROPERTY(QString branchPrefix READ branchPrefix CONSTANT)
public:
    explicit ChatViewModel(MarkdownSupport *markdown, BotsViewModel *bots, ApprovalsViewModel *approvals,
                           ConnectorsViewModel *connectors, KnowledgeViewModel *knowledge,
                           RoutinesViewModel *routines, QObject *parent = nullptr);
    ~ChatViewModel() override;
    void setBrowsers(BrowsersViewModel *browsers) { m_browsers = browsers; }
    void setWhatsApp(ChannelViewModel *whatsapp) { m_whatsapp = whatsapp; }

    QVariantList topics() const;
    QString topicId() const { return m_topicId; }
    QString botId() const { return m_botId; }
    int accountRevision() const { return 0; }
    QString accountLink() const { return QString(); }
    bool warming() const { return m_warming; }
    void setWarming(bool v);
    MessagesModel *messages() const { return m_messages; }
    QVariantList tabs() const;
    QString newFrom() const { return m_newFrom; }
    void setNewFrom(const QString &v);
    QString partial() const { return m_partial; }
    QVariantList partialBlocks() const { return m_partialBlocks; }
    bool busy() const { return m_busy; }
    QVariantList tools() const { return m_tools; }
    QString activityText() const { return m_activityText; }
    double turnStarted() const { return m_turnStarted; }
    QString currentTool() const { return m_currentTool; }
    QString activity() const { return m_activity; }
    QString failure() const { return m_failure; }
    bool cardOpen() const { return m_cardOpen; }
    QVariantList pinned() const { return m_pinned; }
    QVariantList requests() const { return m_requests; }
    QVariantList queue() const { return m_queue; }
    bool queuePaused() const { return m_queuePaused; }
    QString queueReason() const { return m_queueReason; }
    bool steerable() const { return false; }
    bool steering() const { return false; }
    QString asideState() const { return m_asideState; }
    QString asideQuestion() const { return m_asideQuestion; }
    QString asideAnswer() const { return m_asideAnswer; }
    int contextSize() const { return m_contextSize; }
    double contextPercent() const;
    int contextUsed() const { return m_contextUsed; }
    QVariantList contextBreakdown() const;
    int compactAt() const { return m_compactAt; }
    void setCompactAt(int v);
    int compactions() const { return m_compactions; }
    bool contextStalled() const { return false; }
    QString branchPrefix() const { return QStringLiteral("zabot:branch:"); }

    Q_INVOKABLE void openBot(const QString &botId);
    Q_INVOKABLE void closeBot();
    Q_INVOKABLE void newTopic();
    Q_INVOKABLE void newChat();
    Q_INVOKABLE void selectTopic(const QString &id);
    Q_INVOKABLE void closeTab(const QString &id);
    Q_INVOKABLE void setShown(bool shown);
    Q_INVOKABLE void enqueue(const QString &text, const QVariantList &mentions = {});
    Q_INVOKABLE void sendWithFiles(const QString &text, const QVariantList &files, const QString &workdir, const QVariantList &mentions = {});
    Q_INVOKABLE void stop();
    Q_INVOKABLE void answer(const QString &messageId, int index);
    Q_INVOKABLE void skip(const QString &messageId);
    Q_INVOKABLE void resolveApp(const QString &messageId, bool accepted);
    Q_INVOKABLE void pin(const QString &messageId, bool pinned);
    Q_INVOKABLE void branchFrom(const QString &messageId);
    Q_INVOKABLE void reveal(const QString &messageId);
    Q_INVOKABLE QVariantMap fileInfo(const QString &url) const;
    Q_INVOKABLE void pasteImage();
    Q_INVOKABLE QString saveAttachment(const QString &sha256, const QString &selectedFile);
    Q_INVOKABLE void openAttachment(const QString &sha256, const QString &name);
    Q_INVOKABLE void cancelRequest(const QString &id);
    Q_INVOKABLE void steerQueued(const QString &id);
    Q_INVOKABLE void unqueue(const QString &id);
    Q_INVOKABLE void moveQueued(const QString &id, int position);
    Q_INVOKABLE void pauseQueue();
    Q_INVOKABLE void takeQueued(const QString &id);
    Q_INVOKABLE void resumeQueue();
    Q_INVOKABLE void dismissAside();
    Q_INVOKABLE void askAside(const QString &text);
    Q_INVOKABLE void warm();
    Q_INVOKABLE void saveDraft(const QString &text, const QVariantList &mentions = {});
    Q_INVOKABLE QString draft() const;
    Q_INVOKABLE void compactNow();
    Q_INVOKABLE void setCompactAtFromQml(int percent) { setCompactAt(percent); }
    Q_INVOKABLE QVariantList activeSessions() const;
    Q_INVOKABLE void stopTopic(const QString &topicId);

signals:
    void failed(const QString &message);
    void statusChanged();
    void topicChanged();
    void topicsChanged();
    void tabsChanged();
    void newFromChanged();
    void partialChanged();
    void pinnedChanged();
    void queueChanged();
    void asideChanged();
    void contextChanged();
    void warmingChanged();
    void accountRevisionChanged();
    void revealRequested(const QString &id);
    void attachmentReady(const QString &file);
    void draftReturned(const QString &saved);

private:
    void loadTopicsFromDb();
    void loadLocal();
    void saveLocal();
    void loadMessagesForTopic();
    QVariantMap makeMessage(const QString &id, const QString &kind, const QString &text, qint64 atMs) const;
    QVariantMap parseDbRow(const QJsonObject &row) const;
    void recomputePinned();
    void updateTabFlags();
    void updateContextMetrics();
    QString cwdPath() const;
    void startAgentTurn(const QString &text, const QVariantList &mentions, const QVariantList &files = {});
    void finalizeSessionTurn(const QString &key, const QString &stopReason, const QString &failureMessage = QString());
    void syncFromSession();
    void persistMessageRow(const QVariantMap &row, const QString &botId, const QString &topicId);
    void onSessionChunk(const QString &key, const QString &text);
    void onSessionThought(const QString &key, const QString &text);
    void onSessionToolCall(const QString &key, const QVariantMap &tool);
    void onSessionToolUpdate(const QString &key, const QVariantMap &tool);
    void onSessionPermission(const QString &key, qint64 requestId, const QVariantMap &request);
    void onApprovalApproved(const QString &id, const QString &scope);
    void onApprovalDenied(const QString &id);
    // Hub MCP tools (ask_user, propose_routine, request_app, attach_file, list_teammates,
    // message_agent, find_tools/call_tool, whatsapp_read/whatsapp_act) exposed over ACP.
    void handleHubTool(const QString &key, const QString &botId, const QString &name,
                       const QJsonObject &args, const std::function<void(bool, const QString &)> &done);
    void appendCardRow(const QString &key, const QVariantMap &row);
    void answerOwnerText(const QString &text);
    void deliverToOrigin(const QString &botId, const QString &topicId, const QString &text);
    void flushDeliveries(const QString &key);
    void updateRelayRow(const QString &topicId, const QString &relayId, const QString &state);
    QString resolveTeammate(const QString &token, const QString &selfId) const;
    // Connector gate (ADR-0021): every connector call of an agent passes here, and what changes something in the
    // app waits for the owner's answer to a card. No agent receives a connector server or its credentials.
    void callConnectorTool(const QString &key, const QString &botId, const QString &serverName, const QString &toolName,
                           const QJsonObject &arguments, const std::function<void(bool, const QString &)> &done);
    policy::ConnectorDecision gateFor(const QString &botId, const QString &connectorId, const QString &toolName) const;
    QVariantMap connectorServer(const QString &botId, const QString &serverName) const;
    void runConnectorTool(const QVariantMap &server, const QString &toolName, const QJsonObject &arguments, bool write,
                          const std::function<void(bool, const QString &)> &done);
    void resolveConnectorCall(const QString &id, bool approved);
    void releaseConnectorCalls(const QString &key, bool drop);
    bool hasPendingCard(const QString &key) const;
    void refreshCardState(const QString &key);
    // `hub` with only find_tools/call_tool, for agents without MCP-over-ACP.
    QJsonArray connectorHubServers(const QString &key, const QJsonObject &agentCaps);
    void mcpListTools(const QVariantMap &server, const std::function<void(bool, const QJsonArray &, const QString &)> &done);
    void mcpCallTool(const QVariantMap &server, const QString &tool, const QJsonObject &arguments,
                     const std::function<void(bool, const QString &)> &done);
    void mcpRequest(const QVariantMap &server, const QString &method, const QJsonObject &params,
                    const std::function<void(bool, const QJsonObject &, const QString &)> &done);
    void mcpHttpCall(const QVariantMap &server, const QString &method, const QJsonObject &params,
                     const std::function<void(bool, const QJsonObject &, const QString &)> &done);
    void mcpStdioCall(const QVariantMap &server, const QString &method, const QJsonObject &params,
                      const std::function<void(bool, const QJsonObject &, const QString &)> &done);

    MarkdownSupport *m_markdown = nullptr;
    BotsViewModel *m_bots = nullptr;
    ApprovalsViewModel *m_approvals = nullptr;
    ConnectorsViewModel *m_connectors = nullptr;
    KnowledgeViewModel *m_knowledge = nullptr;
    RoutinesViewModel *m_routines = nullptr;
    BrowsersViewModel *m_browsers = nullptr;
    ChannelViewModel *m_whatsapp = nullptr;
    QHash<QString, QJsonArray> m_mcpToolCache;
    QHash<QString, QString> m_mcpSessionIds;
    struct ChatSession {
        QString botId;
        QString topicId;
        AcpClient *client = nullptr;
        bool promptActive = false;
        bool busy = false;
        QString partial;
        QVariantList tools;
        QString activity;
        QString activityText;
        QString failure;
        QString currentTool;
        double turnStarted = 0;
        bool cardOpen = false;
        QVariantList pendingFiles;
        QStringList pendingRelays;
    };
    QHash<QString, ChatSession *> m_sessions;
    QString m_acpBot;
    QString m_acpTopic;
    bool m_acpPromptActive = false;
    struct PendingPermission {
        AcpClient *client = nullptr;
        qint64 requestId = 0;
        QVariantList options;
        QString key;
    };
    QHash<QString, PendingPermission> m_permissions;
    struct PendingConnectorCall {
        QString key;
        QString botId;
        QString topicId;
        QString serverName;
        QString toolName;
        QJsonObject arguments;
        QString title;
        bool expired = false;
        std::function<void(bool, const QString &)> done; // empty once the agent stopped waiting
    };
    QHash<QString, PendingConnectorCall> m_connectorCalls;
    hub::HubServer *m_connectorHub = nullptr;
    MessagesModel *m_messages = nullptr;
    QString m_botId;
    QString m_topicId;
    QList<QVariantMap> m_allTopics;
    QStringList m_openTabs;
    QString m_newFrom;
    QString m_partial;
    QVariantList m_partialBlocks;
    bool m_busy = false;
    QVariantList m_tools;
    QString m_activityText;
    double m_turnStarted = 0;
    QString m_currentTool;
    QString m_activity;
    QString m_failure;
    bool m_cardOpen = false;
    QVariantList m_pinned;
    QVariantList m_requests;
    QVariantList m_queue;
    bool m_queuePaused = false;
    QString m_queueReason;
    QString m_asideState;
    QString m_asideQuestion;
    QString m_asideAnswer;
    int m_contextSize = 0;
    int m_contextUsed = 0;
    int m_compactAt = 80;
    int m_compactions = 0;
    bool m_warming = false;
    bool m_shown = true;

    // Local overlay (messages sent in this build, drafts, pinned, local topics).
    QJsonObject m_local;
};

// Minimal C++ terminal widget instantiated directly by TerminalPanel.qml (real PTY output,
// simple ANSI stripping, keyboard input, scrollback and copy).
class TerminalView : public QQuickPaintedItem
{
    Q_OBJECT
    Q_PROPERTY(QObject *source READ source WRITE setSource NOTIFY changed)
    Q_PROPERTY(QString consoleId READ consoleId WRITE setConsoleId NOTIFY changed)
    Q_PROPERTY(QColor foreground READ foreground WRITE setForeground NOTIFY changed)
    Q_PROPERTY(QColor background READ background WRITE setBackground NOTIFY changed)
    Q_PROPERTY(QColor selectionColor READ selectionColor WRITE setSelectionColor NOTIFY changed)
    Q_PROPERTY(int fontSize READ fontSize WRITE setFontSize NOTIFY changed)
    Q_PROPERTY(int scrolled READ scrolled NOTIFY changed)
    Q_PROPERTY(int columns READ columns NOTIFY changed)
    Q_PROPERTY(int lines READ lines NOTIFY changed)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY changed)
public:
    explicit TerminalView(QQuickItem *parent = nullptr);
    QObject *source() const { return m_source; }
    void setSource(QObject *v);
    QString consoleId() const { return m_consoleId; }
    void setConsoleId(const QString &v);
    QColor foreground() const { return m_foreground; }
    void setForeground(const QColor &v) { m_foreground = v; update(); emit changed(); }
    QColor background() const { return m_background; }
    void setBackground(const QColor &v) { m_background = v; update(); emit changed(); }
    QColor selectionColor() const { return m_selectionColor; }
    void setSelectionColor(const QColor &v) { m_selectionColor = v; update(); emit changed(); }
    int fontSize() const { return m_fontSize; }
    void setFontSize(int v) { m_fontSize = v; update(); emit changed(); }
    int scrolled() const { return m_scroll; }
    int columns() const;
    int lines() const;
    bool hasSelection() const { return !m_raw.isEmpty(); }
    Q_INVOKABLE void copy();
    Q_INVOKABLE void scrollToBottom();

    void paint(QPainter *painter) override;

signals:
    void changed();
    void bell();

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;

private slots:
    void onSourceData(const QString &id);
    void onSourceClosed(const QString &id);

private:
    void refreshRaw();
    void rebuildLines();
    QStringList wrappedLines(int columns) const;
    void sendInput(const QString &data);

    QObject *m_source = nullptr;
    QString m_consoleId;
    QColor m_foreground = Qt::white;
    QColor m_background = Qt::black;
    QColor m_selectionColor = Qt::blue;
    int m_fontSize = 12;
    int m_scroll = 0;
    QString m_raw;
    QStringList m_lines;
};

} // namespace zabot
