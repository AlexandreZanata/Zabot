#include "Delivery.h"

#include "../goals/Git.h"
#include "../util/Command.h"
#include "../workspace/Cleanup.h"
#include "../workspace/FolderSync.h"
#include "Github.h"

#include <QFileInfo>
#include <QRegularExpression>

namespace zabot::dev {

QString branchName(const QString &title, const QString &suffix)
{
    QString slug;
    for (const QChar c : title.normalized(QString::NormalizationForm_KD).toLower()) {
        if (c.isLetterOrNumber() && c.unicode() < 128)
            slug += c;
        else if (!c.isMark() && !slug.endsWith(QLatin1Char('-')))
            slug += QLatin1Char('-');
    }
    slug = slug.left(40);
    static const QRegularExpression edges(QStringLiteral("^-+|-+$"));
    slug.remove(edges);
    return QStringLiteral("zabot/%1-%2").arg(slug.isEmpty() ? QStringLiteral("trabalho") : slug, suffix);
}

RemoteTarget remoteOf(const DeliveryRequest &rq)
{
    RemoteTarget t;
    t.url = rq.remote.isEmpty() ? util::git(rq.folder, { QStringLiteral("remote"), QStringLiteral("get-url"), QStringLiteral("origin") }).text() : rq.remote;
    if (t.url.isEmpty() && !rq.githubRepo.isEmpty())
        t.url = github::cloneUrl(rq.githubRepo);
    if (t.url.isEmpty()) {
        t.error = QStringLiteral("Este projeto não está ligado a um repositório. Ligue-o ao GitHub nas opções do projeto.");
        return t;
    }
    const QString onGithub = github::repositoryFromUrl(t.url);
    if (!onGithub.isEmpty()) {
        // Always the project's repository, by https and with the project's account, whatever `origin` says about ssh.
        if (!rq.githubRepo.isEmpty() && onGithub.compare(rq.githubRepo, Qt::CaseInsensitive) != 0) {
            t.error = QStringLiteral("O `origin` da pasta é %1, mas o projeto está ligado a %2.").arg(onGithub, rq.githubRepo);
            return t;
        }
        t.url = github::cloneUrl(onGithub);
        t.token = github::tokenFor(rq.account, &t.error);
        return t;
    }
    t.local = QFileInfo(t.url).isAbsolute();
    if (t.local && !rq.allowLocalRemote)
        t.error = QStringLiteral("O remoto deste projeto é uma pasta do computador.");
    return t;
}

bool bringCommit(const DeliveryRequest &rq, const QString &commit, QString *error)
{
    const QStringList exists{ QStringLiteral("cat-file"), QStringLiteral("-e"), commit + QStringLiteral("^{commit}") };
    if (util::git(rq.folder, exists).ok())
        return true;
    const RemoteTarget target = remoteOf(rq);
    if (!target.error.isEmpty()) {
        *error = target.error;
        return false;
    }
    const workspace::RemoteAccess access{ target.token, target.local };
    // The branch may have been deleted after the merge: GitHub still gives the commit by its name.
    for (const QString &what : { QStringLiteral("refs/heads/") + rq.branch, commit }) {
        util::git(rq.folder, workspace::accessArguments(access) + QStringList{ QStringLiteral("fetch"), QStringLiteral("--no-tags"), QStringLiteral("--quiet"), target.url, what },
                  workspace::accessEnvironment(access), 600000);
        if (util::git(rq.folder, exists).ok())
            return true;
    }
    *error = QStringLiteral("O commit %1 não está mais no GitHub.").arg(commit.left(8));
    return false;
}

namespace {

QString refValue(const QString &folder, const QString &ref)
{
    return util::git(folder, { QStringLiteral("rev-parse"), QStringLiteral("--verify"), QStringLiteral("--quiet"), ref }).text();
}

QStringList sentCommits(const DeliveryRequest &rq)
{
    const QString prefix = rq.refPrefix + QStringLiteral("/sent/");
    QStringList commits;
    for (const QString &ref : util::git(rq.folder, { QStringLiteral("for-each-ref"), QStringLiteral("--format=%(refname)"), prefix }).text().split(QLatin1Char('\n')))
        commits << ref.mid(prefix.size()).section(QLatin1Char('/'), 0, 0);
    commits.removeAll(QString());
    commits.removeDuplicates();
    return commits;
}

// GitHub may have a commit of this session that was not noted down, because Zabot stopped right after sending it. The
// delivery goes on from that one: another commit on the old parent would be refused there, every time.
void goOnFromSent(DeliveryRequest &rq, const QString &url, const workspace::RemoteAccess &access)
{
    for (const QString &commit : sentCommits(rq)) {
        QString branch;
        if (commit == rq.previousCommit
            || (!rq.previousCommit.isEmpty() && util::git(rq.folder, { QStringLiteral("merge-base"), QStringLiteral("--is-ancestor"), commit, rq.previousCommit }).ok())
            || !workspace::remoteHasCommit(rq.folder, url, commit, access, &branch))
            continue;
        rq.previousCommit = commit;
        rq.continues = true;
        // The name comes from the title, which may be another one now. Never a branch that is not of this session.
        if (branch.startsWith(QStringLiteral("zabot/")) && branch.section(QLatin1Char('-'), -1) == rq.branch.section(QLatin1Char('-'), -1))
            rq.branch = branch;
    }
}

} // namespace

DeliveryResult deliver(const DeliveryRequest &request)
{
    DeliveryResult r;
    DeliveryRequest rq = request;
    const RemoteTarget target = remoteOf(rq);
    r.remote = target.url;
    if (!target.error.isEmpty()) {
        r.error = target.error;
        return r;
    }
    const workspace::RemoteAccess access{ target.token, target.local };
    goOnFromSent(rq, target.url, access);
    r.branch = rq.branch;
    // The last delivery did not get to its end when the session still has the base of that time. Then only what changed
    // after it is new, and with nothing new this one just gets to the end.
    const QString sent = rq.refPrefix + QStringLiteral("/sent/") + rq.previousCommit;
    const bool unfinished = rq.continues && !rq.base.isEmpty() && refValue(rq.folder, sent + QStringLiteral("/base")) == rq.base;
    if (unfinished)
        rq.base = refValue(rq.folder, sent + QStringLiteral("/files"));
    QString parent = rq.previousCommit;
    if (parent.isEmpty())
        parent = util::git(rq.folder, { QStringLiteral("rev-parse"), QStringLiteral("HEAD") }).text();
    const workspace::DeliveryCommit c = workspace::buildDelivery(rq.folder, rq.base, parent, rq.title + QStringLiteral("\n\n") + rq.body,
                                                                 rq.refPrefix, rq.includeEverything);
    const bool allSent = c.nothing && unfinished;
    r.nothing = c.nothing && !allSent;
    r.conflict = c.conflict;
    r.files = c.files;
    r.skipped = c.skipped;
    r.unpublished = rq.continues ? 0 : c.unpublished;
    r.commit = allSent ? rq.previousCommit : c.commit;
    r.snapshot = c.snapshot;
    if (!c.ok && !allSent) {
        r.error = c.nothing ? QStringLiteral("Não há nada para entregar.") : c.error;
        return r;
    }
    if (unfinished)
        r.files = goals::git::splitZ(util::git(rq.folder, { QStringLiteral("diff"), QStringLiteral("--name-only"), QStringLiteral("-z"),
                                                            QStringLiteral("--no-renames"), rq.previousCommit + QLatin1Char('^'), r.commit }).out);
    const workspace::PushResult push = workspace::pushCommit(rq.folder, target.url, r.commit, rq.branch, access);
    if (!push.ok) {
        r.error = QStringLiteral("O envio ao GitHub falhou: %1").arg(push.error);
        return r;
    }
    if (!workspace::remoteHasCommit(rq.folder, target.url, r.commit, access, &r.remoteBranch, &r.error)) {
        r.error = QStringLiteral("O GitHub não confirmou o commit: %1").arg(r.error);
        return r;
    }
    r.error.clear();
    r.ok = true;
    if (!rq.githubRepo.isEmpty() && !target.local) {
        const github::Answer pr = github::openPullRequest(rq.account, rq.githubRepo, rq.branch, rq.title, rq.body, rq.draft);
        r.prUrl = pr.object.value("url").toString();
        r.prError = pr.ok ? QString() : pr.error;
    }
    if (rq.temporaryFolder) // the folder is Zabot's: point it at the commit, so that git sees nothing left to save
        util::git(rq.folder, { QStringLiteral("reset"), QStringLiteral("-q"), r.commit });
    for (const QString &commit : sentCommits(rq)) { // attempts that did not arrive, and deliveries before this one
        if (commit == r.commit)
            continue;
        for (const char *part : { "/files", "/base" })
            util::git(rq.folder, { QStringLiteral("update-ref"), QStringLiteral("-d"), rq.refPrefix + QStringLiteral("/sent/") + commit + QLatin1String(part) });
    }
    return r;
}

} // namespace zabot::dev
