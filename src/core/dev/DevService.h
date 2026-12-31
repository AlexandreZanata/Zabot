#pragma once

#include "../CoreApi.h"
#include "../hub/HubServer.h"
#include "../orchestrator/OrchestratorEngine.h"
#include "../policy/PolicyEngine.h"
#include "DevStore.h"
#include "MemoryClient.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <functional>

namespace zabot::secrets { class SecretVault; }

namespace zabot::dev {

class DevSession;

// Dev mode in the core: projects, sessions, team, account spaces, GitHub, memory, disk and approvals (ADR-0022 to
// ADR-0026). One object, in the core's thread; disk and network work goes to worker threads.
class DevService : public QObject
{
    Q_OBJECT
public:
    using Callback = core::CoreApi::Callback;

    DevService(store::StoreWriter &writer, policy::PolicyEngine &policy, secrets::SecretVault *vault, const QString &dataDir,
               QObject *parent = nullptr);
    ~DevService() override;

    // False when the method does not belong to dev mode.
    bool call(const QString &method, const QJsonObject &params, const Callback &reply);
    static QStringList methods();
    static QString untitled();

    // ---- for DevSession
    DevStore &db() { return m_db; }
    QJsonObject project(const QString &id) const;
    void announce(const QString &type, const QString &sessionId, QJsonObject payload);
    void forwardEngineEvent(const QString &type, const QString &stream, const QJsonObject &payload);
    // Title of the other session that works in the project folder, or empty.
    QString folderHolder(const QString &root, const QString &exceptSession) const;
    bool mayWrite(const QString &root) const;
    void cloneProject(const QString &projectId, const Callback &reply);
    orchestrator::OrchestratorConfig engineConfig(const QString &sessionId, orchestrator::OrchestratorEngine::Options *options,
                                                  QString *error);
    QString teamVersion(const QString &sessionId) const;
    bool hasRole(const QString &sessionId, const QString &role) const;
    bool handleTool(const QString &sessionId, const hub::Principal &principal, const QString &name, const QJsonObject &args,
                    const hub::ToolReply &reply);
    void memoryContext(const QString &projectId, const QString &prompt, int maxChars, std::function<void(const QString &)> done);
    // ok = the page is stored: in the memory, or in a file while the memory is not installed.
    void remember(const QString &projectId, const QString &sessionId, const QString &path, const QString &text, const QJsonObject &attributes,
                  std::function<void(bool ok, const QString &where, const QString &error)> done);
    bool memoryReviewDue(const QString &projectId);
    void pagesForReview(const QString &projectId, std::function<void(const QString &)> done);
    void forget(const QString &sessionId);
    void enforceBudget();
    // Something waits (the memory, or a folder in use): looks again in a minute.
    void retryLater() { m_outboxTimer.start(60000); }

    QString zabotctl() const { return m_zabotctl; }
    QString sessionsFolder() const { return m_dataDir + QStringLiteral("/dev/sessions"); }
    QString toolsFolder() const { return m_dataDir + QStringLiteral("/dev/tools"); }
    QString slotsFolder() const { return m_dataDir + QStringLiteral("/workspaces"); }
    QString holdingFolder() const { return m_dataDir + QStringLiteral("/holding"); }
    QString cachesFolder() const { return m_dataDir + QStringLiteral("/caches"); }
    int maxSlots() const;
    qint64 minFreeBytes() const;

signals:
    // Event without a place in the log: progress and "read this again".
    void ephemeral(const QJsonObject &event);

private:
    using Method = void (DevService::*)(const QJsonObject &, const Callback &);
    static const QHash<QString, Method> &table();

