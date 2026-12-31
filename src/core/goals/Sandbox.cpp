#include "Sandbox.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>

#include <unistd.h>

namespace zabot::goals::sandbox {

namespace {

QString home() { return QDir::homePath(); }

bool underHome(const QString &path)
{
    const QString h = home();
    return path == h || path.startsWith(h + QLatin1Char('/'));
}

// Top-level directory inside home that contains the path (e.g. ~/.opencode/bin/x -> ~/.opencode).
QString topUnderHome(const QString &path)
{
    if (!underHome(path) || path == home())
        return QString();
    const QString rel = path.mid(home().size() + 1);
    const QString first = rel.section(QLatin1Char('/'), 0, 0);
    // Under ~/.local/<x>/<y>, mount only ~/.local/<x>/<y> so the whole ~/.local/share is not exposed.
    if (first == QLatin1String(".local") || first == QLatin1String(".cache") || first == QLatin1String(".config")) {
        const QString deeper = rel.section(QLatin1Char('/'), 0, 2);
        return home() + QLatin1Char('/') + deeper;
    }
    return home() + QLatin1Char('/') + first;
}

QString resolveProgram(const QString &program, const QProcessEnvironment &env)
{
    if (program.contains(QLatin1Char('/')))
        return QFileInfo(program).absoluteFilePath();
    const QStringList dirs = env.value(QStringLiteral("PATH")).split(QLatin1Char(':'), Qt::SkipEmptyParts);
    const QString found = QStandardPaths::findExecutable(program, dirs);
    return found.isEmpty() ? program : found;
}

void addRo(QStringList &a, const QString &p)
{
    a << QStringLiteral("--ro-bind-try") << p << p;
}

} // namespace

QString bwrapPath()
{
    static const QString path = QStandardPaths::findExecutable(QStringLiteral("bwrap"));
    return path;
}

bool available() { return !bwrapPath().isEmpty(); }

QString zabotSandboxPath()
{
    if (QCoreApplication::instance()) {
        const QString sibling = QFileInfo(QCoreApplication::applicationFilePath()).absolutePath()
                                + QStringLiteral("/zabot-sandbox");
        if (QFileInfo::exists(sibling) && QFileInfo(sibling).isExecutable())
            return sibling;
    }
    return QStandardPaths::findExecutable(QStringLiteral("zabot-sandbox"));
}

bool netnsRelayAvailable()
{
    static const bool found = !QStandardPaths::findExecutable(QStringLiteral("slirp4netns")).isEmpty()
                              || !QStandardPaths::findExecutable(QStringLiteral("pasta")).isEmpty();
    return found;
}

bool systemdScopeAvailable()
{
    static const bool ok = []() {
        if (qEnvironmentVariableIntValue("ZABOT_DISABLE_SYSTEMD_SCOPE") == 1)
            return false;
        const QString bin = QStandardPaths::findExecutable(QStringLiteral("systemd-run"));
        if (bin.isEmpty())
            return false;
        QProcess p;
        p.start(bin, { QStringLiteral("--user"), QStringLiteral("--scope"), QStringLiteral("--quiet"),
                       QStringLiteral("/bin/true") });
        if (!p.waitForFinished(3000)) {
            p.kill();
            p.waitForFinished(500);
            return false;
        }
        return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
    }();
    return ok;
}

QString expandHome(const QString &path)
{
    if (path == QLatin1String("~"))
        return home();
    if (path.startsWith(QLatin1String("~/")))
        return home() + path.mid(1);
    return path;
}

QStringList agentWritable(const QString &agent)
{
    if (agent == QLatin1String("opencode") || agent == QLatin1String("opencode-go"))
        return { QStringLiteral("~/.local/share/opencode"), QStringLiteral("~/.local/state/opencode"),
                 QStringLiteral("~/.cache/opencode") };
    if (agent == QLatin1String("claude-code"))
        return { QStringLiteral("~/.claude"), QStringLiteral("~/.claude.json"), QStringLiteral("~/.cache/claude"),
                 QStringLiteral("~/.local/state/claude"), QStringLiteral("~/.local/share/claude") };
    if (agent == QLatin1String("codex"))
        return { QStringLiteral("~/.codex") };
    if (agent == QLatin1String("gemini"))
        return { QStringLiteral("~/.gemini") };
    if (agent == QLatin1String("qwen"))
        return { QStringLiteral("~/.qwen") };
    if (agent == QLatin1String("cursor"))
        return { QStringLiteral("~/.cursor"), QStringLiteral("~/.config/cursor") };
    if (agent == QLatin1String("copilot"))
        return { QStringLiteral("~/.copilot"), QStringLiteral("~/.config/github-copilot") };
    if (agent == QLatin1String("mistral"))
        return { QStringLiteral("~/.vibe") };
    if (agent == QLatin1String("cline"))
        return { QStringLiteral("~/.cline") };
    if (agent == QLatin1String("grok"))
        return { QStringLiteral("~/.grok") };
    if (agent == QLatin1String("kimi"))
        return { QStringLiteral("~/.kimi"), QStringLiteral("~/.kimi-code") };
    if (agent == QLatin1String("devin"))
        return { QStringLiteral("~/.config/devin"), QStringLiteral("~/.local/share/devin"), QStringLiteral("~/.local/state/devin") };
    return {};
}

QStringList agentReadable(const QString &agent)
{
    QStringList r{ QStringLiteral("~/.gitconfig"), QStringLiteral("~/.config/git"), QStringLiteral("~/.local/bin") };
    if (agent == QLatin1String("opencode") || agent == QLatin1String("opencode-go"))
        r << QStringLiteral("~/.config/opencode") << QStringLiteral("~/.opencode");
    return r;
}

QStringList agentMasked(const QString &agent)
{
    // pty daemon sockets of other OpenCode instances on the host: inside the sandbox the agent
    // starts its own daemon and cannot reach the ones outside.
    if (agent == QLatin1String("opencode") || agent == QLatin1String("opencode-go"))
        return { QStringLiteral("~/.local/state/opencode/pty") };
    return {};
}

QStringList toolchainDirs()
{
    return { QStringLiteral("~/.pyenv"), QStringLiteral("~/.local/share/uv"), QStringLiteral("~/.local/pipx"),
             QStringLiteral("~/.nvm"), QStringLiteral("~/.volta"), QStringLiteral("~/.bun"), QStringLiteral("~/.deno"),
             QStringLiteral("~/.local/share/pnpm"), QStringLiteral("~/.npm-global"), QStringLiteral("~/.cargo"),
             QStringLiteral("~/.rustup"), QStringLiteral("~/go"), QStringLiteral("~/.local/go"), QStringLiteral("~/.sdkman"),
             QStringLiteral("~/.local/share/mise"), QStringLiteral("~/.asdf"), QStringLiteral("~/.rbenv"),
             QStringLiteral("~/.local/lib/python3"), QStringLiteral("~/.local/bin") };
}

QStringList scrubbedVariables()
{
    return { QStringLiteral("DISPLAY"), QStringLiteral("WAYLAND_DISPLAY"), QStringLiteral("XAUTHORITY"),
             QStringLiteral("DBUS_SESSION_BUS_ADDRESS"), QStringLiteral("SSH_AUTH_SOCK"), QStringLiteral("GPG_AGENT_INFO"),
             QStringLiteral("GNOME_KEYRING_CONTROL"), QStringLiteral("XDG_SESSION_COOKIE") };
}

void wrap(const SandboxPolicy &p, const QProcessEnvironment &env, QString *program, QStringList *args)
{
    if (!p.enabled || bwrapPath().isEmpty())
        return;
    QStringList a{ QStringLiteral("--die-with-parent"), QStringLiteral("--new-session"),
                   QStringLiteral("--unshare-pid"), QStringLiteral("--unshare-ipc"), QStringLiteral("--unshare-uts"),
                   QStringLiteral("--unshare-cgroup-try") };
    const bool unshareNet = !p.network || (p.failClosedNetwork && !netnsRelayAvailable());
    if (unshareNet)
        a << QStringLiteral("--unshare-net");
    a << QStringLiteral("--ro-bind") << QStringLiteral("/") << QStringLiteral("/")
      << QStringLiteral("--dev") << QStringLiteral("/dev")
      << QStringLiteral("--proc") << QStringLiteral("/proc")
      << QStringLiteral("--tmpfs") << QStringLiteral("/tmp")
      << QStringLiteral("--tmpfs") << QStringLiteral("/var/tmp");
    const QString runUser = QStringLiteral("/run/user/%1").arg(::getuid());
    if (QFileInfo::exists(runUser))
        a << QStringLiteral("--tmpfs") << runUser;
    if (p.hideHome)
        a << QStringLiteral("--tmpfs") << home();

    QString sbBin = p.zabotSandboxBin;
    if (sbBin.isEmpty() && p.useZabotSandbox)
        sbBin = zabotSandboxPath();

    const QString prog = resolveProgram(*program, env);
    QSet<QString> seenBwrapRo;
    QStringList llRoPaths;
    auto addRoTracked = [&](const QString &path) {
        const QString clean = QDir::cleanPath(path);
        if (clean.isEmpty() || seenBwrapRo.contains(clean))
            return;
        seenBwrapRo.insert(clean);
        addRo(a, clean);
        if (!llRoPaths.contains(clean))
            llRoPaths << clean;
    };
    auto addLandlockExecRoot = [&](const QString &execPath) {
        if (execPath.isEmpty())
            return;
        const QString clean = QDir::cleanPath(execPath);
        if (underHome(clean)) {
            const QString top = topUnderHome(clean);
            if (!top.isEmpty() && !llRoPaths.contains(top))
                llRoPaths << top;
            return;
        }
        // When HOME is overridden (e.g. tests or multi-account launchers), bwrap already mounts
        // "/" read-only; allow Landlock read/exec on the interpreter's runtime prefix (e.g. ~/.pyenv).
        const QString dir = QFileInfo(clean).absolutePath();
        QString root = dir;
        if (clean.startsWith(QLatin1String("/home/"))) {
            const QString rel = clean.mid(6);
            const QString user = rel.section(QLatin1Char('/'), 0, 0);
            const QString tool = rel.section(QLatin1Char('/'), 1, 1);
            if (!user.isEmpty() && !tool.isEmpty())
                root = QStringLiteral("/home/") + user + QLatin1Char('/') + tool;
        }
        if (!root.isEmpty() && root != QLatin1String("/") && !llRoPaths.contains(root))
            llRoPaths << root;
    };
    if (!p.hideHome)
        llRoPaths << home();
    for (const QString &candidate : { prog, QFileInfo(prog).canonicalFilePath() })
        addLandlockExecRoot(candidate);
    if (p.hideHome) {
        for (const QString &candidate : { prog, QFileInfo(prog).canonicalFilePath() }) {
            const QString top = topUnderHome(candidate);
            if (!top.isEmpty())
                addRoTracked(top);
        }
        if (p.toolchains) {
            for (const QString &t : toolchainDirs())
                addRoTracked(expandHome(t));
            // PATH directories inside home (or outside overridden HOME in tests/CI).
            const QStringList path = env.value(QStringLiteral("PATH")).split(QLatin1Char(':'), Qt::SkipEmptyParts);
            for (const QString &d : path) {
                const QString cleanDir = QDir::cleanPath(d);
                const QString top = topUnderHome(cleanDir);
                if (!top.isEmpty())
                    addRoTracked(top);
                else if (p.toolchains && cleanDir.startsWith(QLatin1String("/home/")))
                    addLandlockExecRoot(cleanDir);
            }
        }
        if (!sbBin.isEmpty() && underHome(sbBin))
            addRoTracked(sbBin);
    }
    for (const QString &r : p.readable)
        addRoTracked(expandHome(r));
    for (const QString &w : p.writable) {
        const QString path = expandHome(w);
        a << QStringLiteral("--bind-try") << path << path;
    }
    for (const QString &m : p.masked) {
        const QString path = expandHome(m);
        if (QFileInfo::exists(path))
            a << QStringLiteral("--tmpfs") << path;
    }
    for (const QString &g : p.guarded)
        addRo(a, expandHome(g));
    for (const QString &v : scrubbedVariables() + p.removedVariables)
        a << QStringLiteral("--unsetenv") << v;
    if (!p.proxyUrl.isEmpty() && !unshareNet) {
        a << QStringLiteral("--setenv") << QStringLiteral("HTTP_PROXY") << p.proxyUrl
          << QStringLiteral("--setenv") << QStringLiteral("HTTPS_PROXY") << p.proxyUrl
          << QStringLiteral("--setenv") << QStringLiteral("http_proxy") << p.proxyUrl
          << QStringLiteral("--setenv") << QStringLiteral("https_proxy") << p.proxyUrl
          << QStringLiteral("--setenv") << QStringLiteral("NO_PROXY") << QStringLiteral("localhost,127.0.0.1,::1")
          << QStringLiteral("--setenv") << QStringLiteral("no_proxy") << QStringLiteral("localhost,127.0.0.1,::1");
    }
    if (!p.cwd.isEmpty())
        a << QStringLiteral("--chdir") << p.cwd;
    a << QStringLiteral("--");
    if (!sbBin.isEmpty() && QFileInfo::exists(sbBin)) {
        a << sbBin;
        QSet<QString> seenSbRo;
        QSet<QString> seenSbRw;
        auto addSbRo = [&](const QString &path) {
            const QString clean = QDir::cleanPath(path);
            if (!clean.isEmpty() && !seenSbRo.contains(clean)) {
                seenSbRo.insert(clean);
                a << QStringLiteral("--ro") << clean;
            }
        };
        auto addSbRw = [&](const QString &path) {
            const QString clean = QDir::cleanPath(path);
            if (!clean.isEmpty() && !seenSbRw.contains(clean)) {
                seenSbRw.insert(clean);
                a << QStringLiteral("--rw") << clean;
            }
        };
        for (const QString &sysRo : { QStringLiteral("/usr"), QStringLiteral("/lib"), QStringLiteral("/lib64"),
                                      QStringLiteral("/bin"), QStringLiteral("/sbin"), QStringLiteral("/etc"),
                                      QStringLiteral("/opt"), QStringLiteral("/var/lib"), QStringLiteral("/proc") })
            addSbRo(sysRo);
        for (const QString &sysRw : { QStringLiteral("/dev"), QStringLiteral("/tmp"), QStringLiteral("/var/tmp") })
            addSbRw(sysRw);
        // The list of name servers is usually a link to a folder of the system's resolver. A program that reads it by
        // itself (Codex) has no network without it. The folder, not the file: the file is replaced when the network changes.
        const QString names = QFileInfo(QStringLiteral("/etc/resolv.conf")).canonicalPath();
        if (!unshareNet && !names.isEmpty() && names != QLatin1String("/etc"))
            addSbRo(names);
        for (const QString &r : llRoPaths)
            addSbRo(r);
        for (const QString &w : p.writable)
            addSbRw(expandHome(w));
        if (!p.cwd.isEmpty())
            addSbRw(p.cwd);
        if (unshareNet)
            a << QStringLiteral("--no-net");
        if (!p.proxyUrl.isEmpty() && !unshareNet)
            a << QStringLiteral("--proxy") << p.proxyUrl;
        a << QStringLiteral("--");
    }
    a << prog;
    a += *args;
    QString outerProg = bwrapPath();
    QStringList outerArgs = a;

    // Optional systemd --user cgroup v2 resource limits wrapping the whole bwrap tree (ADR-0003, ADR-0020).
    const bool wantsScope = p.useSystemdScope
                            && (!p.memoryMax.isEmpty() || p.cpuWeight > 0 || p.tasksMax > 0 || !p.scopeUnitName.isEmpty());
    if (wantsScope && systemdScopeAvailable()) {
        const QString sdRun = QStandardPaths::findExecutable(QStringLiteral("systemd-run"));
        if (!sdRun.isEmpty()) {
            QStringList sa{ QStringLiteral("--user"), QStringLiteral("--scope"), QStringLiteral("--quiet"),
                            QStringLiteral("--slice=zabot-tasks.slice") };
            if (!p.scopeUnitName.isEmpty()) {
                QString unit = p.scopeUnitName;
                unit.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9._-]")), QStringLiteral("-"));
                if (!unit.endsWith(QLatin1String(".scope")))
                    unit += QStringLiteral(".scope");
                sa << QStringLiteral("--unit=%1").arg(unit);
            }
            if (!p.memoryMax.isEmpty())
                sa << QStringLiteral("--property=MemoryMax=%1").arg(p.memoryMax);
            if (p.cpuWeight > 0)
                sa << QStringLiteral("--property=CPUWeight=%1").arg(p.cpuWeight);
            if (p.tasksMax > 0)
                sa << QStringLiteral("--property=TasksMax=%1").arg(p.tasksMax);
            sa << QStringLiteral("--") << outerProg;
            sa += outerArgs;
            outerProg = sdRun;
            outerArgs = sa;
        }
    }

    *program = outerProg;
    *args = outerArgs;
}

} // namespace zabot::goals::sandbox
