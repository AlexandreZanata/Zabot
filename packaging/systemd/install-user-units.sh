#!/usr/bin/env bash
set -euo pipefail

# Installs systemd --user units for zabotd, with optional drain-upgrade and rollback check.
# Usage: ./packaging/systemd/install-user-units.sh [--drain-upgrade] [--rollback-check]

REPO_ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
UNIT_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user"
mkdir -p "$UNIT_DIR"

DRAIN=0
ROLLBACK_CHECK=0
for arg in "$@"; do
    case "$arg" in
        --drain-upgrade) DRAIN=1 ;;
        --rollback-check) ROLLBACK_CHECK=1 ;;
    esac
done

if [[ "$DRAIN" == "1" ]] && command -v zabotctl >/dev/null 2>&1; then
    echo "Draining active zabotd before upgrade..."
    zabotctl daemon drain || true
fi

for unit in "$REPO_ROOT"/packaging/systemd/*.socket "$REPO_ROOT"/packaging/systemd/*.service "$REPO_ROOT"/packaging/systemd/*.slice; do
    [[ -f "$unit" ]] && install -m 0644 "$unit" "$UNIT_DIR/"
done

if command -v systemctl >/dev/null 2>&1; then
    systemctl --user daemon-reload || true
fi

if [[ "$ROLLBACK_CHECK" == "1" ]]; then
    DATA_DIR="${ZABOT_DATA_DIR:-$HOME/.local/share/zabot-orq}"
    if [[ -f "$DATA_DIR/update-rollback.json" ]]; then
        echo "ROLLBACK REQUIRED: $DATA_DIR/update-rollback.json present" >&2
        exit 3
    fi
    echo "Rollback check OK."
fi
echo "Installed user units to $UNIT_DIR"
