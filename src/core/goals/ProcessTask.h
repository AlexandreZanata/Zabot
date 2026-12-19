#pragma once

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStringList>
#include <QTimer>

#include <functional>

namespace zabot::goals {

struct ProcessResult {
    bool started = false;
    bool timedOut = false;
    bool cancelled = false;
    int exitCode = -1;
    QByteArray output;   // combined stdout+stderr; only the tail (tailLimit bytes)
    qint64 durationMs = 0;
    QString error;       // failure to start
    bool ok() const { return started && !timedOut && !cancelled && exitCode == 0; }
    QString describe() const;
};

// Runs a process asynchronously (without blocking the event loop), in its own process group,
// with a timeout. When it expires or is cancelled, the whole group gets SIGTERM and, 5 s later,
// SIGKILL. The callback is called exactly once, in the given context.
class ProcessTask : public QObject
{
    Q_OBJECT
public:
    using Done = std::function<void(const ProcessResult &)>;

    struct Options {
        QString program;
        QStringList args;
        QString cwd;
        int timeoutMs = 0;   // 0 = no limit
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        QString logPath;     // full output is appended here, if set
        int tailLimit = 65536;
        QByteArray stdinData;
    };

    static ProcessTask *start(QObject *context, const Options &opts, Done done);
    // Shortcut: /bin/sh -c <command>
    static ProcessTask *shell(QObject *context, const QString &command, const QString &cwd, int timeoutMs,
                              const QProcessEnvironment &env, const QString &logPath, Done done);

    void cancel();
    ~ProcessTask() override;

private:
    ProcessTask(QObject *context, const Options &opts, Done done);
    void begin();
    void onReadyRead();
    void onFinished(int exitCode, QProcess::ExitStatus status);
    void onError(QProcess::ProcessError error);
    void killGroup(int sig);
    void complete();

    QPointer<QObject> m_context;
    Options m_opts;
    Done m_done;
    QProcess m_proc;
    QTimer m_timeout;
    QTimer m_killTimer;
    ProcessResult m_result;
    qint64 m_startedAt = 0;
    qint64 m_pid = 0;
    bool m_completed = false;
};

} // namespace zabot::goals
