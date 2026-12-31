#include "DevViewModel.h"

#include <QCoreApplication>
#include <QJSEngine>
#include <QJsonArray>
#include <QJsonObject>
#include <QPointer>
#include <QUrl>
#include <QtQml/qqml.h>

namespace zabot::ui {

DevViewModel *DevViewModel::s_instance = nullptr;

DevViewModel::DevViewModel(QObject *parent) : QObject(parent)
{
    s_instance = this;
    m_projectsTimer.setSingleShot(true);
    m_projectsTimer.setInterval(30); // several events of one action become one request
    connect(&m_projectsTimer, &QTimer::timeout, this, &DevViewModel::refreshProjects);
}

DevViewModel::~DevViewModel()
{
    s_instance = nullptr;
}

void DevViewModel::setCore(core::CoreApi *core, const QString &dataDir)
{
    m_core = core;
    m_dataDir = dataDir;
    connect(core, &core::CoreApi::eventReceived, this, &DevViewModel::onEvent);
    // Answered as soon as the core is open; the error of a core that did not open comes here too.
    m_core->call(QStringLiteral("projects/list"), {}, [this](bool ok, const QJsonObject &r, int, const QString &error) {
        m_ready = ok;
        m_error = ok ? QString() : error;
        m_projects = r.value("projects").toArray().toVariantList();
        emit projectsChanged();
        emit readyChanged();
        if (!ok)
            return;
        refreshAgents();
        refreshSpaces();
        refreshMemory();
        refreshDisk();
        refreshGithub();
    });
}

void DevViewModel::fetch(const QString &method, const std::function<void(const QJsonObject &)> &use)
{
    if (!m_core)
        return;
    m_core->call(method, {}, [this, use](bool ok, const QJsonObject &r, int, const QString &error) {
        if (ok)
            use(r);
        else
            emit failed(error);
    });
}

void DevViewModel::refreshProjects()
{
    fetch(QStringLiteral("projects/list"), [this](const QJsonObject &r) {
        m_projects = r.value("projects").toArray().toVariantList();
        emit projectsChanged();
    });
}

void DevViewModel::refreshAgents()
{
    fetch(QStringLiteral("agents/list"), [this](const QJsonObject &r) {
        m_agents = r.value("agents").toArray().toVariantList();
        emit agentsChanged();
    });
}

void DevViewModel::refreshSpaces()
{
    fetch(QStringLiteral("spaces/list"), [this](const QJsonObject &r) {
        m_spaces = r.value("spaces").toArray().toVariantList();
        m_foundAccounts = r.value("found").toArray().toVariantList();
        emit spacesChanged();
    });
}

void DevViewModel::refreshGithub()
{
    fetch(QStringLiteral("github/accounts"), [this](const QJsonObject &r) {
        m_github = r.toVariantMap();
        emit githubChanged();
    });
}

void DevViewModel::refreshDisk()
{
    fetch(QStringLiteral("disk/status"), [this](const QJsonObject &r) {
        m_disk = r.toVariantMap();
        emit diskChanged();
    });
}

void DevViewModel::refreshMemory()
{
    fetch(QStringLiteral("memory/status"), [this](const QJsonObject &r) {
        m_memory = r.toVariantMap();
        emit memoryChanged();
    });
}

void DevViewModel::call(QObject *owner, const QString &method, const QVariantMap &params, const QJSValue &done)
{
    if (!m_core)
        return;
    const bool owned = owner != nullptr;
    m_core->call(method, QJsonObject::fromVariantMap(params),
                 [this, owned, owner = QPointer<QObject>(owner), done](bool ok, const QJsonObject &r, int, const QString &error) {
        if (!done.isCallable()) {
            if (!ok && !error.isEmpty())
                emit failed(error);
            return;
        }
        if (owned && !owner)
            return;
        QJSEngine *engine = qjsEngine(owned ? owner.data() : this);
        if (!engine)
            return;
        const QJSValue result = done.call({ QJSValue(ok), engine->toScriptValue(r.toVariantMap()), QJSValue(error) });
        if (result.isError())
            qWarning("dev screen: %s", qPrintable(result.toString()));
    });
}

void DevViewModel::onEvent(const QJsonObject &e)
{
    const QString type = e.value("type").toString();
    const bool dev = type.startsWith(QLatin1String("dev."));
    if (!dev && !type.startsWith(QLatin1String("workspaces.")))
        return;
    const QJsonObject payload = e.value("payload").toObject();
    if (type == QLatin1String("dev.projects_changed") || type == QLatin1String("dev.session_changed")
        || type == QLatin1String("dev.approvals_changed") || type == QLatin1String("dev.changes_updated"))
        m_projectsTimer.start();
    else if (type == QLatin1String("dev.spaces_changed"))
        refreshSpaces();
    else if (type == QLatin1String("dev.memory_changed"))
        refreshMemory();
    else if (type == QLatin1String("dev.disk_changed") || type == QLatin1String("workspaces.cleaned"))
        refreshDisk();
    else if (type == QLatin1String("dev.github_accounts"))
        refreshGithub();
    if (dev)
        emit event(type, payload.value("session_id").toString(), payload.toVariantMap());
}

QVariantMap DevViewModel::project(const QString &projectId) const
{
    for (const QVariant &p : m_projects) {
        if (p.toMap().value("project_id") == projectId)
            return p.toMap();
    }
    return {};
}

QVariantMap DevViewModel::session(const QString &sessionId) const
{
    for (const QVariant &p : m_projects) {
        const QVariantMap project = p.toMap();
        for (const QVariant &s : project.value("sessions").toList()) {
            if (s.toMap().value("session_id") == sessionId)
                return { { "session", s }, { "project", project } };
        }
    }
    return {};
}

QString DevViewModel::loginCommand(const QString &spaceId, const QString &agent, const QString &action) const
{
    auto quoted = [](QString t) { return QLatin1Char('\'') + t.replace(QLatin1Char('\''), QStringLiteral("'\\''")) + QLatin1Char('\''); };
    return QStringLiteral("ZABOT_DATA_DIR=%1 %2 space %3 %4 %5")
            .arg(quoted(m_dataDir), quoted(QCoreApplication::applicationDirPath() + QStringLiteral("/zabotctl")), action, spaceId.isEmpty() ? QStringLiteral("-") : quoted(spaceId), quoted(agent));
}

QString DevViewModel::localPath(const QUrl &url)
{
    return url.isLocalFile() ? url.toLocalFile() : url.toString();
}

} // namespace zabot::ui
