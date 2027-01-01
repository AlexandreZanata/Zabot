#include "RunSupport.h"
#include <sys/prctl.h>
#include "ProcessTask.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <csignal>
#include <sys/types.h>
#include <unistd.h>

namespace zabot::goals {

QString ProcessResult::describe() const
{
    if (!started)
        return QStringLiteral("não iniciou: %1").arg(error);
    if (cancelled)
        return QStringLiteral("cancelado");
    if (timedOut)
        return QStringLiteral("tempo limite excedido");
    return QStringLiteral("código de saída %1").arg(exitCode);
}

ProcessTask *ProcessTask::start(QObject *context, const Options &opts, Done done)
{
    auto *t = new ProcessTask(context, opts, std::move(done));
    t->begin();
    return t;
}

ProcessTask *ProcessTask::shell(QObject *context, const QString &command, const QString &cwd, int timeoutMs,
                                const QProcessEnvironment &env, const QString &logPath, Done done)
{
    Options o;
    o.program = QStringLiteral("/bin/sh");
    o.args = { QStringLiteral("-c"), command };
    o.cwd = cwd;
    o.timeoutMs = timeoutMs;
    o.env = env;
    o.logPath = logPath;
    return start(context, o, std::move(done));
}

ProcessTask::ProcessTask(QObject *context, const Options &opts, Done done)
    : QObject(context), m_context(context), m_opts(opts), m_done(std::move(done))
{
    m_timeout.setSingleShot(true);
    m_killTimer.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this]() {
        m_result.timedOut = true;
        killGroup(SIGTERM);
        m_killTimer.start(5000);
    });
    connect(&m_killTimer, &QTimer::timeout, this, [this]() { killGroup(SIGKILL); });
    connect(&m_proc, &QProcess::readyReadStandardOutput, this, &ProcessTask::onReadyRead);
    connect(&m_proc, &QProcess::finished, this, &ProcessTask::onFinished);
    connect(&m_proc, &QProcess::errorOccurred, this, &ProcessTask::onError);
    connect(&m_proc, &QProcess::started, this, [this]() {
        m_pid = m_proc.processId();
        if (m_result.cancelled) {
            killGroup(SIGTERM);
            if (!m_killTimer.isActive())
                m_killTimer.start(5000);
        }
    });
}

ProcessTask::~ProcessTask()
{
    if (m_proc.state() != QProcess::NotRunning) {
        killGroup(SIGKILL);
        m_proc.disconnect(this);
        m_proc.kill();
        m_proc.waitForFinished(500);
    }
}

void ProcessTask::begin()
{
    m_startedAt = QDateTime::currentMSecsSinceEpoch();
    m_proc.setProgram(m_opts.program);
    m_proc.setArguments(m_opts.args);
    m_proc.setWorkingDirectory(m_opts.cwd);
    m_proc.setProcessEnvironment(m_opts.env);
    m_proc.setProcessChannelMode(QProcess::MergedChannels);
    m_proc.setChildProcessModifier([parent = ::getpid()]() {
        if (::setpgid(0, 0) || ::prctl(PR_SET_PDEATHSIG, SIGKILL) || ::getppid() != parent)
            ::_exit(126);
    });
    if (m_opts.stdinData.isEmpty())
        m_proc.setStandardInputFile(QProcess::nullDevice());
    if (!m_opts.logPath.isEmpty())
        QDir().mkpath(QFileInfo(m_opts.logPath).absolutePath());
    m_proc.start();
    if (!m_opts.stdinData.isEmpty()) {
        m_proc.write(m_opts.stdinData);
        m_proc.closeWriteChannel();
    }
    if (m_opts.timeoutMs > 0)
        m_timeout.start(m_opts.timeoutMs);
}

void ProcessTask::onReadyRead()
{
    const QByteArray chunk = m_proc.readAllStandardOutput();
    if (chunk.isEmpty())
        return;
    runs::appendLog(m_opts.logPath, chunk);
    m_result.output += chunk;
    if (m_result.output.size() > m_opts.tailLimit)
        m_result.output = m_result.output.right(m_opts.tailLimit);
}

void ProcessTask::onFinished(int exitCode, QProcess::ExitStatus status)
{
    onReadyRead();
    m_result.started = true;
    m_result.exitCode = status == QProcess::NormalExit ? exitCode : -1;
    complete();
}

void ProcessTask::onError(QProcess::ProcessError error)
{
    if (error == QProcess::FailedToStart) {
        m_result.started = false;
        m_result.error = m_proc.errorString();
        complete();
    }
}

void ProcessTask::cancel()
{
    if (m_completed)
        return;
    m_result.cancelled = true;
    if (m_proc.state() == QProcess::NotRunning) {
        complete();
        return;
    }
    killGroup(SIGTERM);
    m_killTimer.start(5000);
}

void ProcessTask::killGroup(int sig)
{
    const qint64 pid = m_pid > 0 ? m_pid : m_proc.processId();
    if (pid > 0) {
        ::kill(pid_t(-pid), sig);
        ::kill(pid_t(pid), sig);
    }
}

void ProcessTask::complete()
{
    if (m_completed)
        return;
    m_completed = true;
    m_timeout.stop();
    m_killTimer.stop();
    m_result.durationMs = QDateTime::currentMSecsSinceEpoch() - m_startedAt;
    // Kill any children left over in the group.
    if (m_result.started)
        killGroup(SIGKILL);
    Done done = std::move(m_done);
    const ProcessResult result = m_result;
    deleteLater();
    if (done && m_context)
        done(result);
}

} // namespace zabot::goals
