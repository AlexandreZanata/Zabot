#!/usr/bin/env bash
# Installs the app for the current user, without root and without touching /opt/zabot (0.6.x), which keeps working.
#   packaging/user/install.sh <build dir> <Qt dir> [--import] [--remove]
# --import: on the first installation, copies the agents, chats and appearance of 0.6.x. That folder is only read (INV-12).
#           Logins, connected apps, channels and routines stay there: the same WhatsApp session or the same login in two
#           copies would break both, and a routine would run twice.
# --remove: removes the programs; the data in ~/.local/share/zabot-orq stays.
set -euo pipefail

ID=io.github.alexandrezanata.Zabot
PREFIX="${ZABOT_PREFIX:-$HOME/.local/opt/zabot-orq}"
SHARE="${XDG_DATA_HOME:-$HOME/.local/share}"
OLD="$HOME/.local/share/zabot"
APP="$HOME/.local/share/zabot-orq/app"
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
import=0 remove=0 args=()
for a in "$@"; do
    case "$a" in
        --import) import=1 ;;
        --remove) remove=1 ;;
        *) args+=("$a") ;;
    esac
done
say() { printf '%s\n' "$*"; }
die() { printf '%s\n' "$*" >&2; exit 1; }

if pgrep -u "$(id -u)" -f "^$PREFIX/bin/(zabot|zabotd)( |\$)" >/dev/null; then
    die "O Zabot está aberto. Feche-o e rode de novo."
fi
if ((remove)); then
    rm -rf "$PREFIX" "$SHARE/applications/$ID.desktop" "$SHARE/icons/hicolor/scalable/apps/$ID.svg"
    [[ "$(readlink "$HOME/.local/bin/zabotctl" 2>/dev/null)" == "$PREFIX/bin/zabotctl" ]] && rm "$HOME/.local/bin/zabotctl"
    say "Removido. Os dados continuam em ~/.local/share/zabot-orq."
    exit 0
fi

