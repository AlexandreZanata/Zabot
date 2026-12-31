#pragma once

#include <QString>
#include <QStringList>

namespace zabot::dev {

// Sends the work of a session to GitHub (ADR-0023, ADR-0025). Blocks: call it from a worker thread.
struct DeliveryRequest {
    QString folder;
    bool temporaryFolder = false;
    QString base;               // snapshot of the folder before the session, or before the work of this delivery
    QString previousCommit;     // of an earlier delivery of the same session: this one goes on top of it
    bool continues = false;     // previousCommit is on GitHub already
    QString refPrefix;          // refs/zabot/dev/<session>
    QString branch;             // on GitHub
    QString remote;             // address or name; empty = the project's `origin`
    QString githubRepo;         // empty = no pull request
    QString account;
    QString title;
    QString body;
    bool draft = false;
    bool includeEverything = false;
    bool allowLocalRemote = false;
};

struct DeliveryResult {
    bool ok = false;            // the remote has the commit; the pull request may still have failed
    bool nothing = false;
    bool conflict = false;
    QString error;
    QString commit;
    QString snapshot;
    QString remote;
    QString branch;             // on GitHub: of the request, or of the delivery that this one goes on from
    QString remoteBranch;
    QString prUrl;
    QString prError;
    QStringList files;
    QStringList skipped;        // large files that stayed out
    int unpublished = 0;        // commits of the owner that go along because GitHub does not have them
};

DeliveryResult deliver(const DeliveryRequest &request);

// Address of the remote and the credential to use with it. False when the project has no usable remote.
struct RemoteTarget {
    QString url;
    QString token;
    bool local = false;
    QString error;
};
RemoteTarget remoteOf(const DeliveryRequest &request);

// Brings a delivered commit back from the branch on GitHub into `request.folder`, when git no longer has it here.
bool bringCommit(const DeliveryRequest &request, const QString &commit, QString *error);

// Name of the branch on GitHub: zabot/<words of the title>-<suffix>.
QString branchName(const QString &title, const QString &suffix);

} // namespace zabot::dev
