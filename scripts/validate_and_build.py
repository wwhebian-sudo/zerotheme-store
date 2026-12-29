#!/usr/bin/env python3
"""Validate themes/*, package .ztheme (ZIP), and generate dist/registry.json."""
import datetime
import hashlib
import json
import os
import re
import shutil
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
THEMES_DIR = os.path.join(ROOT, "themes")
DIST_DIR = os.path.join(ROOT, "dist")
PKG_DIR = os.path.join(DIST_DIR, "packages")
PREV_DIR = os.path.join(DIST_DIR, "previews")

ALLOWED_EXTS = {".json", ".png", ".jpg", ".jpeg", ".wav", ".mp3"}
MAX_THEME_BYTES = 5 * 1024 * 1024
ID_RE = re.compile(r"^[a-z0-9][a-z0-9-]{1,31}$")
HEX_RE = re.compile(r"^#[0-9A-Fa-f]{6}$")
REQUIRED_STR = ["id", "name", "author", "version", "desc"]
COLOR_KEYS = [
    "home_bg", "surface", "accent", "card_border_center",
    "card_border_side", "title_text", "slider_bg",
    "toast_bg", "osd_bg", "osd_bar_bg", "osd_border", "loading_bg",
]


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def validate_theme_dir(tid, tdir, errors):
    cfg_path = os.path.join(tdir, "theme.json")
    if not ID_RE.match(tid):
        errors.append(f"[{tid}] invalid theme id format")
        return None
    if not os.path.isfile(cfg_path):
        errors.append(f"[{tid}] missing theme.json")
        return None
    try:
        with open(cfg_path, "r", encoding="utf-8") as f:
            meta = json.load(f)
    except Exception as e:
        errors.append(f"[{tid}] invalid theme.json: {e}")
        return None
    for k in REQUIRED_STR:
        if not isinstance(meta.get(k), str) or not meta[k].strip():
            errors.append(f"[{tid}] missing or empty field: {k}")
    if meta.get("id") != tid:
        errors.append(f"[{tid}] theme.json id ({meta.get('id')}) != directory name ({tid})")
    for k in COLOR_KEYS:
        val = meta.get(k)
        if val is not None and (not isinstance(val, str) or not HEX_RE.match(val)):
            errors.append(f"[{tid}] invalid color {k}: {val}")

    total_size = 0
    files = []
    has_wp = False
    for root, dirs, fnames in os.walk(tdir):
        for d in dirs:
            if d.startswith("."):
                errors.append(f"[{tid}] hidden dir not allowed: {d}")
        for fn in fnames:
            if fn.startswith("."):
                errors.append(f"[{tid}] hidden file not allowed: {fn}")
                continue
            full = os.path.join(root, fn)
            if os.path.islink(full):
                errors.append(f"[{tid}] symlink not allowed: {fn}")
                continue
            ext = os.path.splitext(fn)[1].lower()
            if ext not in ALLOWED_EXTS:
                errors.append(f"[{tid}] forbidden file type: {fn}")
                continue
            sz = os.path.getsize(full)
            total_size += sz
            rel = os.path.relpath(full, tdir).replace("\\", "/")
            if rel == "wallpaper.png":
                has_wp = True
            files.append((full, rel))

    if not has_wp:
        errors.append(f"[{tid}] missing wallpaper.png")
    if total_size > MAX_THEME_BYTES:
        errors.append(f"[{tid}] total size {total_size} exceeds 5MB limit")
    if any(e.startswith(f"[{tid}]") for e in errors):
        return None
    return meta, files


def main():
    base_url = os.environ.get("STORE_BASE_URL", "").rstrip("/")
    errors = []
    if not os.path.isdir(THEMES_DIR):
        print("themes/ directory not found", file=sys.stderr)
        sys.exit(1)

    os.makedirs(PKG_DIR, exist_ok=True)
    os.makedirs(PREV_DIR, exist_ok=True)

    registry_items = []
    for entry in sorted(os.listdir(THEMES_DIR)):
        tdir = os.path.join(THEMES_DIR, entry)
        if not os.path.isdir(tdir):
            continue
        res = validate_theme_dir(entry, tdir, errors)
        if res is None:
            continue
        meta, files = res
        pkg_name = f"{meta['id']}-{meta['version']}.ztheme"
        pkg_path = os.path.join(PKG_DIR, pkg_name)
        with zipfile.ZipFile(pkg_path, "w", compression=zipfile.ZIP_DEFLATED) as zf:
            for full, rel in sorted(files, key=lambda x: x[1]):
                zf.write(full, rel)

        prev_src = os.path.join(tdir, "wallpaper.png")
        prev_name = f"{meta['id']}.png"
        shutil.copy2(prev_src, os.path.join(PREV_DIR, prev_name))

        rel_dl = f"packages/{pkg_name}"
        rel_prev = f"previews/{prev_name}"
        registry_items.append({
            "id": meta["id"],
            "name": meta["name"],
            "author": meta["author"],
            "version": meta["version"],
            "desc": meta["desc"],
            "accent": meta.get("accent", "#00D68F"),
            "preview_url": f"{base_url}/{rel_prev}" if base_url else rel_prev,
            "download_url": f"{base_url}/{rel_dl}" if base_url else rel_dl,
            "sha256": sha256_file(pkg_path),
            "size": os.path.getsize(pkg_path),
        })

    if errors:
        print("Validation failed:", file=sys.stderr)
        for e in errors:
            print("  -", e, file=sys.stderr)
        sys.exit(1)

    registry = {
        "schema": 1,
        "updated_at": datetime.date.today().isoformat(),
        "count": len(registry_items),
        "themes": registry_items,
    }
    out_json = os.path.join(DIST_DIR, "registry.json")
    with open(out_json, "w", encoding="utf-8") as f:
        json.dump(registry, f, ensure_ascii=False, indent=2)
    print(f"OK: validated and packaged {len(registry_items)} theme(s) -> {out_json}")


if __name__ == "__main__":
    main()