((${#args[@]} == 2)) || die "Uso: $0 <pasta do build> <pasta do Qt> [--import] | --remove"
BUILD="${args[0]}" QT="${args[1]}"
for tool in cmake objdump python3; do command -v "$tool" >/dev/null || die "Falta o programa $tool."; done
[[ -x "$BUILD/zabot" && -d "$QT/plugins/platforms" ]] || die "Não achei $BUILD/zabot ou o Qt em $QT."

NEW="$PREFIX.new"
rm -rf "$NEW"
mkdir -p "$NEW"/{lib,libexec,plugins,qml,translations}
cmake --install "$BUILD" --prefix "$NEW" >/dev/null

for p in egldeviceintegrations iconengines imageformats networkinformation platforminputcontexts platforms platformthemes position sqldrivers \
         tls wayland-decoration-client wayland-graphics-integration-client wayland-shell-integration xcbglintegrations; do
    [[ -d "$QT/plugins/$p" ]] && cp -r "$QT/plugins/$p" "$NEW/plugins/"
done
for m in Qt/labs/folderlistmodel Qt/labs/settings QtCore QtNetwork QtPositioning QtQml QtQuick QtWebChannel QtWebEngine; do
    [[ -d "$QT/qml/$m" ]] && mkdir -p "$NEW/qml/$(dirname "$m")" && cp -r "$QT/qml/$m" "$NEW/qml/$(dirname "$m")/"
done
cp "$QT/libexec/QtWebEngineProcess" "$NEW/libexec/"
cp -r "$QT/resources" "$NEW/"
cp -r "$QT/translations/qtwebengine_locales" "$NEW/translations/"
cp "$QT"/translations/qt*_pt_BR.qm "$NEW/translations/" 2>/dev/null || true
printf '[Paths]\nPrefix = ..\nQmlImports = qml\n' > "$NEW/bin/qt.conf"
printf '[Paths]\nPrefix = ..\n' > "$NEW/libexec/qt.conf"

# Only the Qt libraries that something here uses, found again until nothing new appears.
count() { find "$NEW/lib" -type f | wc -l; }
while :; do
    before=$(count)
    while read -r lib; do
        [[ -e "$NEW/lib/$lib" || ! -e "$QT/lib/$lib" ]] || cp -L "$QT/lib/$lib" "$NEW/lib/$lib"
    done < <(find "$NEW" -type f \( -name '*.so*' -o -path '*/bin/*' -o -name QtWebEngineProcess \) -exec objdump -p {} + 2>/dev/null \
             | awk '$1 == "NEEDED" {print $2}' | sort -u)
    [[ $(count) == "$before" ]] && break
done
# Drivers and styles whose own libraries are not on this computer would only print errors.
find "$NEW/plugins/sqldrivers" -type f ! -name 'libqsqlite.so' -delete

missing="$(find "$NEW/bin" "$NEW/lib" "$NEW/libexec" -type f ! -name '*.conf' -exec ldd {} + 2>/dev/null | awk '/not found/ {print $1}' | sort -u)"
if [[ "$missing" == libxcb-cursor.so.0 ]]; then
    say "Aviso: sem o pacote libxcb-cursor0 o Zabot só abre em sessões Wayland." # the X11 plugin is the only one that uses it
elif [[ -n "$missing" ]]; then
    die "Faltam bibliotecas no computador: $missing"
fi
"$NEW/bin/zabot-sandbox" --self-test >/dev/null || say "Aviso: o zabot-sandbox não passou no próprio teste neste computador."

rm -rf "$PREFIX.old"
[[ -d "$PREFIX" ]] && mv "$PREFIX" "$PREFIX.old"
mv "$NEW" "$PREFIX"
rm -rf "$PREFIX.old"

if ((import)) && [[ -d "$OLD" && ! -e "$APP" ]]; then
    pgrep -f "/opt/zabot/usr/bin/" >/dev/null && die "Feche o zabot antigo para copiar os agentes e as conversas, e rode de novo."
    mkdir -p "$APP.new"
    chmod 700 "$APP.new"
    for f in blobs skills-lock themes prefs.json ui-state.json knowledge.json zabot.db zabot.db-wal; do
        [[ -e "$OLD/$f" ]] && cp -a "$OLD/$f" "$APP.new/"
    done
    python3 -I - "$OLD/bots" "$APP.new/bots" <<'PY'
import json, os, shutil, sys
src, dst = sys.argv[1:]
os.makedirs(dst)
for name in os.listdir(src) if os.path.isdir(src) else []:
    path = os.path.join(src, name)
    if name.startswith(".") or not (name.endswith(".json") or os.path.isdir(path)):
        continue
    if os.path.isdir(path):
        shutil.copytree(path, os.path.join(dst, name), symlinks=True)
        continue
    with open(path, encoding="utf-8") as f:
        bot = json.load(f)
    for routine in bot.get("routines") or []:
        if isinstance(routine, dict):
            routine["enabled"] = False  # it still runs in 0.6.x
    with open(os.path.join(dst, name), "w", encoding="utf-8") as f:
        json.dump(bot, f, ensure_ascii=False, indent=1)
PY
    if [[ -f "$OLD/runtimes/lock.json" ]]; then
        # Hard links: no extra space. A new version goes to a new folder, so the files of 0.6.x are never rewritten.
        cp -al "$OLD/runtimes" "$APP.new/runtimes" 2>/dev/null || cp -a "$OLD/runtimes" "$APP.new/runtimes"
        rm "$APP.new/runtimes/lock.json"
        cp "$OLD/runtimes/lock.json" "$APP.new/runtimes/lock.json"
    fi
    mv "$APP.new" "$APP"
    say "Agentes, conversas e aparência copiados do zabot antigo, que continua como estava."
fi

mkdir -p "$SHARE/applications" "$SHARE/icons/hicolor/scalable/apps" "$HOME/.local/bin"
cp "$REPO/packaging/user/$ID.svg" "$SHARE/icons/hicolor/scalable/apps/$ID.svg"
cat > "$SHARE/applications/$ID.desktop" <<DESKTOP
[Desktop Entry]
Type=Application
Name=Zabot Dev
Comment=Agentes de programação, projetos e sessões
Exec=$PREFIX/bin/zabot %U
Icon=$ID
Categories=Development;Utility;
Terminal=false
StartupWMClass=$ID
DESKTOP
update-desktop-database "$SHARE/applications" 2>/dev/null || true
[[ -e "$HOME/.local/bin/zabotctl" || -L "$HOME/.local/bin/zabotctl" ]] || ln -s "$PREFIX/bin/zabotctl" "$HOME/.local/bin/zabotctl"
say "Instalado em $PREFIX ($(du -sh "$PREFIX" | cut -f1)). Abra \"Zabot Dev\" no menu de aplicativos."