    void projectsList(const QJsonObject &p, const Callback &reply);
    void projectsAdd(const QJsonObject &p, const Callback &reply);
    void projectsClone(const QJsonObject &p, const Callback &reply);
    void projectsUpdate(const QJsonObject &p, const Callback &reply);
    void projectsRemove(const QJsonObject &p, const Callback &reply);
    void sessionsOpen(const QJsonObject &p, const Callback &reply);
    void sessionsReopen(const QJsonObject &p, const Callback &reply);
    void sessionsGet(const QJsonObject &p, const Callback &reply);
    void sessionsSend(const QJsonObject &p, const Callback &reply);
    void sessionsStop(const QJsonObject &p, const Callback &reply);
    void sessionsRename(const QJsonObject &p, const Callback &reply);
    void sessionsClose(const QJsonObject &p, const Callback &reply);
    void sessionsChanges(const QJsonObject &p, const Callback &reply);
    void sessionsDiff(const QJsonObject &p, const Callback &reply);
    void sessionsUndo(const QJsonObject &p, const Callback &reply);
    void sessionsDeliver(const QJsonObject &p, const Callback &reply);
    void sessionsPullRequest(const QJsonObject &p, const Callback &reply);
    void teamGet(const QJsonObject &p, const Callback &reply);
    void teamSet(const QJsonObject &p, const Callback &reply);
    void agentsList(const QJsonObject &p, const Callback &reply);
    void agentsModels(const QJsonObject &p, const Callback &reply);
    void spacesList(const QJsonObject &p, const Callback &reply);
    void spacesCreate(const QJsonObject &p, const Callback &reply);
    void spacesUpdate(const QJsonObject &p, const Callback &reply);
    void spacesRemove(const QJsonObject &p, const Callback &reply);
    void spacesAddAccount(const QJsonObject &p, const Callback &reply);
    void spacesLogin(const QJsonObject &p, const Callback &reply);
    void spacesStatus(const QJsonObject &p, const Callback &reply);
    void githubAccounts(const QJsonObject &p, const Callback &reply);
    void githubRepositories(const QJsonObject &p, const Callback &reply);
    void githubLogin(const QJsonObject &p, const Callback &reply);
    void approvalsList(const QJsonObject &p, const Callback &reply);
    void approvalsDecide(const QJsonObject &p, const Callback &reply);
    void memoryStatus(const QJsonObject &p, const Callback &reply);
    void memoryInstall(const QJsonObject &p, const Callback &reply);
    void memorySearch(const QJsonObject &p, const Callback &reply);
    void memoryRead(const QJsonObject &p, const Callback &reply);
    void memoryRecent(const QJsonObject &p, const Callback &reply);
    void memoryWrite(const QJsonObject &p, const Callback &reply);
    void memoryRemove(const QJsonObject &p, const Callback &reply);
    void diskStatus(const QJsonObject &p, const Callback &reply);
    void diskScan(const QJsonObject &p, const Callback &reply);
    void diskClean(const QJsonObject &p, const Callback &reply);
    void settingsGet(const QJsonObject &p, const Callback &reply);
    void settingsSet(const QJsonObject &p, const Callback &reply);

    DevSession *session(const QString &id, const Callback *reply = nullptr);
    void allowWrites(const QString &root);
    QJsonArray team(const QString &sessionId, QString *scope = nullptr) const;
    QJsonObject sessionSummary(const QJsonObject &row) const;
    void addPolicyRule(const QString &action, const QString &target);
    bool explicitlyAllowed(const QString &action, const QString &target) const;
    QString askOwner(const QString &sessionId, const QString &kind, const QString &title, const QString &detail, const QJsonObject &request);
    void runGithub(const QString &sessionId, const QString &kind, const QJsonObject &request, std::function<void(bool, const QString &)> done);
    void githubTools(const QString &account, std::function<void(const QJsonArray &, const QString &error)> done);
    void flushOutbox();
    void writeTools();
    struct Launch {
        QString program;
        QStringList args;
        QMap<QString, QString> env;
        QString accountDir;
        QStringList readable;
        QString error;
    };
    // The agent as it runs in the login of a space (empty = the computer's own login).
    Launch launchIn(const QString &agent, const QString &spaceId, const QStringList &otherArgs = {}, const QString &otherProgram = {}) const;

    DevStore m_db;
    policy::PolicyEngine &m_policy;
    store::StoreWriter &m_writer;
    secrets::SecretVault *m_vault;
    QString m_dataDir;
    QString m_zabotctl;
    MemoryClient m_memory;
    QHash<QString, DevSession *> m_sessions;
    QHash<QString, QPair<qint64, QJsonArray>> m_githubTools;   // account -> time, tools
    QHash<QString, QPair<qint64, QJsonArray>> m_repositories;
    QHash<QString, QList<Callback>> m_cloning;
    QTimer m_outboxTimer;
    QTimer m_budgetTimer;
    bool m_flushing = false;
    bool m_budgetRunning = false;
};

} // namespace zabot::dev
