#include "Sandbox.h"

#include <QDir>
#include <QFileInfo>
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
    if (!p.network)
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

    const QString prog = resolveProgram(*program, env);
    QStringList llRoPaths;
    auto addRoTracked = [&](const QString &path) {
        addRo(a, path);
        llRoPaths << path;
    };
    if (p.hideHome) {
        for (const QString &candidate : { prog, QFileInfo(prog).canonicalFilePath() }) {
            const QString top = topUnderHome(candidate);
            if (!top.isEmpty())
                addRoTracked(top);
        }
        if (p.toolchains) {
            for (const QString &t : toolchainDirs())
                addRoTracked(expandHome(t));
            // PATH directories inside home (installers that put binaries in ~/.something/bin).
            const QStringList path = env.value(QStringLiteral("PATH")).split(QLatin1Char(':'), Qt::SkipEmptyParts);
            for (const QString &d : path) {
                const QString top = topUnderHome(QDir::cleanPath(d));
                if (!top.isEmpty())
                    addRoTracked(top);
            }
        }
        if (!p.zabotSandboxBin.isEmpty() && underHome(p.zabotSandboxBin))
            addRoTracked(p.zabotSandboxBin);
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
    for (const QString &v : scrubbedVariables())
        a << QStringLiteral("--unsetenv") << v;
    if (!p.cwd.isEmpty())
        a << QStringLiteral("--chdir") << p.cwd;
    a << QStringLiteral("--");
    if (!p.zabotSandboxBin.isEmpty() && QFileInfo::exists(p.zabotSandboxBin)) {
        a << p.zabotSandboxBin;
        a << QStringLiteral("--ro") << QStringLiteral("/usr")
          << QStringLiteral("--ro") << QStringLiteral("/lib")
          << QStringLiteral("--ro") << QStringLiteral("/lib64")
          << QStringLiteral("--ro") << QStringLiteral("/bin")
          << QStringLiteral("--ro") << QStringLiteral("/sbin")
          << QStringLiteral("--ro") << QStringLiteral("/etc")
          << QStringLiteral("--ro") << QStringLiteral("/proc")
          << QStringLiteral("--ro") << QStringLiteral("/dev")
          << QStringLiteral("--rw") << QStringLiteral("/tmp")
          << QStringLiteral("--rw") << QStringLiteral("/var/tmp");
        for (const QString &r : llRoPaths)
            a << QStringLiteral("--ro") << r;
        for (const QString &w : p.writable)
            a << QStringLiteral("--rw") << expandHome(w);
        if (!p.cwd.isEmpty())
            a << QStringLiteral("--rw") << p.cwd;
        if (!p.network)
            a << QStringLiteral("--no-net");
        if (!p.proxyUrl.isEmpty())
            a << QStringLiteral("--proxy") << p.proxyUrl;
        a << QStringLiteral("--");
    }
    a << prog;
    a += *args;
    *program = bwrapPath();
    *args = a;
}

} // namespace zabot::goals::sandbox
