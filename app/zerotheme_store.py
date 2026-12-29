#!/usr/bin/env python3
"""ZeroTheme Store & Rootless Theme Engine v4.0 (zero external dependencies).
- Incremental sync: skips themes whose installed sha256 matches registry.json.
- Skips ffmpeg when packages already contain pre-transcoded audio slots.
- Supports startup.gif override symlink (~/.local/share/zerotheme/current/startup.gif).
- Outputs live progress lines (PROGRESS i/n id) and supports --check-updates.
"""
import datetime
import hashlib
import io
import json
import os
import re
import shutil
import subprocess
import sys
import urllib.request
import zipfile

DEFAULT_REGISTRY_URLS = [
    "https://wwhebian-sudo.github.io/zerotheme-store/registry.json",
    "https://gh-proxy.com/https://wwhebian-sudo.github.io/zerotheme-store/registry.json",
]
ALLOWED_EXTS = {".json", ".png", ".jpg", ".jpeg", ".wav", ".mp3", ".gif"}
MAX_PKG_BYTES = 5 * 1024 * 1024

HOME = os.environ.get("HOME", "/home/hebian")
CFG_DIR = os.path.join(HOME, ".config", "zerotheme")
STORE_CFG = os.path.join(CFG_DIR, "store.json")
HASHES_JSON = os.path.join(CFG_DIR, "installed_hashes.json")
AUTO_CFG = os.path.join(CFG_DIR, "auto.json")
THEMES_DIR = os.path.join(HOME, ".local", "share", "zerotheme", "themes")
CUR_DIR = os.path.join(HOME, ".local", "share", "zerotheme", "current")
CUR_AUDIO_DIR = os.path.join(CUR_DIR, "audio")
CUR_GIF = os.path.join(CUR_DIR, "startup.gif")
CACHE_AUDIO_DIR = os.path.join(HOME, ".cache", "zerotheme", "audio")
EXPORTS_DIR = os.path.join(HOME, "ZeroTheme", "exports")
CUR_JSON = os.path.join(CFG_DIR, "current.json")
APPLAUNCH_CFG = os.path.join(HOME, ".config", "APPLaunch", "config.json")

AUDIO_MAP = {
    "startup.wav": ["Ding2.wav", "startup.mp3"],
    "shutdown.wav": ["shutdown.wav"],
    "click.wav": ["click.wav", "launch-wizard-key.wav"],
    "select.wav": ["key_back.wav", "select.mp3", "switch.wav"],
    "enter.wav": ["enter.wav", "key_enter.wav"],
    "lock.wav": ["lock.mp3", "launch-wizard-lock.wav"],
    "unlock.wav": ["unlock.mp3", "launch-wizard-unlock.wav"],
}


def load_hashes():
    if os.path.isfile(HASHES_JSON):
        try:
            with open(HASHES_JSON, "r", encoding="utf-8") as f:
                return json.load(f)
        except Exception:
            pass
    return {}


def save_hashes(data):
    os.makedirs(CFG_DIR, exist_ok=True)
    with open(HASHES_JSON, "w", encoding="utf-8") as f:
        json.dump(data, f, indent=2)


def registry_urls():
    urls = []
    if os.path.isfile(STORE_CFG):
        try:
            with open(STORE_CFG, "r", encoding="utf-8") as f:
                data = json.load(f)
                if data.get("registry_url"):
                    urls.append(data["registry_url"].strip())
                for u in data.get("mirrors", []):
                    if u and u.strip() not in urls:
                        urls.append(u.strip())
        except Exception:
            pass
    for u in DEFAULT_REGISTRY_URLS:
        if u not in urls:
            urls.append(u)
    return urls


def fetch_registry(timeout=10):
    last_err = None
    for url in registry_urls():
        try:
            req = urllib.request.Request(url, headers={"User-Agent": "ZeroTheme/4.0"})
            with urllib.request.urlopen(req, timeout=timeout) as resp:
                return json.loads(resp.read().decode("utf-8"))
        except Exception as e:
            last_err = e
    raise RuntimeError(f"所有商店源均无法访问: {last_err}")


def ensure_cached_audio(theme_id, theme_dir):
    src_dir = os.path.join(theme_dir, "audio")
    if not os.path.isdir(src_dir):
        return None
    cache_dir = os.path.join(CACHE_AUDIO_DIR, theme_id)
    os.makedirs(cache_dir, exist_ok=True)
    # If package already includes pre-transcoded slots, just copy/link directly (no ffmpeg!)
    for src_name, targets in AUDIO_MAP.items():
        for tname in targets:
            pre = os.path.join(src_dir, tname)
            dst = os.path.join(cache_dir, tname)
            if os.path.isfile(pre):
                if not os.path.isfile(dst) or os.path.getmtime(pre) > os.path.getmtime(dst):
                    shutil.copy2(pre, dst)
                continue
            src = os.path.join(src_dir, src_name)
            if not os.path.isfile(src):
                continue
            if os.path.isfile(dst) and os.path.getmtime(dst) >= os.path.getmtime(src):
                continue
            if tname.lower().endswith(".mp3") and shutil.which("ffmpeg"):
                r = subprocess.run(
                    ["ffmpeg", "-y", "-loglevel", "error", "-i", src,
                     "-codec:a", "libmp3lame", "-ar", "44100", "-ac", "1", "-b:a", "128k", dst],
                    check=False,
                )
                if r.returncode != 0:
                    shutil.copy2(src, dst)
            else:
                shutil.copy2(src, dst)
    return cache_dir


