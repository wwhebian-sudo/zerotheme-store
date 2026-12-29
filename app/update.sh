#!/usr/bin/env bash
# ZeroTheme v4.0 one-command installer / updater for M5Stack Cardputer Zero
set -e

BASE_RAW="https://raw.githubusercontent.com/wwhebian-sudo/zerotheme-store/main/app"
MIRROR_RAW="https://gh-proxy.com/${BASE_RAW}"
ZT_DIR="$HOME/ZeroTheme"
mkdir -p "$ZT_DIR/src" "$HOME/.local/share/zerotheme/themes" "$HOME/.config/zerotheme"

fetch() {
  local name="$1" dest="$2"
  curl -fsSL --connect-timeout 10 "${BASE_RAW}/${name}" -o "$dest" || \
  curl -fsSL --connect-timeout 15 "${MIRROR_RAW}/${name}" -o "$dest"
}

echo "[1/4] Downloading ZeroTheme v4.0 sources..."
fetch "zerotheme.cpp" "$ZT_DIR/src/zerotheme.cpp"
fetch "zerotheme_store.py" "$ZT_DIR/zerotheme_store.py"
fetch "build_deb.sh" "$ZT_DIR/build_deb.sh"
chmod +x "$ZT_DIR/zerotheme_store.py" "$ZT_DIR/build_deb.sh"

echo "[2/4] Compiling ZeroTheme v4.0..."
pkill -x zerotheme 2>/dev/null || true
g++ -std=c++17 -O2 "$ZT_DIR/src/zerotheme.cpp" $(pkg-config --cflags --libs freetype2 libpng16 libjpeg) -o "$ZT_DIR/zerotheme.new"
mv "$ZT_DIR/zerotheme.new" "$ZT_DIR/zerotheme"

echo "[3/4] Cleaning old v1 gradient themes & syncing latest store incrementally..."
rm -rf "$HOME/.local/share/zerotheme/themes/"{cyber-green,amber-crt,ocean-night,paper-light,neon-violet}
python3 "$ZT_DIR/zerotheme_store.py" --sync-all

echo "[4/4] Building optional .deb package..."
bash "$ZT_DIR/build_deb.sh" || true

echo "DONE! ZeroTheme v4.0 is up to date."
