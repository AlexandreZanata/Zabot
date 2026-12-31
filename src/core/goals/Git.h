#pragma once

#include "ProcessTask.h"

#include <QList>
#include <QStringList>

#include <functional>
#include <memory>

namespace zabot::goals {

// Asynchronous git commands (ProcessTask), with a stable environment and no interactive prompts.
namespace git {

QProcessEnvironment environment();

// The given git arguments, preceded by the settings that every git call of the engine uses.
QStringList hardened(const QStringList &args);

ProcessTask *run(QObject *context, const QString &cwd, const QStringList &args,
                 ProcessTask::Done done, int timeoutMs = 300000);

// Runs the steps in order and stops at the first error. err describes the step that failed.
void sequence(QObject *context, const QString &cwd, const QList<QStringList> &steps,
              std::function<void(bool ok, const QString &err)> done);

// Commit arguments with the engine's fixed identity (internal commits on zabot/goal/*).
QStringList commitArgs(const QString &message);
// commit-tree arguments with the same identity: a commit of <tree> on top of <parent>, without touching a worktree.
QStringList commitTreeArgs(const QString &tree, const QString &parent, const QString &message);

QStringList splitZ(const QByteArray &output);

} // namespace git
} // namespace zabot::goals
