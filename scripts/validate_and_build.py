#!/usr/bin/env python3
"""Validate themes/*, package .ztheme (ZIP), generate dist/registry.json AND dist/index.html store portal."""
import datetime
import html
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

ALLOWED_EXTS = {".json", ".png", ".jpg", ".jpeg", ".wav", ".mp3", ".gif"}
MAX_THEME_BYTES = 5 * 1024 * 1024
ID_RE = re.compile(r"^[a-z0-9][a-z0-9-]{1,31}$")
HEX_RE = re.compile(r"^#[0-9A-Fa-f]{6}$")
REQUIRED_STR = ["id", "name", "author", "version", "desc"]
COLOR_KEYS = [
    "home_bg", "surface", "accent", "card_border_center",
    "card_border_side", "title_text", "slider_bg",
    "toast_bg", "osd_bg", "osd_bar_bg", "osd_border", "loading_bg",
]
AUDIO_MAP = {
    "startup.wav": ["Ding2.wav", "startup.mp3"],
    "shutdown.wav": ["shutdown.wav"],
    "click.wav": ["click.wav", "launch-wizard-key.wav"],
    "select.wav": ["key_back.wav", "select.mp3", "switch.wav"],
    "enter.wav": ["enter.wav", "key_enter.wav"],
    "lock.wav": ["lock.mp3", "launch-wizard-lock.wav"],
    "unlock.wav": ["unlock.mp3", "launch-wizard-unlock.wav"],
}


