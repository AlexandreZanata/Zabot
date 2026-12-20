#pragma once

#include <QJsonObject>
#include <QObject>
#include <QString>

#include <functional>

namespace zabot::core {

constexpr int kCoreRpcMajorVersion = 1;
constexpr int kCoreRpcMinorVersion = 0;

// Protocol error codes aligned with docs/protocol/core-rpc.md.
constexpr int kErrVersionMismatch = -32050;
constexpr int kErrDraining = -32060;
constexpr int kErrOverloaded = -32070;
constexpr int kErrPolicyDenied = -32003;
constexpr int kErrUnauthorized = -32001;

// Abstract non-blocking facade for core-rpc v1 (ADR-0001, ADR-0016, INV-04).
// Implemented by InProcessCore (daemon / embedded) and RemoteCore (thin UI / CLI over core.sock).
class CoreApi : public QObject
{
    Q_OBJECT
public:
    using Callback = std::function<void(bool ok, const QJsonObject &result, int errorCode, const QString &errorMsg)>;

    explicit CoreApi(QObject *parent = nullptr) : QObject(parent) {}
    ~CoreApi() override = default;

    virtual void call(const QString &method, const QJsonObject &params, Callback cb) = 0;

signals:
    void eventReceived(const QJsonObject &event);
    void connectionStateChanged(bool connected);
};

} // namespace zabot::core
