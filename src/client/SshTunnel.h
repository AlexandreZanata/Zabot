#pragma once

#include <QObject>
#include <QProcess>
#include <QString>
#include <QTimer>

namespace zabot::client {

// Non-blocking SSH Unix-socket forwarder for remote zabotd instances (ADR-0020, INV-04):
//   ssh -o BatchMode=yes -o ExitOnForwardFailure=yes -N -L <localSock>:<remoteSock> <host>
class SshTunnel : public QObject
{
    Q_OBJECT
public:
    explicit SshTunnel(QObject *parent = nullptr);
    ~SshTunnel() override;

    void setSshBinary(const QString &path) { m_sshBin = path; }
    QString sshBinary() const;

    bool start(const QString &remoteHost, const QString &remoteSocketPath,
               const QString &localSocketPath, QString *error = nullptr);
    void stop();

    bool isRunning() const { return m_proc && m_proc->state() != QProcess::NotRunning; }
    QString localSocketPath() const { return m_localSocket; }
    QString remoteHost() const { return m_remoteHost; }

    // Builds the ssh argument list (exposed for unit tests).
    static QStringList buildArgs(const QString &remoteHost, const QString &remoteSocketPath,
                                 const QString &localSocketPath);

signals:
    void ready(const QString &localSocketPath);
    void failed(const QString &reason);
    void stopped();

private:
    QString m_sshBin;
    QString m_remoteHost;
    QString m_localSocket;
    QProcess *m_proc = nullptr;
    QTimer m_readyProbe;
    int m_probeTicks = 0;
};

} // namespace zabot::client
