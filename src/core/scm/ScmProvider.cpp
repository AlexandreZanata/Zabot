#include "ScmProvider.h"

#include "../i18n/Translator.h"
#include "../secrets/SecretVault.h"

#include <QJsonDocument>
#include <QProcess>
#include <QStandardPaths>

namespace zabot::scm {

ScmProvider::ScmProvider(QObject *parent) : QObject(parent) {}

QString ScmProvider::ghBinary() const
{
    if (!m_ghBin.isEmpty())
        return m_ghBin;
    return QStandardPaths::findExecutable(QStringLiteral("gh"));
}

bool ScmProvider::available() const
{
    return !ghBinary().isEmpty();
}

bool ScmProvider::checkPolicy(const QString &action, const QString &target, QString *reason) const
{
    if (!m_policy) {
        // Fail-closed for destructive/external operations when no policy engine is bound (INV-08).
        if (action == QLatin1String("pr.merge") || action == QLatin1String("git.push")) {
            if (reason) *reason = i18n::tr("policy.default_ask", { action });
            return false;
        }
        return true;
    }
    const auto d = m_policy->evaluate(action, target);
    if (d.effect == policy::Effect::Allow)
        return true;
    if (reason) *reason = d.reason;
    return false;
}

void ScmProvider::runGhAsync(const QString &cwd, const QStringList &args, bool parseJson, Callback cb)
{
    const QString bin = ghBinary();
    if (bin.isEmpty()) {
        ScmResult r;
        r.error = i18n::tr("scm.gh_missing");
        if (cb) cb(r);
        return;
    }
    auto *proc = new QProcess(this);
    proc->setWorkingDirectory(cwd);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [proc, args, parseJson, cb](int exitCode, QProcess::ExitStatus status) {
        ScmResult r;
        const QString out = secrets::Redactor::instance().redact(QString::fromUtf8(proc->readAllStandardOutput()).trimmed());
        const QString err = secrets::Redactor::instance().redact(QString::fromUtf8(proc->readAllStandardError()).trimmed());
        proc->deleteLater();
        if (status != QProcess::NormalExit || exitCode != 0) {
            r.ok = false;
            r.text = out;
            r.error = i18n::tr("scm.failed", { args.value(0), err.isEmpty() ? out : err });
            if (cb) cb(r);
            return;
        }
        r.ok = true;
        r.text = out;
        if (parseJson && !out.isEmpty()) {
            const QJsonDocument doc = QJsonDocument::fromJson(out.toUtf8());
            if (doc.isObject())
                r.json = doc.object();
            else if (doc.isArray())
                r.jsonArray = doc.array();
        }
        if (cb) cb(r);
    });
    connect(proc, &QProcess::errorOccurred, this, [proc, args, cb](QProcess::ProcessError) {
        if (proc->state() != QProcess::NotRunning)
            return;
        ScmResult r;
        r.error = i18n::tr("scm.failed", { args.value(0), proc->errorString() });
        proc->deleteLater();
        if (cb) cb(r);
    });
    proc->start(bin, args);
}

void ScmProvider::createDraftPr(const PrCreateRequest &req, Callback cb)
{
    QString polReason;
    if (!checkPolicy(QStringLiteral("git.push"), req.headBranch.isEmpty() ? QStringLiteral("*") : req.headBranch, &polReason)) {
        ScmResult r;
        r.blockedByPolicy = true;
        r.error = i18n::tr("scm.policy_blocked", { QStringLiteral("git.push"), polReason });
        if (cb) cb(r);
        return;
    }
    QStringList args{ QStringLiteral("pr"), QStringLiteral("create"),
                      QStringLiteral("--title"), req.title,
                      QStringLiteral("--body"), req.body };
    if (req.draft)
        args << QStringLiteral("--draft");
    if (!req.baseBranch.isEmpty())
        args << QStringLiteral("--base") << req.baseBranch;
    if (!req.headBranch.isEmpty())
        args << QStringLiteral("--head") << req.headBranch;
    runGhAsync(req.repoDir, args, false, std::move(cb));
}

void ScmProvider::listChecks(const QString &repoDir, const QString &prRef, Callback cb)
{
    QStringList args{ QStringLiteral("pr"), QStringLiteral("checks") };
    if (!prRef.isEmpty())
        args << prRef;
    args << QStringLiteral("--json") << QStringLiteral("name,state,bucket,link");
    runGhAsync(repoDir, args, true, std::move(cb));
}

void ScmProvider::listReviewComments(const QString &repoDir, const QString &prRef, Callback cb)
{
    QStringList args{ QStringLiteral("pr"), QStringLiteral("view") };
    if (!prRef.isEmpty())
        args << prRef;
    args << QStringLiteral("--json") << QStringLiteral("reviews,comments");
    runGhAsync(repoDir, args, true, std::move(cb));
}

void ScmProvider::mergePr(const QString &repoDir, const QString &prRef, const QString &method, Callback cb)
{
    QString polReason;
    if (!checkPolicy(QStringLiteral("pr.merge"), prRef.isEmpty() ? QStringLiteral("*") : prRef, &polReason)) {
        ScmResult r;
        r.blockedByPolicy = true;
        r.error = i18n::tr("scm.policy_blocked", { QStringLiteral("pr.merge"), polReason });
        if (cb) cb(r);
        return;
    }
    QStringList args{ QStringLiteral("pr"), QStringLiteral("merge") };
    if (!prRef.isEmpty())
        args << prRef;
    const QString m = method.trimmed().toLower();
    if (m == QLatin1String("rebase")) args << QStringLiteral("--rebase");
    else if (m == QLatin1String("merge")) args << QStringLiteral("--merge");
    else args << QStringLiteral("--squash");
    runGhAsync(repoDir, args, false, std::move(cb));
}

} // namespace zabot::scm
