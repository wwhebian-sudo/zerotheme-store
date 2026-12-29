#!/usr/bin/env bash
# Build FULL self-contained zerotheme_4.1.0_arm64.deb (includes all 18 themes + 20 wallpapers)
set -e
PKG="zerotheme_4.1.0_arm64"
ROOT="/tmp/${PKG}"
rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" \
         "$ROOT/opt/zerotheme/themes" \
         "$ROOT/opt/zerotheme/wallpapers" \
         "$ROOT/home/hebian/ZeroTheme" \
         "$ROOT/usr/share/APPLaunch/applications" \
         "$ROOT/usr/share/APPLaunch/share/images"

cat > "$ROOT/DEBIAN/control" <<'EOF'
Package: zerotheme
Version: 4.1.0
Section: utils
Priority: optional
Architecture: arm64
Maintainer: hebian <wwhebian-sudo@users.noreply.github.com>
Depends: python3, libfreetype6, libpng16-16t64 | libpng16-16, libjpeg62-turbo | libjpeg8
Description: ZeroTheme - Full Theme & Wallpaper Store for M5Stack Cardputer Zero
 Includes 18 built-in themes (17 AI artworks + custom 44.1kHz SFX packs),
 20 wallpapers, 2x2 poster store UI, rootless instant switching,
 bilingual zh/en interface, DIY .ztheme export, and GitHub store sync.
EOF

cat > "$ROOT/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
USER_HOME="/home/hebian"
TARGET_USER="hebian"
if [ -d "$USER_HOME" ]; then
    mkdir -p "$USER_HOME/.local/share/zerotheme/themes" "$USER_HOME/ZeroTheme/wallpapers" "$USER_HOME/.config/zerotheme"
    cp -rn /opt/zerotheme/themes/* "$USER_HOME/.local/share/zerotheme/themes/" 2>/dev/null || true
    cp -rn /opt/zerotheme/wallpapers/* "$USER_HOME/ZeroTheme/wallpapers/" 2>/dev/null || true
    chown -R "$TARGET_USER:$TARGET_USER" "$USER_HOME/.local/share/zerotheme" "$USER_HOME/ZeroTheme" "$USER_HOME/.config/zerotheme" 2>/dev/null || true
    su - "$TARGET_USER" -c "python3 $USER_HOME/ZeroTheme/zerotheme_store.py --precache-audio" >/dev/null 2>&1 || true
fi
exit 0
EOF
chmod 755 "$ROOT/DEBIAN/postinst"

# App binary & scripts
cp /home/hebian/ZeroTheme/zerotheme "$ROOT/home/hebian/ZeroTheme/"
cp /home/hebian/ZeroTheme/run.sh "$ROOT/home/hebian/ZeroTheme/"
cp /home/hebian/ZeroTheme/zerotheme_store.py "$ROOT/home/hebian/ZeroTheme/"
cp /home/hebian/ZeroTheme/zerotheme_web.py "$ROOT/home/hebian/ZeroTheme/"
cp /home/hebian/ZeroTheme/zerotheme.png "$ROOT/home/hebian/ZeroTheme/"
cp /home/hebian/ZeroTheme/zerotheme.png "$ROOT/usr/share/APPLaunch/share/images/"
cp /usr/share/APPLaunch/applications/zerotheme.desktop "$ROOT/usr/share/APPLaunch/applications/"

# Bundle ALL 18 themes & 20 wallpapers
cp -r /home/hebian/.local/share/zerotheme/themes/* "$ROOT/opt/zerotheme/themes/"
cp -r /home/hebian/ZeroTheme/wallpapers/* "$ROOT/opt/zerotheme/wallpapers/"

dpkg-deb --root-owner-group --build "$ROOT" "/home/hebian/${PKG}.deb"
rm -rf "$ROOT"
ls -lh "/home/hebian/${PKG}.deb"
echo "Built FULL package: /home/hebian/${PKG}.deb"
