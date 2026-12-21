#pragma once

#include "../policy/PolicyEngine.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>

namespace zabot::scm {

struct PrCreateRequest {
    QString repoDir;
    QString title;
    QString body;
    QString baseBranch;
    QString headBranch;
    bool draft = true;
};

struct ScmResult {
    bool ok = false;
    bool blockedByPolicy = false;
    QString text;
    QJsonObject json;
    QJsonArray jsonArray;
    QString error;
};

// Asynchronous GitHub CLI (`gh`) provider for draft PRs, CI checks, review comments, and
// PolicyEngine-gated merges (ADR-0020, INV-04, INV-08).
class ScmProvider : public QObject
{
    Q_OBJECT
public:
    explicit ScmProvider(QObject *parent = nullptr);

    void setGhBinary(const QString &path) { m_ghBin = path; }
    QString ghBinary() const;
    bool available() const;

    void setPolicyEngine(const policy::PolicyEngine *engine) { m_policy = engine; }

    using Callback = std::function<void(const ScmResult &)>;

    void createDraftPr(const PrCreateRequest &req, Callback cb);
    void listChecks(const QString &repoDir, const QString &prRef, Callback cb);
    void listReviewComments(const QString &repoDir, const QString &prRef, Callback cb);
    void mergePr(const QString &repoDir, const QString &prRef, const QString &method, Callback cb);

private:
    void runGhAsync(const QString &cwd, const QStringList &args, bool parseJson, Callback cb);
    bool checkPolicy(const QString &action, const QString &target, QString *reason) const;

    QString m_ghBin;
    const policy::PolicyEngine *m_policy = nullptr;
};

} // namespace zabot::scm