def build_pretranscoded_audio(tdir, tmp_dir):
    """Normalize key SFX peak to -11dB (leaving startup/shutdown untouched) and pre-transcode MP3 slots."""
    import subprocess, struct, wave
    src_dir = os.path.join(tdir, "audio")
    if not os.path.isdir(src_dir):
        return []
    os.makedirs(tmp_dir, exist_ok=True)
    target_peak = 10 ** (-11.0 / 20.0)
    norm_srcs = {}
    for kf in ("select.wav", "click.wav", "enter.wav"):
        sp = os.path.join(src_dir, kf)
        if not os.path.isfile(sp):
            continue
        try:
            with wave.open(sp, "rb") as wf:
                params = wf.getparams()
                fr = wf.readframes(wf.getnframes())
            vals = struct.unpack("<" + "h" * (len(fr) // 2), fr)
            if vals:
                pk = max(abs(v) for v in vals) / 32768.0
                if pk > target_peak:
                    g = target_peak / pk
                    scaled = [max(-32767, min(32767, int(v * g))) for v in vals]
                    np = os.path.join(tmp_dir, f"_norm_{kf}")
                    with wave.open(np, "wb") as wf:
                        wf.setparams(params)
                        wf.writeframes(struct.pack("<" + "h" * len(scaled), *scaled))
                    norm_srcs[kf] = np
        except Exception:
            pass
    if not shutil.which("ffmpeg"):
        return []
    out_files = []
    for src_name, targets in AUDIO_MAP.items():
        src = norm_srcs.get(src_name) or os.path.join(src_dir, src_name)
        if not os.path.isfile(src):
            continue
        for tname in targets:
            rel = f"audio/{tname}"
            if tname == src_name:
                continue
            dst = os.path.join(tmp_dir, tname)
            if tname.lower().endswith(".mp3"):
                r = subprocess.run(
                    ["ffmpeg", "-y", "-loglevel", "error", "-i", src,
                     "-codec:a", "libmp3lame", "-ar", "44100", "-ac", "1", "-b:a", "128k", dst],
                    check=False,
                )
                if r.returncode == 0 and os.path.isfile(dst):
                    out_files.append((dst, rel))
            else:
                out_files.append((src, rel))
    return out_files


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


def build_store_html(registry):
    data_json = json.dumps(registry["themes"], ensure_ascii=False).replace("</", "<\\/")
    return f'''<!doctype html>
<html lang="zh-CN">
<head>
<meta charset="utf-8"/>
<meta name="viewport" content="width=device-width,initial-scale=1"/>
<title>ZeroTheme Store · Cardputer Zero 主题商店</title>
<style>
:root{{--bg:#090d14;--card:#121926;--card-h:#172133;--line:#222e42;--fg:#eef4fc;--muted:#8fa3bf;--accent:#22d3ee}}
*{{box-sizing:border-box}}
body{{margin:0;background:radial-gradient(circle at 15% 0%,#14233b 0%,#090d14 48%);color:var(--fg);font-family:"PingFang SC","Microsoft YaHei",system-ui,-apple-system,sans-serif;min-height:100vh}}
.wrap{{max-width:1160px;margin:0 auto;padding:0 20px 60px}}
header{{position:sticky;top:0;z-index:20;backdrop-filter:blur(16px);background:rgba(9,13,20,.78);border-bottom:1px solid var(--line)}}
.nav{{max-width:1160px;margin:0 auto;padding:14px 20px;display:flex;align-items:center;gap:16px;flex-wrap:wrap}}
.brand{{display:flex;align-items:center;gap:10px;font-weight:800;font-size:18px;letter-spacing:.3px}}
.logo{{width:30px;height:30px;border-radius:9px;background:linear-gradient(135deg,#22d3ee,#a855f7 55%,#fb923c);display:grid;place-items:center;font-size:14px;color:#fff;box-shadow:0 6px 18px rgba(34,211,238,.35)}}
.count-pill{{background:rgba(34,211,238,.12);border:1px solid rgba(34,211,238,.35);color:#7ce8fb;font-size:12px;font-weight:700;padding:3px 10px;border-radius:999px}}
.search{{flex:1;min-width:180px;max-width:340px;margin-left:auto;background:#0e1420;border:1px solid var(--line);border-radius:999px;padding:8px 16px;color:var(--fg);outline:none;font-size:13px}}
.search:focus{{border-color:var(--accent)}}
.btn-gh{{background:#1c273a;color:var(--fg);text-decoration:none;font-size:13px;padding:8px 14px;border-radius:999px;border:1px solid var(--line);font-weight:600}}
.btn-gh:hover{{border-color:var(--accent);color:var(--accent)}}
.hero{{margin:24px 0 22px;position:relative;border-radius:22px;overflow:hidden;border:1px solid rgba(255,255,255,.10);min-height:290px;display:flex;align-items:flex-end;box-shadow:0 24px 60px rgba(0,0,0,.45)}}
.hero img{{position:absolute;inset:0;width:100%;height:100%;object-fit:cover;filter:brightness(.82)}}
.hero::after{{content:"";position:absolute;inset:0;background:linear-gradient(90deg,rgba(6,10,18,.92) 0%,rgba(6,10,18,.58) 52%,rgba(6,10,18,.12) 100%)}}
.hero-body{{position:relative;z-index:2;padding:34px;max-width:560px}}
.pill{{display:inline-flex;align-items:center;gap:6px;background:rgba(34,211,238,.16);border:1px solid rgba(34,211,238,.45);color:#7ce8fb;font-size:12px;font-weight:600;padding:4px 12px;border-radius:999px;margin-bottom:12px}}
.hero h1{{margin:0 0 8px;font-size:32px;line-height:1.15}}
.hero p{{margin:0 0 18px;color:#c7d6eb;font-size:14px;line-height:1.6}}
.actions{{display:flex;gap:10px;flex-wrap:wrap}}
.btn{{border:0;border-radius:10px;padding:10px 18px;font-weight:700;font-size:13px;cursor:pointer;text-decoration:none;display:inline-flex;align-items:center;gap:6px}}
.btn-primary{{background:linear-gradient(135deg,#22d3ee,#38bdf8);color:#041219}}
.btn-sec{{background:rgba(255,255,255,.1);color:#fff;border:1px solid rgba(255,255,255,.18)}}
.cats{{display:flex;gap:8px;flex-wrap:wrap;margin:18px 0 20px}}
.cat{{background:#121926;border:1px solid var(--line);color:var(--muted);padding:7px 15px;border-radius:999px;font-size:13px;cursor:pointer;font-weight:600;transition:.15s}}
.cat:hover,.cat.active{{background:var(--accent);color:#041219;border-color:var(--accent)}}
.grid{{display:grid;grid-template-columns:repeat(auto-fill,minmax(270px,1fr));gap:18px}}
.card{{background:var(--card);border:1px solid var(--line);border-radius:16px;overflow:hidden;transition:transform .2s,border-color .2s,box-shadow .2s;cursor:pointer;display:flex;flex-direction:column}}
.card:hover{{transform:translateY(-4px);border-color:rgba(34,211,238,.6);box-shadow:0 16px 36px rgba(0,0,0,.38)}}
.thumb{{position:relative;aspect-ratio:16/9;overflow:hidden;background:#0c111b}}
.thumb img{{width:100%;height:100%;object-fit:cover;transition:transform .35s}}
.card:hover .thumb img{{transform:scale(1.05)}}
.tag-cat{{position:absolute;top:10px;left:10px;background:rgba(6,10,18,.76);backdrop-filter:blur(6px);color:#fff;font-size:11px;padding:3px 9px;border-radius:999px;border:1px solid rgba(255,255,255,.16)}}
.tag-sfx{{position:absolute;top:10px;right:10px;background:rgba(251,146,60,.88);color:#1f0f02;font-size:11px;font-weight:700;padding:3px 8px;border-radius:999px}}
.meta{{padding:14px 15px 15px;display:flex;flex-direction:column;gap:6px;flex:1}}
.title-row{{display:flex;align-items:center;justify-content:space-between;gap:8px}}
.tname{{font-weight:700;font-size:15px}}
.swatch{{width:14px;height:14px;border-radius:50%;border:2px solid rgba(255,255,255,.35);flex-shrink:0}}
.tdesc{{color:var(--muted);font-size:12.5px;line-height:1.45;flex:1}}
.foot{{display:flex;align-items:center;justify-content:space-between;margin-top:8px;padding-top:10px;border-top:1px solid rgba(255,255,255,.06);font-size:12px;color:#7d92b0}}
.dl-mini{{background:#1b2840;color:#7ce8fb;border:1px solid #2b3f60;border-radius:8px;padding:5px 11px;font-size:12px;font-weight:600;text-decoration:none}}
.modal-bg{{position:fixed;inset:0;background:rgba(3,6,12,.78);backdrop-filter:blur(8px);display:none;align-items:center;justify-content:center;padding:20px;z-index:50}}
.modal-bg.open{{display:flex}}
.modal{{background:#111827;border:1px solid #2c3c56;border-radius:20px;max-width:640px;width:100%;overflow:hidden;box-shadow:0 30px 80px rgba(0,0,0,.6)}}
.modal img{{width:100%;aspect-ratio:16/9;object-fit:cover;display:block}}
.modal-b{{padding:22px 24px}}
.badges{{display:flex;gap:8px;flex-wrap:wrap;margin:12px 0 16px}}
.b{{background:#1a2538;border:1px solid #2c3c56;font-size:12px;padding:4px 10px;border-radius:8px;color:#cde0f5}}
.cmd{{background:#090d14;border:1px solid #243248;border-radius:10px;padding:10px 12px;font-family:ui-monospace,Consolas,monospace;font-size:12px;color:#7ce8fb;word-break:break-all;margin:10px 0 16px}}
</style>
</head>
<body>
<header>
  <div class="nav">
    <div class="brand"><div class="logo">ZT</div><span>ZeroTheme 主题商店</span><span class="count-pill" id="totalBadge">共 {len(registry["themes"])} 套</span></div>
    <input id="q" class="search" placeholder="搜索主题名、作者、风格..."/>
    <a class="btn-gh" href="https://github.com/wwhebian-sudo/zerotheme-store#readme" target="_blank">投稿 / PR 上架</a>
  </div>
</header>
<div class="wrap">
  <section class="hero" id="hero">
    <img id="heroImg" src="previews/cyber-tokyo.png" alt="精选主题"/>
    <div class="hero-body">
      <div class="pill">★ 精选推荐 · 含开关机音效包</div>
      <h1 id="heroTitle">赛博雨夜东京</h1>
      <p id="heroDesc">为 Cardputer Zero (320×170) 精心适配的一站式主题包：高清锁屏与桌面壁纸、暗化启动器主页、配套卡片配色，以及专属开关机与按键音效。</p>
      <div class="actions">
        <a id="heroDl" class="btn btn-primary" href="packages/cyber-tokyo-2.0.0.ztheme">下载主题包 (.ztheme)</a>
        <button class="btn btn-sec" onclick="openById('cyber-tokyo')">查看安装命令</button>
      </div>
    </div>
  </section>

  <div class="cats" id="cats"></div>
  <div class="grid" id="grid"></div>
</div>

<div class="modal-bg" id="modalBg" onclick="if(event.target===this)this.classList.remove('open')">
  <div class="modal">
    <img id="mImg" src="" alt=""/>
    <div class="modal-b">
      <div class="title-row"><h2 id="mTitle" style="margin:0"></h2><span id="mVer" style="color:#8fa3bf;font-size:13px"></span></div>
      <p id="mDesc" style="color:#a9bdd6;font-size:13px;margin:8px 0 0"></p>
      <div class="badges" id="mBadges"></div>
      <div style="font-size:12px;color:#8fa3bf">在 Cardputer Zero 上一键下载并应用：</div>
      <div class="cmd" id="mCmd"></div>
      <div class="actions">
        <a id="mDl" class="btn btn-primary" href="#">下载 .ztheme</a>
        <button class="btn btn-sec" onclick="copyCmd()">复制命令</button>
        <button class="btn btn-sec" onclick="document.getElementById('modalBg').classList.remove('open')" style="margin-left:auto">关闭</button>
      </div>
    </div>
  </div>
</div>

<script>
const THEMES = {data_json};
const CATS = ["全部", ...new Set(THEMES.map(t => t.category || "综合"))];
let curCat = "全部";

const catsEl = document.getElementById("cats");
function renderCats() {{
  catsEl.innerHTML = CATS.map(c =>
    `<button class="cat ${{c===curCat?'active':''}}" onclick="setCat('${{c}}')">${{c}}</button>`
  ).join("");
}}
function setCat(c) {{ curCat = c; renderCats(); renderGrid(); }}

function fmtSize(b) {{ return b > 1048576 ? (b/1048576).toFixed(2)+' MB' : Math.max(1, Math.round(b/1024))+' KB'; }}

function renderGrid() {{
  const q = document.getElementById("q").value.trim().toLowerCase();
  const list = THEMES.filter(t =>
    (curCat === "全部" || t.category === curCat) &&
    (!q || (t.name + t.desc + t.author + t.id + (t.category||"")).toLowerCase().includes(q))
  );
  document.getElementById("totalBadge").textContent = (list.length === THEMES.length) ? `共 ${{THEMES.length}} 套` : `显示 ${{list.length}} / ${{THEMES.length}} 套`;
  document.getElementById("grid").innerHTML = list.map(t => `
    <article class="card" onclick="openById('${{t.id}}')">
      <div class="thumb">
        <img src="${{t.preview_url}}" alt="${{t.name}}" loading="lazy"/>
        <span class="tag-cat">${{t.category || '综合'}}</span>
        ${{t.has_audio ? '<span class="tag-sfx">♪ 含音效</span>' : ''}}
      </div>
      <div class="meta">
        <div class="title-row">
          <div class="tname">${{t.name}}</div>
          <span class="swatch" style="background:${{t.accent}}" title="强调色 ${{t.accent}}"></span>
        </div>
        <div class="tdesc">${{t.desc}}</div>
        <div class="foot">
          <span>@${{t.author}} · v${{t.version}} · ${{fmtSize(t.size)}}</span>
          <a class="dl-mini" href="${{t.download_url}}" onclick="event.stopPropagation()">下载</a>
        </div>
      </div>
    </article>
  `).join("") || '<p style="color:#8fa3bf">没有找到匹配的主题</p>';
}}

function openById(id) {{
  const t = THEMES.find(x => x.id === id);
  if (!t) return;
  document.getElementById("mImg").src = t.preview_url;
  document.getElementById("mTitle").textContent = t.name;
  document.getElementById("mVer").textContent = `v${{t.version}} · @${{t.author}} · ${{fmtSize(t.size)}}`;
  document.getElementById("mDesc").textContent = t.desc;
  document.getElementById("mDl").href = t.download_url;
  const cmd = `python3 ~/ZeroTheme/zerotheme_store.py --install ${{t.id}}`;
  document.getElementById("mCmd").textContent = cmd;
  const badges = ["桌面壁纸 320×170", "锁屏壁纸", "启动器主页", "配套配色"];
  if (t.has_audio) badges.push("开机音乐", "关机音乐", "按键/锁屏音效");
  document.getElementById("mBadges").innerHTML = badges.map(b => `<span class="b">✓ ${{b}}</span>`).join("");
  document.getElementById("modalBg").classList.add("open");
}}
function copyCmd() {{
  navigator.clipboard.writeText(document.getElementById("mCmd").textContent);
}}
document.getElementById("q").addEventListener("input", renderGrid);
const feat = THEMES.find(t => t.id === "cyber-tokyo") || THEMES[0];
if (feat) {{
  document.getElementById("heroImg").src = feat.preview_url;
  document.getElementById("heroTitle").textContent = feat.name;
  document.getElementById("heroDesc").textContent = feat.desc;
  document.getElementById("heroDl").href = feat.download_url;
}}
renderCats();
renderGrid();
</script>
</body>
</html>'''


def main():
    base_url = os.environ.get("STORE_BASE_URL", "").rstrip("/")
    errors = []
    if not os.path.isdir(THEMES_DIR):
        print("themes/ directory not found", file=sys.stderr)
        sys.exit(1)

    if os.path.isdir(DIST_DIR):
        shutil.rmtree(DIST_DIR)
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
        tmp_audio = os.path.join(DIST_DIR, "_tmp_audio", meta["id"])
        extra_audio = build_pretranscoded_audio(tdir, tmp_audio)
        seen_rels = set()
        with zipfile.ZipFile(pkg_path, "w", compression=zipfile.ZIP_DEFLATED) as zf:
            for full, rel in sorted(files + extra_audio, key=lambda x: x[1]):
                if rel in seen_rels:
                    continue
                seen_rels.add(rel)
                zf.write(full, rel)
        if os.path.isdir(tmp_audio):
            shutil.rmtree(tmp_audio, ignore_errors=True)

        prev_file = "preview.png" if os.path.isfile(os.path.join(tdir, "preview.png")) else "wallpaper.png"
        prev_name = f"{meta['id']}.png"
        shutil.copy2(os.path.join(tdir, prev_file), os.path.join(PREV_DIR, prev_name))

        rel_dl = f"packages/{pkg_name}"
        rel_prev = f"previews/{prev_name}"
        registry_items.append({
            "id": meta["id"],
            "name": meta["name"],
            "author": meta["author"],
            "version": meta["version"],
            "category": meta.get("category", "综合"),
            "desc": meta["desc"],
            "accent": meta.get("accent", "#22D3EE"),
            "has_audio": bool(meta.get("has_audio", False)),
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
    out_html = os.path.join(DIST_DIR, "index.html")
    with open(out_html, "w", encoding="utf-8") as f:
        f.write(build_store_html(registry))
    print(f"OK: validated and packaged {len(registry_items)} theme(s) -> {out_json} & {out_html}")


if __name__ == "__main__":
    main()