def apply_overrides_rootless(theme_id, theme_dir, is_default=False):
    if os.path.isdir(CUR_AUDIO_DIR):
        shutil.rmtree(CUR_AUDIO_DIR, ignore_errors=True)
    if os.path.islink(CUR_GIF) or os.path.isfile(CUR_GIF):
        os.remove(CUR_GIF)
    if is_default:
        return
    cache_dir = ensure_cached_audio(theme_id, theme_dir)
    if cache_dir and os.path.isdir(cache_dir):
        os.makedirs(CUR_AUDIO_DIR, exist_ok=True)
        for fn in os.listdir(cache_dir):
            src = os.path.join(cache_dir, fn)
            dst = os.path.join(CUR_AUDIO_DIR, fn)
            if os.path.isfile(src):
                try:
                    os.symlink(src, dst)
                except OSError:
                    shutil.copy2(src, dst)
    gif_src = os.path.join(theme_dir, "startup.gif")
    if os.path.isfile(gif_src):
        os.makedirs(CUR_DIR, exist_ok=True)
        try:
            os.symlink(gif_src, CUR_GIF)
        except OSError:
            shutil.copy2(gif_src, CUR_GIF)


def install_item(item, apply_now=False):
    theme_id = item["id"]
    if not re.match(r"^[a-z0-9][a-z0-9-]{1,31}$", theme_id):
        raise RuntimeError("非法主题 ID")
    req = urllib.request.Request(item["download_url"], headers={"User-Agent": "ZeroTheme/4.0"})
    with urllib.request.urlopen(req, timeout=25) as resp:
        data = resp.read(MAX_PKG_BYTES + 1)
    if len(data) > MAX_PKG_BYTES:
        raise RuntimeError("主题包超过 5MB 安全限制")
    expected_sha = item.get("sha256", "").lower()
    actual_sha = hashlib.sha256(data).hexdigest().lower()
    if expected_sha and actual_sha != expected_sha:
        raise RuntimeError("sha256 校验失败")

    dest_dir = os.path.join(THEMES_DIR, theme_id)
    if os.path.isdir(dest_dir):
        shutil.rmtree(dest_dir)
    os.makedirs(dest_dir, exist_ok=True)
    with zipfile.ZipFile(io.BytesIO(data), "r") as zf:
        for info in zf.infolist():
            name = info.filename.replace("\\", "/")
            if name.endswith("/"):
                continue
            if name.startswith("/") or ".." in name.split("/"):
                raise RuntimeError(f"非法路径: {name}")
            if os.path.splitext(name)[1].lower() not in ALLOWED_EXTS:
                raise RuntimeError(f"禁止的文件类型: {name}")
            out_path = os.path.join(dest_dir, name)
            os.makedirs(os.path.dirname(out_path), exist_ok=True)
            with zf.open(info, "r") as src, open(out_path, "wb") as dst:
                dst.write(src.read())

    ensure_cached_audio(theme_id, dest_dir)
    hashes = load_hashes()
    hashes[theme_id] = actual_sha
    save_hashes(hashes)
    if apply_now:
        apply_installed(theme_id)
    return item


def sync_incremental():
    reg = fetch_registry()
    themes = reg.get("themes", [])
    hashes = load_hashes()
    total = len(themes)
    updated = 0
    keep = {t["id"] for t in themes}
    os.makedirs(THEMES_DIR, exist_ok=True)
    for name in list(os.listdir(THEMES_DIR)):
        p = os.path.join(THEMES_DIR, name)
        if os.path.isdir(p) and name not in keep and not name.startswith("diy-"):
            shutil.rmtree(p, ignore_errors=True)
    for i, t in enumerate(themes, 1):
        tid = t["id"]
        sha = t.get("sha256", "").lower()
        tdir = os.path.join(THEMES_DIR, tid)
        if sha and hashes.get(tid) == sha and os.path.isfile(os.path.join(tdir, "theme.json")):
            print(f"PROGRESS {i}/{total} SKIP {tid}", flush=True)
            continue
        print(f"PROGRESS {i}/{total} DL {tid}", flush=True)
        install_item(t, apply_now=False)
        updated += 1
    print(f"DONE total={total} updated={updated}", flush=True)
    return total, updated


