#include "AcpTerminalHost.h"

#include "../AcpClient.h"
#include "../i18n/Translator.h"
#include "../secrets/SecretVault.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QProcessEnvironment>
#include <QUuid>

namespace zabot::acp {

AcpTerminalHost::AcpTerminalHost(QObject *parent)
    : QObject(parent)
{
}

AcpTerminalHost::~AcpTerminalHost()
{
    releaseAll();
}

int AcpTerminalHost::activeCount() const
{
    int count = 0;
    for (const Term *t : m_terms) {
        if (!t->exited)
            ++count;
    }
    return count;
}

void AcpTerminalHost::releaseAll()
{
    const QList<QString> ids = m_terms.keys();
    for (const QString &id : ids) {
        Term *t = m_terms.take(id);
        if (!t)
            continue;
        if (t->proc && t->proc->state() != QProcess::NotRunning) {
            t->proc->kill();
            t->proc->waitForFinished(500);
        }
        delete t->proc;
        delete t;
    }
}

void AcpTerminalHost::handleRequest(const QString &method, const QJsonObject &params, ReplyCallback reply)
{
    if (method == QLatin1String("terminal/create"))
        handleCreate(params, std::move(reply));
    else if (method == QLatin1String("terminal/output"))
        handleOutput(params, std::move(reply));
    else if (method == QLatin1String("terminal/wait_for_exit"))
        handleWaitForExit(params, std::move(reply));
    else if (method == QLatin1String("terminal/kill"))
        handleKill(params, std::move(reply));
    else if (method == QLatin1String("terminal/release"))
        handleRelease(params, std::move(reply));
    else if (reply)
        reply(false, QJsonObject(), i18n::tr("acp.method_unsupported", { method }));
}

void AcpTerminalHost::appendOutput(Term *t, const QByteArray &chunk)
{
    if (!t || chunk.isEmpty())
        return;
    const QByteArray redacted = secrets::Redactor::instance().redactBytes(chunk);
    const int limit = t->outputByteLimit > 0 ? qMin(t->outputByteLimit, m_maxOutputBytes) : m_maxOutputBytes;
    t->output.append(redacted);
    if (t->output.size() > limit) {
        t->output = t->output.right(limit);
        t->truncated = true;
    }
}

void AcpTerminalHost::finishWaiters(Term *t)
{
    QJsonObject res;
    res.insert(QStringLiteral("exitCode"), t->exitCode);
    if (!t->signalName.isEmpty())
        res.insert(QStringLiteral("signal"), t->signalName);
    const auto waiters = std::move(t->waiters);
    t->waiters.clear();
    for (const auto &cb : waiters) {
        if (cb) cb(true, res, QString());
    }
}

void AcpTerminalHost::handleCreate(const QJsonObject &params, ReplyCallback reply)
{
    if (activeCount() >= m_maxConcurrent) {
        if (reply) reply(false, QJsonObject(), i18n::tr("acp.term_limit"));
        return;
    }

    const QString command = params.value(QStringLiteral("command")).toString().trimmed();
    if (command.isEmpty()) {
        if (reply) reply(false, QJsonObject(), i18n::tr("acp.term_cmd_required"));
        return;
    }

    QStringList args;
    const QJsonArray arr = params.value(QStringLiteral("args")).toArray();
    for (const QJsonValue &v : arr)
        args << v.toString();

    const QString cmdLine = (QStringList{ command } + args).join(' ');
    if (m_policy) {
        const policy::PolicyDecision dec = m_policy->evaluate(QStringLiteral("exec"), cmdLine, m_agentId);
        if (dec.effect == policy::Effect::Deny) {
            if (reply) reply(false, QJsonObject(), i18n::tr("acp.exec_denied", { command, dec.reason }));
            return;
        }
        if (dec.effect == policy::Effect::Ask) {
            if (reply) reply(false, QJsonObject(), i18n::tr("acp.exec_needs_approval", { command, dec.reason }));
            return;
        }
    }

    QString cwd = params.value(QStringLiteral("cwd")).toString();
    if (cwd.isEmpty() && !m_allowedRoots.isEmpty())
        cwd = m_allowedRoots.first();

    QString program = command;
    QStringList runArgs = args;
    if (!m_sandboxBin.isEmpty() && QFileInfo::exists(m_sandboxBin)) {
        QStringList sbArgs;
        sbArgs << QStringLiteral("--ro") << QStringLiteral("/usr")
               << QStringLiteral("--ro") << QStringLiteral("/lib")
               << QStringLiteral("--ro") << QStringLiteral("/lib64")
               << QStringLiteral("--ro") << QStringLiteral("/bin")
               << QStringLiteral("--ro") << QStringLiteral("/sbin")
               << QStringLiteral("--ro") << QStringLiteral("/etc")
               << QStringLiteral("--ro") << QStringLiteral("/proc")
               << QStringLiteral("--ro") << QStringLiteral("/dev")
               << QStringLiteral("--rw") << QStringLiteral("/tmp")
               << QStringLiteral("--rw") << QStringLiteral("/var/tmp");
        for (const QString &root : m_allowedRoots)
            sbArgs << QStringLiteral("--rw") << root;
        if (!cwd.isEmpty())
            sbArgs << QStringLiteral("--rw") << cwd;
        sbArgs << QStringLiteral("--") << command;
        sbArgs += args;
        program = m_sandboxBin;
        runArgs = sbArgs;
    }

    auto *t = new Term;
    t->id = QStringLiteral("term-%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces).left(12));
    t->outputByteLimit = params.value(QStringLiteral("outputByteLimit")).toInt(0);
    t->proc = new QProcess(this);
    if (!cwd.isEmpty())
        t->proc->setWorkingDirectory(cwd);
    t->proc->setProcessChannelMode(QProcess::MergedChannels);

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QJsonArray envArr = params.value(QStringLiteral("env")).toArray();
    for (const QJsonValue &ev : envArr) {
        const QJsonObject eo = ev.toObject();
        const QString name = eo.value(QStringLiteral("name")).toString();
        if (!name.isEmpty())
            env.insert(name, eo.value(QStringLiteral("value")).toString());
    }
    t->proc->setProcessEnvironment(env);

    const QString tid = t->id;
    connect(t->proc, &QProcess::readyReadStandardOutput, this, [this, tid]() {
        Term *cur = m_terms.value(tid, nullptr);
        if (cur && cur->proc)
            appendOutput(cur, cur->proc->readAllStandardOutput());
    });
    connect(t->proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, tid](int code, QProcess::ExitStatus status) {
        Term *cur = m_terms.value(tid, nullptr);
        if (!cur)
            return;
        if (cur->proc)
            appendOutput(cur, cur->proc->readAllStandardOutput());
        cur->exited = true;
        cur->exitCode = code;
        if (status == QProcess::CrashExit)
            cur->signalName = QStringLiteral("SIGKILL");
        finishWaiters(cur);
    });
    connect(t->proc, &QProcess::errorOccurred, this, [this, tid](QProcess::ProcessError) {
        Term *cur = m_terms.value(tid, nullptr);
        if (!cur || cur->exited)
            return;
        cur->exited = true;
        cur->exitCode = 127;
        finishWaiters(cur);
    });

    m_terms.insert(tid, t);
    t->proc->start(program, runArgs);

    QJsonObject res;
    res.insert(QStringLiteral("terminalId"), tid);
    if (reply) reply(true, res, QString());
}

void AcpTerminalHost::handleOutput(const QJsonObject &params, ReplyCallback reply)
{
    const QString id = params.value(QStringLiteral("terminalId")).toString();
    Term *t = m_terms.value(id, nullptr);
    if (!t) {
        if (reply) reply(false, QJsonObject(), i18n::tr("acp.term_unknown", { id }));
        return;
    }
    QJsonObject res;
    res.insert(QStringLiteral("output"), QString::fromUtf8(t->output));
    res.insert(QStringLiteral("truncated"), t->truncated);
    if (t->exited) {
        QJsonObject exitStatus;
        exitStatus.insert(QStringLiteral("exitCode"), t->exitCode);
        if (!t->signalName.isEmpty())
            exitStatus.insert(QStringLiteral("signal"), t->signalName);
        res.insert(QStringLiteral("exitStatus"), exitStatus);
    }
    if (reply) reply(true, res, QString());
}

void AcpTerminalHost::handleWaitForExit(const QJsonObject &params, ReplyCallback reply)
{
    const QString id = params.value(QStringLiteral("terminalId")).toString();
    Term *t = m_terms.value(id, nullptr);
    if (!t) {
        if (reply) reply(false, QJsonObject(), i18n::tr("acp.term_unknown", { id }));
        return;
    }
    if (t->exited) {
        QJsonObject res;
        res.insert(QStringLiteral("exitCode"), t->exitCode);
        if (!t->signalName.isEmpty())
            res.insert(QStringLiteral("signal"), t->signalName);
        if (reply) reply(true, res, QString());
        return;
    }
    if (reply)
        t->waiters.append(std::move(reply));
}

void AcpTerminalHost::handleKill(const QJsonObject &params, ReplyCallback reply)
{
    const QString id = params.value(QStringLiteral("terminalId")).toString();
    Term *t = m_terms.value(id, nullptr);
    if (!t) {
        if (reply) reply(false, QJsonObject(), i18n::tr("acp.term_unknown", { id }));
        return;
    }
    if (t->proc && t->proc->state() != QProcess::NotRunning)
        t->proc->kill();
    if (reply) reply(true, QJsonObject(), QString());
}

void AcpTerminalHost::handleRelease(const QJsonObject &params, ReplyCallback reply)
{
    const QString id = params.value(QStringLiteral("terminalId")).toString();
    Term *t = m_terms.take(id);
    if (t) {
        if (t->proc && t->proc->state() != QProcess::NotRunning) {
            QProcess *p = t->proc;
            connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), p, &QObject::deleteLater);
            p->kill();
        } else {
            delete t->proc;
        }
        delete t;
    }
    if (reply) reply(true, QJsonObject(), QString());
}

void AcpTerminalHost::attachSecurity(AcpClient *client, policy::PolicyEngine *policy,
                                     AcpTerminalHost *terminal, const QString &agentId)
{
    if (!client)
        return;
    if (policy) {
        client->setPolicyCheck([policy, agentId](const QString &action, const QString &target, QString *reason) {
            const auto dec = policy->evaluate(action, target, agentId);
            if (dec.effect == policy::Effect::Allow)
                return true;
            if (reason)
                *reason = i18n::tr("acp.fs_policy_denied", { action, target, dec.reason });
            return false;
        });
    }
    client->setRedactor([](const QByteArray &in) {
        return secrets::Redactor::instance().redactBytes(in);
    });
    if (terminal) {
        terminal->setPolicyEngine(policy);
        terminal->setAgentId(agentId);
        client->setTerminalHandler([terminal](const QString &method, const QJsonObject &params,
                                              AcpClient::TerminalReply reply) {
            terminal->handleRequest(method, params, std::move(reply));
        });
    }
}

} // namespace zabot::acp
