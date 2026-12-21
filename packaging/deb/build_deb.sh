#!/usr/bin/env bash
set -euo pipefail

# Builds an official zabot-orq Debian package from a compiled build directory.
# Usage: ./packaging/deb/build_deb.sh <build_dir> [output_dir] [version]

BUILD_DIR="${1:?Usage: $0 <build_dir> [output_dir] [version]}"
OUT_DIR="${2:-/tmp/zabot-deb}"
VERSION="${3:-0.6.4}"
ARCH="$(dpkg --print-architecture 2>/dev/null || echo amd64)"
REPO_ROOT="$(cd "$(dirname "$0")/../.." && pwd)"

STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT

PKG_ROOT="$STAGE/zabot-orq_${VERSION}_${ARCH}"
mkdir -p "$PKG_ROOT/DEBIAN" \
         "$PKG_ROOT/opt/zabot-orq/bin" \
         "$PKG_ROOT/usr/bin" \
         "$PKG_ROOT/usr/lib/systemd/user" \
         "$PKG_ROOT/etc/apparmor.d" \
         "$PKG_ROOT/etc/zabot-orq/policy.d" \
         "$PKG_ROOT/usr/share/zabot-orq/benchmarks"

for bin in zabotd zabotctl zabot-sandbox; do
    if [[ ! -x "$BUILD_DIR/$bin" ]]; then
        echo "Missing executable: $BUILD_DIR/$bin" >&2
        exit 1
    fi
    install -m 0755 "$BUILD_DIR/$bin" "$PKG_ROOT/opt/zabot-orq/bin/$bin"
    ln -s "/opt/zabot-orq/bin/$bin" "$PKG_ROOT/usr/bin/$bin"
done

for unit in "$REPO_ROOT"/packaging/systemd/*.socket "$REPO_ROOT"/packaging/systemd/*.service "$REPO_ROOT"/packaging/systemd/*.slice; do
    [[ -f "$unit" ]] && install -m 0644 "$unit" "$PKG_ROOT/usr/lib/systemd/user/"
done
install -m 0644 "$REPO_ROOT/packaging/apparmor/zabot-orq" "$PKG_ROOT/etc/apparmor.d/zabot-orq"
install -m 0644 "$REPO_ROOT/docs/benchmarks/model-catalog.json" "$PKG_ROOT/usr/share/zabot-orq/benchmarks/model-catalog.json"

cat > "$PKG_ROOT/DEBIAN/control" <<EOF
Package: zabot-orq
Version: ${VERSION}
Section: devel
Priority: optional
Architecture: ${ARCH}
Maintainer: Alexandre Zanata <zabot@example.invalid>
Depends: bubblewrap, git, libsqlite3-0, libssl3
Description: Zabot enterprise programming orchestrator daemon and CLI
 Headless daemon (zabotd), CLI/ACP bridge (zabotctl), and kernel hardening
 sandbox wrapper (zabot-sandbox) orchestrating native ACP agents.
EOF

cat > "$PKG_ROOT/DEBIAN/prerm" <<'EOF'
#!/bin/sh
set -e
# Drain active daemon safely before upgrade/removal (ADR-0020).
if command -v zabotctl >/dev/null 2>&1; then
    zabotctl daemon drain >/dev/null 2>&1 || true
fi
exit 0
EOF
chmod 0755 "$PKG_ROOT/DEBIAN/prerm"

cat > "$PKG_ROOT/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if command -v apparmor_parser >/dev/null 2>&1 && [ -f /etc/apparmor.d/zabot-orq ]; then
    apparmor_parser -r /etc/apparmor.d/zabot-orq >/dev/null 2>&1 || true
fi
exit 0
EOF
chmod 0755 "$PKG_ROOT/DEBIAN/postinst"

mkdir -p "$OUT_DIR"
OUT_DEB="$OUT_DIR/zabot-orq_${VERSION}_${ARCH}.deb"
dpkg-deb --build --root-owner-group "$PKG_ROOT" "$OUT_DEB"
echo "Built: $OUT_DEB"
