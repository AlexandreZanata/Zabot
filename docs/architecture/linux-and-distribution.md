---
id: arch-linux
title: Linux integration, packaging and updates
status: current
updated: 2026-12-18
related: [ADR-0001, ADR-0002, ADR-0003]
---

# Linux integration and distribution

## 1. Graphical session

- **Wayland first:** the launcher sets `QT_QPA_PLATFORM="wayland;xcb"` (the 0.6.x `AppRun` forces `xcb`). Window activation via xdg-activation (opening from a notification).
- **Test matrix:** GNOME, KDE, COSMIC and X11, with fractional scaling.
- **Clipboard:** UI only (on Wayland it requires focus). `zabotd` never touches it.
- **Portals:** FileChooser and OpenURI via xdg-desktop-portal; `org.freedesktop.FileManager1.ShowItems` for "reveal in file manager".
- **URL scheme:** `zabot://task/<id>` and `zabot://run/<id>`, via `x-scheme-handler` in the `.desktop` file, for links from notifications, the CLI and editors. OAuth stays on the loopback `127.0.0.1:47821` (already exists).

## 2. systemd --user

| Unit | Role |
|---|---|
| `zabotd.socket` | Socket activation at `%t/zabot-orq/core.sock`: the UI connects and the daemon starts |
| `zabotd.service` | `Type=notify`, `WatchdogSec=30`, `Restart=on-failure`, `Slice=zabot.slice` |
| `zabot.slice` | Limits for Zabot as a whole |
| `zabot-tasks.slice` | Transient scopes per task (`StartTransientUnit` via D-Bus `org.freedesktop.systemd1`) with `MemoryMax`, `CPUWeight`, `TasksMax`; `systemctl --user status` shows each task and the cgroup kills the whole tree |

- **Inhibit suspend:** `org.freedesktop.login1.Manager.Inhibit("sleep", …, "delay")` while tasks are running (configurable).
- **Outside a session:** optional `loginctl enable-linger` for a devbox (tasks keep running after logout).
- **Logs:** journald with structured fields (see [observability](observability-and-quality.md)).
- **Without systemd:** the UI starts `zabotd` with `setsid` + `flock`; scopes and watchdog are off (degradation, P-09).

## 3. Notifications and secrets

- `org.freedesktop.Notifications` directly from `zabotd` (works without the UI), with "Abrir" (Open) and "Aprovar" (Approve) actions. High-risk actions open the app.
- Secrets via Secret Service (libsecret); `systemd-creds` when headless (see [security](security.md)).

## 4. Terminal

- PTY in `zabotd` (`PtyService`): it survives the UI, and the UI only renders.
- `TerminalView` gets a real VT parser with **libvterm** (MIT). Today it only strips ANSI, so TUIs (vim, htop) do not work.
- "Open worktree in the system editor/terminal" via `Actions` (existing contract).

## 5. Packaging

| Channel | Status | Notes |
|---|---|---|
| **deb + APT** | Official (F2) | Qt 6.8.3 bundled in `/opt/zabot-orq`, bundled Node, AppArmor profile with `userns` for `zabot-sandbox`, units in `/usr/lib/systemd/user`, `.desktop` with its own app id. Built on the oldest supported base (Ubuntu 22.04 / Debian 12) |
| **Per user** | Exists (2026-12-22) | `packaging/user/install.sh <build> <Qt> [--import]`: programs and only the Qt libraries in use, in `~/.local/opt/zabot-orq` (about 370 MB), without root. No AppArmor profile, so the sandbox needs a system that allows unprivileged user namespaces |
| **RPM + dnf** | Official (F2) | Fedora/RHEL, common in companies |
| **AppImage** | To try | No AppArmor profile: the sandbox falls back to Landlock only; units go to `~/.config/systemd/user` |
| **Flatpak** | Ruled out | The orchestrator needs the host's git, compilers and node, and needs to create its own sandbox; `flatpak-spawn --host` would defeat both |

- **Coexistence with 0.6.x (ADR-0002):** package name, prefix, `.desktop`, D-Bus name, data directory and APT origin **different** from the `zabot` package. 0.6.x uses unattended-upgrades on the `zabot` origin; a package of ours with the same name would collide.
- **Hardcoded path to fix in F0:** `src/core/Bots.cpp` looks for Node at `/opt/zabot/node/bin/node` (the 0.6.x install). The value will come from the manifest prefix.

## 6. Updates and rollback

1. **Channels:** stable and beta as suites; unattended-upgrades optional. The managed policy can pin the version; companies use an internal mirror.
2. **Draining:** `postinst` does not restart user daemons. `zabotd` detects the new binary and:
   - stops accepting new turns;
   - takes a checkpoint;
   - waits for the turns to finish, or interrupts them with resume (`interrupted` → `auto_resume`);
   - re-executes itself.
3. **Compatibility:** a `core/hello` handshake with a different major shows `UpdateRequiredOverlay.qml` (the `Updates.requirement` contract already exists).
4. **Rollback:** failing to start 3 times (`StartLimitBurst`) leads the UI to offer a rollback (`update-rollback.json` already exists). The repository keeps version N-1. Expand/contract migrations let N-1 read the database, and the pre-migration backup covers the rest.
