#pragma once

#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

namespace zabot::goals {

// Isolation policy for a process (agent or command) with bubblewrap. First step towards
// zabot-sandbox (ADR-0003): read-only root, private /tmp and /run/user, home hidden by default,
// own PID/IPC/UTS namespaces and optional network. Only the listed paths are visible/writable.
struct SandboxPolicy {
    bool enabled = false;
    bool hideHome = true;
    bool network = true;
    bool toolchains = true; // mounts (read-only) home toolchains: pyenv, nvm, cargo, mise…
    QStringList writable;   // mounted writable (missing ones are ignored)
    QStringList readable;   // mounted read-only (missing ones are ignored)
    QStringList masked;     // covered by an empty tmpfs (e.g. host daemon sockets)
    QStringList guarded;    // read-only again, inside a writable folder (e.g. the project's .git)
    QStringList removedVariables; // besides scrubbedVariables()
    QString cwd;
    // Optional kernel-hardening wrapper (zabot-sandbox), HTTP CONNECT proxy, and cgroup limits (ADR-0003, ADR-0020).
    bool useZabotSandbox = true;    // auto-discover sibling/PATH zabot-sandbox when enabled
    QString zabotSandboxBin;
    bool failClosedNetwork = false; // when true and no slirp4netns/pasta relay exists, enforce --unshare-net
    QStringList allowHosts;
    QString proxyUrl;
    QString memoryMax;
    int cpuWeight = 0;
    int tasksMax = 0;
    bool useSystemdScope = false;
    QString scopeUnitName;
};

namespace sandbox {

// Path of bwrap, or empty if it is not installed.
QString bwrapPath();
bool available();
// Path of zabot-sandbox (sibling binary dir first, then PATH), or empty if absent.
QString zabotSandboxPath();
// True when a userspace netns relay (slirp4netns or pasta) is installed on PATH.
bool netnsRelayAvailable();
// True when `systemd-run --user --scope` works on this host (cached probe).
bool systemdScopeAvailable();

// State directories (relative to home) that each native agent needs to authenticate and
// store sessions. Writable = credentials and sessions; readable = config and binaries.
QStringList agentWritable(const QString &agent);
QStringList agentReadable(const QString &agent);
QStringList agentMasked(const QString &agent);

// Resolves a path that starts with "~/" against the real home.
QString expandHome(const QString &path);

// Rewrites program and arguments to run inside bwrap. No effect if the policy is disabled.
// The program is resolved through the PATH of the given environment, and the top-level directory
// that contains it inside home (e.g. ~/.opencode) is mounted read-only.
void wrap(const SandboxPolicy &policy, const QProcessEnvironment &env, QString *program, QStringList *args);

// Common toolchains installed in home (read-only in the sandbox when present).
QStringList toolchainDirs();

// Variables that point to host sockets or credentials and must not enter the sandbox.
QStringList scrubbedVariables();

} // namespace sandbox
} // namespace zabot::goals
