#!/usr/bin/env bash
# Build zerotheme_4.0.0_arm64.deb on Cardputer Zero or WSL
set -e
PKG="zerotheme_4.0.0_arm64"
ROOT="/tmp/${PKG}"
rm -rf "$ROOT"
mkdir -p "$ROOT/DEBIAN" "$ROOT/home/hebian/ZeroTheme" "$ROOT/usr/share/APPLaunch/applications" "$ROOT/usr/share/APPLaunch/share/images"

cat > "$ROOT/DEBIAN/control" <<'EOF'
Package: zerotheme
Version: 4.0.0
Section: utils
Priority: optional
Architecture: arm64
Maintainer: hebian <wwhebian-sudo@users.noreply.github.com>
Depends: python3, libfreetype6, libpng16-16t64 | libpng16-16, libjpeg62-turbo | libjpeg8
Description: ZeroTheme - Integrated Theme & Wallpaper Store for M5Stack Cardputer Zero
 Includes 2x2 poster store UI, rootless instant theme/audio switching,
 bilingual zh/en interface, DIY .ztheme export, and GitHub store sync.
EOF

cp /home/hebian/ZeroTheme/zerotheme "$ROOT/home/hebian/ZeroTheme/"
cp /home/hebian/ZeroTheme/run.sh "$ROOT/home/hebian/ZeroTheme/"
cp /home/hebian/ZeroTheme/zerotheme_store.py "$ROOT/home/hebian/ZeroTheme/"
cp /home/hebian/ZeroTheme/zerotheme_web.py "$ROOT/home/hebian/ZeroTheme/"
cp /home/hebian/ZeroTheme/zerotheme.png "$ROOT/home/hebian/ZeroTheme/"
cp /home/hebian/ZeroTheme/zerotheme.png "$ROOT/usr/share/APPLaunch/share/images/"
cp /usr/share/APPLaunch/applications/zerotheme.desktop "$ROOT/usr/share/APPLaunch/applications/"

dpkg-deb --build "$ROOT" "/home/hebian/${PKG}.deb"
echo "Built /home/hebian/${PKG}.deb"
