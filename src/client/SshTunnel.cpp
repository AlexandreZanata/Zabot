#include "SshTunnel.h"

#include "../core/i18n/Translator.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

namespace zabot::client {

SshTunnel::SshTunnel(QObject *parent) : QObject(parent)
{
    m_readyProbe.setInterval(100);
    connect(&m_readyProbe, &QTimer::timeout, this, [this]() {
        if (!isRunning()) {
            m_readyProbe.stop();
            return;
        }
        if (QFileInfo::exists(m_localSocket)) {
            m_readyProbe.stop();
            emit ready(m_localSocket);
            return;
        }
        if (++m_probeTicks >= 100) {
            m_readyProbe.stop();
            emit failed(i18n::tr("ssh.tunnel_failed", { m_remoteHost, QStringLiteral("socket timeout") }));
            stop();
        }
    });
}

SshTunnel::~SshTunnel()
{
    stop();
}

QString SshTunnel::sshBinary() const
{
    if (!m_sshBin.isEmpty())
        return m_sshBin;
    return QStandardPaths::findExecutable(QStringLiteral("ssh"));
}

QStringList SshTunnel::buildArgs(const QString &remoteHost, const QString &remoteSocketPath,
                                 const QString &localSocketPath)
{
    return {
        QStringLiteral("-o"), QStringLiteral("BatchMode=yes"),
        QStringLiteral("-o"), QStringLiteral("ExitOnForwardFailure=yes"),
        QStringLiteral("-o"), QStringLiteral("ServerAliveInterval=15"),
        QStringLiteral("-o"), QStringLiteral("ServerAliveCountMax=3"),
        QStringLiteral("-o"), QStringLiteral("StreamLocalBindUnlink=yes"),
        QStringLiteral("-N"),
        QStringLiteral("-L"), localSocketPath + QLatin1Char(':') + remoteSocketPath,
        remoteHost
    };
}

bool SshTunnel::start(const QString &remoteHost, const QString &remoteSocketPath,
                      const QString &localSocketPath, QString *error)
{
    stop();
    const QString bin = sshBinary();
    if (bin.isEmpty()) {
        if (error) *error = i18n::tr("ssh.missing");
        return false;
    }
    if (remoteHost.trimmed().isEmpty() || remoteSocketPath.trimmed().isEmpty() || localSocketPath.trimmed().isEmpty()) {
        if (error) *error = i18n::tr("cli.usage_hint");
        return false;
    }
    QDir().mkpath(QFileInfo(localSocketPath).absolutePath());
    QFile::remove(localSocketPath);

    m_remoteHost = remoteHost.trimmed();
    m_localSocket = localSocketPath;
    m_probeTicks = 0;

    m_proc = new QProcess(this);
    connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this](int code, QProcess::ExitStatus) {
        m_readyProbe.stop();
        const QString errText = m_proc ? QString::fromUtf8(m_proc->readAllStandardError()).trimmed() : QString();
        if (code != 0)
            emit failed(i18n::tr("ssh.tunnel_failed", { m_remoteHost, errText.isEmpty() ? QString::number(code) : errText }));
        emit stopped();
    });
    connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        if (!m_proc)
            return;
        m_readyProbe.stop();
        emit failed(i18n::tr("ssh.tunnel_failed", { m_remoteHost, m_proc->errorString() }));
    });
    m_proc->start(bin, buildArgs(m_remoteHost, remoteSocketPath, localSocketPath));
    m_readyProbe.start();
    return true;
}

void SshTunnel::stop()
{
    m_readyProbe.stop();
    if (m_proc) {
        m_proc->disconnect(this);
        if (m_proc->state() != QProcess::NotRunning) {
            m_proc->terminate();
            if (!m_proc->waitForFinished(1500))
                m_proc->kill();
        }
        m_proc->deleteLater();
        m_proc = nullptr;
    }
    if (!m_localSocket.isEmpty())
        QFile::remove(m_localSocket);
}

} // namespace zabot::client