def check_updates():
    reg = fetch_registry(timeout=5)
    hashes = load_hashes()
    pending = 0
    for t in reg.get("themes", []):
        tid = t["id"]
        sha = t.get("sha256", "").lower()
        tdir = os.path.join(THEMES_DIR, tid)
        if not os.path.isfile(os.path.join(tdir, "theme.json")) or (sha and hashes.get(tid) != sha):
            pending += 1
    print(f"UPDATES={pending}")
    return pending


def apply_installed(theme_id):
    tdir = os.path.join(THEMES_DIR, theme_id)
    with open(os.path.join(tdir, "theme.json"), "r", encoding="utf-8") as f:
        meta = json.load(f)
    wp = os.path.join(tdir, "wallpaper.png")
    hb = os.path.join(tdir, "home_bg.png")
    is_default = theme_id == "default"
    cur = {
        "id": theme_id,
        "name": meta.get("name", theme_id),
        "home_bg": meta.get("home_bg", "#000000"),
        "home_bg_image": "" if is_default else (hb if os.path.isfile(hb) else wp),
        "surface": meta.get("surface", "#16181D"),
        "accent": meta.get("accent", "#22D3EE"),
        "card_border_center": meta.get("card_border_center", "#22D3EE"),
        "card_border_side": meta.get("card_border_side", "#334155"),
        "title_text": meta.get("title_text", "#FFFFFF"),
        "slider_bg": meta.get("slider_bg", "#1E293B"),
        "toast_bg": meta.get("toast_bg", "#1E293B"),
        "osd_bg": meta.get("osd_bg", "#0F172A"),
        "osd_bar_bg": meta.get("osd_bar_bg", "#334155"),
        "osd_border": meta.get("osd_border", "#22D3EE"),
        "loading_bg": meta.get("loading_bg", "#1E293B"),
        "lockscreen_wallpaper": "" if is_default else wp,
        "desktop_wallpaper": wp,
    }
    os.makedirs(CFG_DIR, exist_ok=True)
    with open(CUR_JSON, "w", encoding="utf-8") as f:
        json.dump(cur, f, ensure_ascii=False, indent=2)
    guard = os.path.join(CFG_DIR, "boot_guard")
    if os.path.exists(guard):
        os.remove(guard)
    os.makedirs(os.path.dirname(APPLAUNCH_CFG), exist_ok=True)
    with open(APPLAUNCH_CFG, "w", encoding="utf-8") as f:
        f.write("{}\n") if is_default else json.dump({"lockscreen_wallpaper": wp}, f, ensure_ascii=False, indent=2)
    apply_overrides_rootless(theme_id, tdir, is_default=is_default)
    subprocess.Popen(
        ["sh", "-c", f'DISPLAY=:0 WAYLAND_DISPLAY=wayland-0 XDG_RUNTIME_DIR=/run/user/1000 pcmanfm --set-wallpaper="{wp}" --wallpaper-mode=crop >/dev/null 2>&1']
    )


def main():
    if len(sys.argv) < 2 or sys.argv[1] == "--list":
        reg = fetch_registry()
        for t in reg.get("themes", []):
            print(f"  {t['id']}\t{t['name']}\tv{t['version']}\t{t.get('category','')}\t{t['desc']}")
        return
    cmd = sys.argv[1]
    if cmd == "--sync-all":
        sync_incremental()
    elif cmd == "--check-updates":
        check_updates()
    elif cmd == "--install" and len(sys.argv) >= 3:
        reg = fetch_registry()
        for t in reg.get("themes", []):
            if t.get("id") == sys.argv[2]:
                install_item(t, apply_now=True)
                print(f"Installed & applied: {t['id']}")
                return
        raise RuntimeError(f"商店中未找到主题: {sys.argv[2]}")
    elif cmd == "--apply-local" and len(sys.argv) >= 3:
        apply_installed(sys.argv[2])
        print(f"Applied: {sys.argv[2]}")
    elif cmd == "--restore-factory":
        if os.path.exists(CUR_JSON):
            os.remove(CUR_JSON)
        os.makedirs(os.path.dirname(APPLAUNCH_CFG), exist_ok=True)
        with open(APPLAUNCH_CFG, "w", encoding="utf-8") as f:
            f.write("{}\n")
        apply_overrides_rootless("default", "", is_default=True)
        print("Factory defaults restored")
    elif cmd == "--precache-audio":
        n = 0
        for tid in sorted(os.listdir(THEMES_DIR)):
            tdir = os.path.join(THEMES_DIR, tid)
            if os.path.isdir(os.path.join(tdir, "audio")):
                ensure_cached_audio(tid, tdir)
                n += 1
        print(f"Precached {n} theme(s)")


if __name__ == "__main__":
    main()
