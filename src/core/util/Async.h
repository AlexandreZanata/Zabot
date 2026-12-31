#pragma once

#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QThreadPool>

#include <memory>
#include <type_traits>
#include <utility>

namespace zabot::util {

// Runs `work` (disk, git, subprocess) in a worker thread and hands its result to `done` in the thread of `context`.
// `done` is not called when `context` no longer exists. Never touch objects of the caller inside `work`.
template <typename Work, typename Done>
void runInWorker(QObject *context, Work work, Done done)
{
    using Result = std::invoke_result_t<Work>;
    // The guard lives in the context's thread; only the event posted there looks at it.
    auto guard = std::make_shared<QPointer<QObject>>(context);
    QObject *relay = new QObject;
    relay->moveToThread(context->thread());
    QThreadPool::globalInstance()->start([guard, relay, work = std::move(work), done = std::move(done)]() mutable {
        auto result = std::make_shared<Result>(work());
        QMetaObject::invokeMethod(relay, [guard, relay, result, done = std::move(done)]() mutable {
            if (*guard)
                done(std::move(*result));
            relay->deleteLater();
        }, Qt::QueuedConnection);
    });
}

} // namespace zabot::util
