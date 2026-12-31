#pragma once

#include "../../core/CoreApi.h"

#include <QJSValue>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

namespace zabot::ui {

// The `Dev` object of the dev screen (ADR-0022, EXT-1). It keeps the lists that several parts of the screen show and
// passes every other request to the core. Nothing here waits: answers come back later, in the UI thread (INV-04).
class DevViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)
    Q_PROPERTY(QString error READ error NOTIFY readyChanged)
    Q_PROPERTY(QVariantList projects READ projects NOTIFY projectsChanged)
    Q_PROPERTY(QVariantList agents READ agents NOTIFY agentsChanged)
    Q_PROPERTY(QVariantList spaces READ spaces NOTIFY spacesChanged)
    /// Logins in folders of other screens that no space uses yet: {agent, title, dir, old}.
    Q_PROPERTY(QVariantList foundAccounts READ foundAccounts NOTIFY spacesChanged)
    Q_PROPERTY(QVariantMap github READ github NOTIFY githubChanged)
    Q_PROPERTY(QVariantMap disk READ disk NOTIFY diskChanged)
    Q_PROPERTY(QVariantMap memory READ memory NOTIFY memoryChanged)
public:
    explicit DevViewModel(QObject *parent = nullptr);

    void setCore(core::CoreApi *core, const QString &dataDir);
    core::CoreApi *core() const { return m_core; }
    static DevViewModel *instance() { return s_instance; }
    ~DevViewModel() override;

    bool ready() const { return m_ready; }
    QString error() const { return m_error; }
    QVariantList projects() const { return m_projects; }
    QVariantList agents() const { return m_agents; }
    QVariantList spaces() const { return m_spaces; }
    QVariantList foundAccounts() const { return m_foundAccounts; }
    QVariantMap github() const { return m_github; }
    QVariantMap disk() const { return m_disk; }
    QVariantMap memory() const { return m_memory; }

    // `done(ok, result, error)` is not called when `owner` no longer exists. Without `done`, a failure becomes a notice.
    Q_INVOKABLE void call(QObject *owner, const QString &method, const QVariantMap &params, const QJSValue &done = QJSValue());
    Q_INVOKABLE void refreshGithub();
    Q_INVOKABLE void refreshDisk();
    Q_INVOKABLE void refreshAgents();
    Q_INVOKABLE QVariantMap project(const QString &projectId) const;
    // {session, project}, or empty when the session was closed.
    Q_INVOKABLE QVariantMap session(const QString &sessionId) const;
    // The line that a terminal of Zabot runs for the owner to sign in: the password never goes through Zabot.
    Q_INVOKABLE QString loginCommand(const QString &spaceId, const QString &agent, const QString &action) const;
    Q_INVOKABLE static QString localPath(const QUrl &url);

signals:
    void readyChanged();
    void projectsChanged();
    void agentsChanged();
    void spacesChanged();
    void githubChanged();
    void diskChanged();
    void memoryChanged();
    void failed(const QString &message);
    // Every event of the dev mode, as it arrives.
    void event(const QString &type, const QString &sessionId, const QVariantMap &payload);

private:
    void onEvent(const QJsonObject &event);
    void fetch(const QString &method, const std::function<void(const QJsonObject &)> &use);
    void refreshProjects();
    void refreshSpaces();
    void refreshMemory();

    static DevViewModel *s_instance;
    core::CoreApi *m_core = nullptr;
    QString m_dataDir;
    bool m_ready = false;
    QString m_error;
    QTimer m_projectsTimer;
    QVariantList m_projects;
    QVariantList m_agents;
    QVariantList m_spaces;
    QVariantList m_foundAccounts;
    QVariantMap m_github;
    QVariantMap m_disk;
    QVariantMap m_memory;
};

} // namespace zabot::ui
