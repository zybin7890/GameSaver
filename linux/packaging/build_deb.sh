#!/usr/bin/env bash
set -euo pipefail
umask 022

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SRC_DIR="${1:-$(cd "$SCRIPT_DIR/.." && pwd)}"
BUILD_DIR="${2:-$SRC_DIR/build}"
OUT_DEB="${3:-$SRC_DIR/gamesaver_1.3.1-1_amd64.deb}"
STAGE="$BUILD_DIR/deb-stage"

pick_file() {
    for p in "$@"; do
        if [ -f "$p" ]; then
            printf '%s\n' "$p"
            return 0
        fi
    done
    return 1
}

DB_PATH="$(pick_file "$SRC_DIR/data/games_db.svdb" "$SRC_DIR/../data/games_db.svdb")"
LICENSE_PATH="$(pick_file "$SRC_DIR/LICENSE" "$SRC_DIR/../LICENSE")"
NOTICE_PATH="$(pick_file "$SRC_DIR/NOTICE" "$SRC_DIR/../NOTICE")"
AGENT_BIN="$(pick_file "$BUILD_DIR/gs" "$BUILD_DIR/gamesaver-agent")"

rm -rf "$STAGE"
mkdir -p "$STAGE/DEBIAN" \
         "$STAGE/usr/bin" \
         "$STAGE/usr/lib/gamesaver" \
         "$STAGE/usr/share/gamesaver/data" \
         "$STAGE/usr/share/applications" \
         "$STAGE/usr/share/pixmaps" \
         "$STAGE/usr/lib/systemd/user" \
         "$STAGE/usr/share/doc/gamesaver"

install -m 0755 "$BUILD_DIR/gamesaver" "$STAGE/usr/bin/gamesaver"
install -m 0755 "$AGENT_BIN" "$STAGE/usr/lib/gamesaver/gs"
strip --strip-unneeded "$STAGE/usr/bin/gamesaver" "$STAGE/usr/lib/gamesaver/gs"
ln -sf ../lib/gamesaver/gs "$STAGE/usr/bin/gamesaver-agent"

install -m 0644 "$DB_PATH" "$STAGE/usr/share/gamesaver/data/games_db.svdb"
install -m 0644 "$SRC_DIR/packaging/gamesaver.desktop" "$STAGE/usr/share/applications/gamesaver.desktop"
install -m 0644 "$SRC_DIR/packaging/gs.service" "$STAGE/usr/lib/systemd/user/gs.service"
ln -sf gs.service "$STAGE/usr/lib/systemd/user/gamesaver-agent.service"

if ICO_PATH="$(pick_file "$SRC_DIR/assets/savevault.ico" "$SRC_DIR/../assets/savevault.ico" 2>/dev/null)" && command -v python3 >/dev/null 2>&1; then
    python3 - "$ICO_PATH" "$STAGE/usr/share/pixmaps/gamesaver.png" << 'PY'
import struct, sys
data = open(sys.argv[1], "rb").read()
_, _, count = struct.unpack_from("<HHH", data, 0)
best = None
for i in range(count):
    w, h, _, _, _, _, sz, off = struct.unpack_from("<BBBBHHII", data, 6 + i * 16)
    w_real = 256 if w == 0 else w
    chunk = data[off:off+sz]
    if chunk.startswith(b"\x89PNG\r\n\x1a\n") and (best is None or w_real >= best[0]):
        best = (w_real, chunk)
if best:
    open(sys.argv[2], "wb").write(best[1])
PY
    chmod 0644 "$STAGE/usr/share/pixmaps/gamesaver.png"
elif PNG_PATH="$(pick_file "$SRC_DIR/assets/gamesaver.png" "$SRC_DIR/assets/savevault.png" "$SRC_DIR/../assets/savevault.png" 2>/dev/null)"; then
    install -m 0644 "$PNG_PATH" "$STAGE/usr/share/pixmaps/gamesaver.png"
fi

install -m 0644 "$SRC_DIR/README.md" "$STAGE/usr/share/doc/gamesaver/README.md"
install -m 0644 "$LICENSE_PATH" "$STAGE/usr/share/doc/gamesaver/LICENSE"
install -m 0644 "$NOTICE_PATH" "$STAGE/usr/share/doc/gamesaver/NOTICE"
for component in cJSON miniz; do
    component_src="$(pick_file "$SRC_DIR/third_party/$component.c" "$SRC_DIR/../third_party/$component.c")"
    sed -n '/^\/\*/,/\*\//{p;/\*\//q;}' "$component_src" > "$STAGE/usr/share/doc/gamesaver/$component.LICENSE"
done
cat > "$STAGE/usr/share/doc/gamesaver/copyright" << 'EOF'
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: gamesaver
Source: GameSaver v1.3.1 (Linux x86_64 C23 port)

Files: *
Copyright: 2026 GameSaver Contributors
License: LicenseRef-AGPL-3.0-or-later-NC-NoRust-MITNC-1.0
 See /usr/share/doc/gamesaver/LICENSE for full license text.
EOF
chmod 0644 "$STAGE/usr/share/doc/gamesaver/copyright"

INSTALLED_KB=$(du -sk "$STAGE" --exclude="$STAGE/DEBIAN" | awk '{print $1}')
DEPS="libc6 (>= 2.38), libgtk-3-0t64 | libgtk-3-0, libglib2.0-0t64 | libglib2.0-0, libgdk-pixbuf-2.0-0, libcairo2, libpango-1.0-0, libssl3t64 | libssl3, zlib1g, curl, libsqlite3-0, libexpat1"

cat > "$STAGE/DEBIAN/control" << EOF
Package: gamesaver
Version: 1.3.1-1
Section: utils
Priority: optional
Architecture: amd64
Maintainer: GameSaver Maintainers <maintainers@gamesaver.local>
Installed-Size: $INSTALLED_KB
Depends: $DEPS
Recommends: rclone
Homepage: https://gamesaver.zybin.live/
Description: Game save backup, restore, and cloud sync manager
 GameSaver (C23/GTK3) automatically detects Steam, Proton, and native
 Linux game saves, creates deduplicated SHA-256 verified backups,
 supports .zip/.svb export and import, and syncs (upload-only,
 download-only, or newest-wins two-way sync) to Google Drive, OneDrive,
 and WebDAV.
EOF
chmod 0644 "$STAGE/DEBIAN/control"

cat > "$STAGE/DEBIAN/postinst" << 'EOF'
#!/bin/sh
set -e
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database -q /usr/share/applications || true
fi
exit 0
EOF
chmod 0755 "$STAGE/DEBIAN/postinst"

cat > "$STAGE/DEBIAN/prerm" << 'EOF'
#!/bin/sh
set -e
if [ "$1" = "remove" ] || [ "$1" = "purge" ]; then
    start-stop-daemon --stop --quiet --oknodo --exec /usr/lib/gamesaver/gs || true
fi
exit 0
EOF
chmod 0755 "$STAGE/DEBIAN/prerm"

(cd "$STAGE" && find usr -type f | sort | xargs md5sum > "$STAGE/DEBIAN/md5sums")
chmod 0644 "$STAGE/DEBIAN/md5sums"

dpkg-deb --root-owner-group --build "$STAGE" "$OUT_DEB"
ls -lh "$OUT_DEB"
