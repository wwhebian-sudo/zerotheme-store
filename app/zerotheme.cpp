// ZeroTheme 2.0 - Theme Store UI for M5Stack Cardputer Zero (320x170 RGB565)
// Features:
//  - True handheld theme store 2x2 poster card grid + detail preview page
//  - Native Cardputer Zero navigation keys WITHOUT Fn: F(up) X(down) Z(left) C(right)
//    (also supports WASD and Arrow keys)
//  - Full theme pack support: home bg, lockscreen wallpaper, desktop wallpaper,
//    colors, AND startup/shutdown/UI sound effects pack with automatic backup/restore.

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <errno.h>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <jpeglib.h>
#include <linux/input.h>
#include <map>
#include <png.h>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include <ft2build.h>
#include FT_FREETYPE_H

namespace fs = std::filesystem;

static constexpr int SCREEN_W = 320;
static constexpr int SCREEN_H = 170;

struct RGB {
    uint8_t r, g, b;
};

static inline uint16_t to565(RGB c) {
    return (uint16_t)(((c.r & 0xF8) << 8) | ((c.g & 0xFC) << 3) | (c.b >> 3));
}

static inline RGB parse_hex(const std::string &hex, RGB fallback = {0, 0, 0}) {
    std::string h = hex;
    if (!h.empty() && h[0] == '#') h = h.substr(1);
    if (h.size() != 6) return fallback;
    unsigned long v = std::strtoul(h.c_str(), nullptr, 16);
    return RGB{(uint8_t)((v >> 16) & 0xFF), (uint8_t)((v >> 8) & 0xFF), (uint8_t)(v & 0xFF)};
}

static inline RGB blend_rgb(RGB dst, RGB src, uint8_t alpha) {
    uint32_t a = alpha, ia = 255 - a;
    return RGB{
        (uint8_t)((src.r * a + dst.r * ia) / 255),
        (uint8_t)((src.g * a + dst.g * ia) / 255),
        (uint8_t)((src.b * a + dst.b * ia) / 255),
    };
}

struct Image {
    int w = 0, h = 0;
    std::vector<RGB> pixels;
    bool valid() const { return w > 0 && h > 0 && (int)pixels.size() == w * h; }
};

struct ThemeMeta {
    std::string id;
    std::string name;
    std::string author = "hebian";
    std::string version = "2.0.0";
    std::string category = "综合";
    std::string desc;
    std::string home_bg = "#000000";
    std::string surface = "#16181D";
    std::string accent = "#22D3EE";
    std::string card_border_center = "#22D3EE";
    std::string card_border_side = "#334155";
    std::string title_text = "#FFFFFF";
    std::string slider_bg = "#1E293B";
    std::string toast_bg = "#1E293B";
    std::string osd_bg = "#0F172A";
    std::string osd_bar_bg = "#334155";
    std::string osd_border = "#22D3EE";
    std::string loading_bg = "#1E293B";
    bool has_audio = false;
    bool is_store_item = false;
    bool installed = true;
    std::string dir;
};

static std::string home_dir() {
    const char *h = std::getenv("HOME");
    return (h && *h) ? std::string(h) : "/home/hebian";
}
static std::string themes_root() { return home_dir() + "/.local/share/zerotheme/themes"; }
static std::string user_wp_dir() { return home_dir() + "/ZeroTheme/wallpapers"; }
static std::string cfg_dir() { return home_dir() + "/.config/zerotheme"; }
static std::string cur_json_path() { return cfg_dir() + "/current.json"; }
static std::string applaunch_cfg() { return home_dir() + "/.config/APPLaunch/config.json"; }
static std::string audio_backup_dir() { return home_dir() + "/zerotheme_backup_applaunch/audio_orig"; }
static std::string audio_target_dir() { return "/usr/share/APPLaunch/share/audio"; }

static std::string read_text(const std::string &path) {
    std::ifstream ifs(path);
    if (!ifs.is_open()) return "";
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

static std::string json_str(const std::string &json, const std::string &key, const std::string &def = "") {
    std::string needle = "\"" + key + "\"";
    auto pos = json.find(needle);
    if (pos == std::string::npos) return def;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return def;
    ++pos;
    while (pos < json.size() && std::isspace((unsigned char)json[pos])) ++pos;
    if (pos >= json.size() || json[pos] != '"') return def;
    ++pos;
    std::string val;
    while (pos < json.size() && json[pos] != '"') {
        if (json[pos] == '\\' && pos + 1 < json.size()) ++pos;
        val.push_back(json[pos++]);
    }
    return val;
}

static bool json_bool(const std::string &json, const std::string &key, bool def = false) {
    std::string needle = "\"" + key + "\"";
    auto pos = json.find(needle);
    if (pos == std::string::npos) return def;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return def;
    ++pos;
    while (pos < json.size() && std::isspace((unsigned char)json[pos])) ++pos;
    if (json.compare(pos, 4, "true") == 0) return true;
    if (json.compare(pos, 5, "false") == 0) return false;
    return def;
}

static std::string current_theme_id() {
    std::string id = json_str(read_text(cur_json_path()), "id");
    return id.empty() ? "default" : id;
}

static bool load_png(const std::string &path, Image &out) {
    FILE *fp = std::fopen(path.c_str(), "rb");
    if (!fp) return false;
    png_byte sig[8];
    if (std::fread(sig, 1, 8, fp) != 8 || png_sig_cmp(sig, 0, 8)) { std::fclose(fp); return false; }
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    if (!png) { std::fclose(fp); return false; }
    png_infop info = png_create_info_struct(png);
    if (!info) { png_destroy_read_struct(&png, nullptr, nullptr); std::fclose(fp); return false; }
    if (setjmp(png_jmpbuf(png))) { png_destroy_read_struct(&png, &info, nullptr); std::fclose(fp); return false; }
    png_init_io(png, fp);
    png_set_sig_bytes(png, 8);
    png_read_info(png, info);
    int w = (int)png_get_image_width(png, info);
    int h = (int)png_get_image_height(png, info);
    png_byte ct = png_get_color_type(png, info);
    png_byte bd = png_get_bit_depth(png, info);
    if (bd == 16) png_set_strip_16(png);
    if (ct == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png);
    if (ct == PNG_COLOR_TYPE_GRAY && bd < 8) png_set_expand_gray_1_2_4_to_8(png);
    if (png_get_valid(png, info, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(png);
    if (ct == PNG_COLOR_TYPE_GRAY || ct == PNG_COLOR_TYPE_GRAY_ALPHA) png_set_gray_to_rgb(png);
    if (ct == PNG_COLOR_TYPE_RGB_ALPHA || ct == PNG_COLOR_TYPE_GRAY_ALPHA) {
        png_color_16 bg = {0, 0, 0, 0, 0};
        png_set_background(png, &bg, PNG_BACKGROUND_GAMMA_SCREEN, 0, 1.0);
        png_set_strip_alpha(png);
    }
    png_read_update_info(png, info);
    out.w = w; out.h = h;
    out.pixels.resize((size_t)w * h);
    std::vector<png_bytep> rows(h);
    for (int y = 0; y < h; ++y) rows[y] = (png_bytep)(&out.pixels[y * w]);
    png_read_image(png, rows.data());
    png_destroy_read_struct(&png, &info, nullptr);
    std::fclose(fp);
    return true;
}

static bool save_png(const std::string &path, const Image &img) {
    if (!img.valid()) return false;
    FILE *fp = std::fopen(path.c_str(), "wb");
    if (!fp) return false;
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    if (!png) { std::fclose(fp); return false; }
    png_infop info = png_create_info_struct(png);
    if (!info) { png_destroy_write_struct(&png, nullptr); std::fclose(fp); return false; }
    if (setjmp(png_jmpbuf(png))) { png_destroy_write_struct(&png, &info); std::fclose(fp); return false; }
    png_init_io(png, fp);
    png_set_IHDR(png, info, img.w, img.h, 8, PNG_COLOR_TYPE_RGB,
                 PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_write_info(png, info);
    std::vector<png_bytep> rows(img.h);
    for (int y = 0; y < img.h; ++y) rows[y] = (png_bytep)(&img.pixels[y * img.w]);
    png_write_image(png, rows.data());
    png_write_end(png, nullptr);
    png_destroy_write_struct(&png, &info);
    std::fclose(fp);
    return true;
}

static bool load_jpeg(const std::string &path, Image &out) {
    FILE *fp = std::fopen(path.c_str(), "rb");
    if (!fp) return false;
    struct jpeg_decompress_struct cinfo{};
    struct jpeg_error_mgr jerr{};
    cinfo.err = jpeg_std_error(&jerr);
    jpeg_create_decompress(&cinfo);
    jpeg_stdio_src(&cinfo, fp);
    if (jpeg_read_header(&cinfo, TRUE) != JPEG_HEADER_OK) { jpeg_destroy_decompress(&cinfo); std::fclose(fp); return false; }
    cinfo.out_color_space = JCS_RGB;
    jpeg_start_decompress(&cinfo);
    out.w = (int)cinfo.output_width; out.h = (int)cinfo.output_height;
    out.pixels.resize((size_t)out.w * out.h);
    while (cinfo.output_scanline < cinfo.output_height) {
        JSAMPROW row = (JSAMPROW)(&out.pixels[cinfo.output_scanline * out.w]);
        jpeg_read_scanlines(&cinfo, &row, 1);
    }
    jpeg_finish_decompress(&cinfo);
    jpeg_destroy_decompress(&cinfo);
    std::fclose(fp);
    return true;
}

static bool load_image(const std::string &path, Image &out) {
    std::string ext = fs::path(path).extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
    if (ext == ".png") return load_png(path, out);
    if (ext == ".jpg" || ext == ".jpeg") return load_jpeg(path, out);
    return load_png(path, out) || load_jpeg(path, out);
}

static Image resize_cover(const Image &src, int tw, int th) {
    Image dst{tw, th, std::vector<RGB>((size_t)tw * th, {0, 0, 0})};
    if (!src.valid()) return dst;
    float sa = (float)src.w / (float)src.h, da = (float)tw / (float)th;
    int cw = src.w, ch = src.h, ox = 0, oy = 0;
    if (sa > da) { cw = (int)(src.h * da); ox = (src.w - cw) / 2; }
    else { ch = (int)(src.w / da); oy = (src.h - ch) / 2; }
    for (int y = 0; y < th; ++y) {
        float sy = oy + (y + 0.5f) * ch / (float)th - 0.5f;
        int y0 = std::clamp((int)std::floor(sy), 0, src.h - 1);
        int y1 = std::min(y0 + 1, src.h - 1);
        float fy = sy - y0;
        for (int x = 0; x < tw; ++x) {
            float sx = ox + (x + 0.5f) * cw / (float)tw - 0.5f;
            int x0 = std::clamp((int)std::floor(sx), 0, src.w - 1);
            int x1 = std::min(x0 + 1, src.w - 1);
            float fx = sx - x0;
            auto lerp = [](float a, float b, float t) { return a + (b - a) * t; };
            const RGB &p00 = src.pixels[y0 * src.w + x0], &p10 = src.pixels[y0 * src.w + x1];
            const RGB &p01 = src.pixels[y1 * src.w + x0], &p11 = src.pixels[y1 * src.w + x1];
            dst.pixels[y * tw + x] = RGB{
                (uint8_t)std::clamp(lerp(lerp(p00.r, p10.r, fx), lerp(p01.r, p11.r, fx), fy), 0.f, 255.f),
                (uint8_t)std::clamp(lerp(lerp(p00.g, p10.g, fx), lerp(p01.g, p11.g, fx), fy), 0.f, 255.f),
                (uint8_t)std::clamp(lerp(lerp(p00.b, p10.b, fx), lerp(p01.b, p11.b, fx), fy), 0.f, 255.f),
            };
        }
    }
    return dst;
}

static std::vector<ThemeMeta> scan_local_themes() {
    std::vector<ThemeMeta> out;
    fs::create_directories(themes_root());
    std::error_code ec;
    for (const auto &entry : fs::directory_iterator(themes_root(), ec)) {
        if (!entry.is_directory()) continue;
        std::string cfg = entry.path().string() + "/theme.json";
        if (!fs::exists(cfg)) continue;
        std::string j = read_text(cfg);
        ThemeMeta t;
        t.id = json_str(j, "id", entry.path().filename().string());
        t.name = json_str(j, "name", t.id);
        t.author = json_str(j, "author", "hebian");
        t.version = json_str(j, "version", "2.0.0");
        t.category = json_str(j, "category", "综合");
        t.desc = json_str(j, "desc", "");
        t.home_bg = json_str(j, "home_bg", "#000000");
        t.surface = json_str(j, "surface", "#16181D");
        t.accent = json_str(j, "accent", "#22D3EE");
        t.card_border_center = json_str(j, "card_border_center", t.accent);
        t.card_border_side = json_str(j, "card_border_side", "#334155");
        t.title_text = json_str(j, "title_text", "#FFFFFF");
        t.slider_bg = json_str(j, "slider_bg", "#1E293B");
        t.toast_bg = json_str(j, "toast_bg", "#1E293B");
        t.osd_bg = json_str(j, "osd_bg", "#0F172A");
        t.osd_bar_bg = json_str(j, "osd_bar_bg", "#334155");
        t.osd_border = json_str(j, "osd_border", t.accent);
        t.loading_bg = json_str(j, "loading_bg", "#1E293B");
        t.has_audio = json_bool(j, "has_audio", fs::exists(entry.path().string() + "/audio/startup.wav"));
        t.dir = entry.path().string();
        t.installed = true;
        out.push_back(t);
    }
    std::sort(out.begin(), out.end(), [](const ThemeMeta &a, const ThemeMeta &b) {
        if (a.id == "default") return true;
        if (b.id == "default") return false;
        return a.name < b.name;
    });
    return out;
}

static bool apply_theme_native_fast(const ThemeMeta &t) {
    // 1. Write current.json directly in C++ (< 1ms, no Python startup!)
    fs::create_directories(cfg_dir());
    bool is_default = (t.id == "default");
    std::string wp = t.dir + "/wallpaper.png";
    std::string hb = t.dir + "/home_bg.png";
    std::string home_bg_img = is_default ? "" : (fs::exists(hb) ? hb : wp);
    std::string lock_wp = is_default ? "" : wp;
    {
        std::ofstream ofs(cur_json_path());
        ofs << "{\n"
            << "  \"id\": \"" << t.id << "\",\n"
            << "  \"name\": \"" << t.name << "\",\n"
            << "  \"home_bg\": \"" << t.home_bg << "\",\n"
            << "  \"home_bg_image\": \"" << home_bg_img << "\",\n"
            << "  \"surface\": \"" << t.surface << "\",\n"
            << "  \"accent\": \"" << t.accent << "\",\n"
            << "  \"card_border_center\": \"" << t.card_border_center << "\",\n"
            << "  \"card_border_side\": \"" << t.card_border_side << "\",\n"
            << "  \"title_text\": \"" << t.title_text << "\",\n"
            << "  \"slider_bg\": \"" << t.slider_bg << "\",\n"
            << "  \"toast_bg\": \"" << t.toast_bg << "\",\n"
            << "  \"osd_bg\": \"" << t.osd_bg << "\",\n"
            << "  \"osd_bar_bg\": \"" << t.osd_bar_bg << "\",\n"
            << "  \"osd_border\": \"" << t.osd_border << "\",\n"
            << "  \"loading_bg\": \"" << t.loading_bg << "\",\n"
            << "  \"lockscreen_wallpaper\": \"" << lock_wp << "\",\n"
            << "  \"desktop_wallpaper\": \"" << wp << "\"\n"
            << "}\n";
    }
    // 2. Clear boot guard
    std::error_code ec;
    fs::remove(cfg_dir() + "/boot_guard", ec);
    // 3. Write APPLaunch lockscreen config
    fs::create_directories(home_dir() + "/.config/APPLaunch");
    {
        std::ofstream ofs(applaunch_cfg());
        if (is_default) ofs << "{}\n";
        else ofs << "{\n  \"lockscreen_wallpaper\": \"" << wp << "\"\n}\n";
    }
    // 4. Rootless instant audio symlink switch from ~/.cache/zerotheme/audio/<id>/
    std::string cur_audio = home_dir() + "/.local/share/zerotheme/current/audio";
    fs::remove_all(cur_audio, ec);
    if (!is_default) {
        std::string cache_dir = home_dir() + "/.cache/zerotheme/audio/" + t.id;
        if (fs::is_directory(cache_dir, ec)) {
            fs::create_directories(cur_audio, ec);
            for (const auto &e : fs::directory_iterator(cache_dir, ec)) {
                if (e.is_regular_file(ec)) {
                    fs::create_symlink(e.path(), fs::path(cur_audio) / e.path().filename(), ec);
                }
            }
        }
    }
    // 5. Trigger desktop wallpaper update fully detached from process group
    std::string wp_cmd = "setsid sh -c 'DISPLAY=:0 WAYLAND_DISPLAY=wayland-0 XDG_RUNTIME_DIR=/run/user/1000 "
                         "pcmanfm --set-wallpaper=\"" + wp + "\" --wallpaper-mode=crop' >/dev/null 2>&1 </dev/null &";
    std::system(wp_cmd.c_str());
    return true;
}

static bool apply_theme_via_python(const std::string &id, bool from_store = false) {
    std::string cmd = "python3 " + home_dir() + "/ZeroTheme/zerotheme_store.py " +
                      (from_store ? "--install " : "--apply-local ") + "'" + id + "' >/dev/null 2>&1";
    return std::system(cmd.c_str()) == 0;
}

static void apply_custom_wallpaper(const std::string &path) {
    Image src;
    if (!load_image(path, src)) return;
    fs::create_directories(cfg_dir());
    std::string wp = cfg_dir() + "/custom_wallpaper.png";
    std::string hb = cfg_dir() + "/custom_home_bg.png";
    save_png(wp, resize_cover(src, 320, 170));
    save_png(hb, resize_cover(src, 320, 150));
    std::string cmd = "python3 " + home_dir() + "/ZeroTheme/zerotheme_store.py --set-wallpaper '" + wp + "' '" + hb + "' >/dev/null 2>&1";
    std::system(cmd.c_str());
}

static std::vector<std::string> scan_wallpapers() {
    std::vector<std::string> out;
    // Only scan curated ZeroTheme wallpapers (exclude private ~/Pictures/DCIM/Camera photos)
    std::string root = user_wp_dir();
    if (!fs::exists(root)) return out;
    std::error_code ec;
    for (const auto &e : fs::directory_iterator(root, ec)) {
        if (!e.is_regular_file()) continue;
        std::string ext = e.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
        if (ext == ".png" || ext == ".jpg" || ext == ".jpeg") out.push_back(e.path().string());
    }
    std::sort(out.begin(), out.end());
    return out;
}

// ---------- Framebuffer + FreeType renderer ----------

static uint32_t utf8_next(const char *&p) {
    unsigned char c = (unsigned char)*p;
    if (!c) return 0;
    if (c < 0x80) { ++p; return c; }
    if ((c & 0xE0) == 0xC0 && p[1]) { uint32_t cp = ((c & 0x1F) << 6) | (p[1] & 0x3F); p += 2; return cp; }
    if ((c & 0xF0) == 0xE0 && p[1] && p[2]) { uint32_t cp = ((c & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); p += 3; return cp; }
    if ((c & 0xF8) == 0xF0 && p[1] && p[2] && p[3]) { uint32_t cp = ((c & 0x07) << 18) | ((p[1] & 0x3F) << 12) | ((p[2] & 0x3F) << 6) | (p[3] & 0x3F); p += 4; return cp; }
    ++p; return '?';
}

struct Canvas {
    std::vector<RGB> back;
    int fb_fd = -1;
    FT_Library ft = nullptr;
    FT_Face face = nullptr;
    int cur_px = 0;

    Canvas() : back((size_t)SCREEN_W * SCREEN_H, {9, 13, 20}) {
        fb_fd = ::open("/dev/fb0", O_RDWR);
        if (FT_Init_FreeType(&ft) == 0) {
            const char *cjk = "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc";
            if (FT_New_Face(ft, cjk, 2, &face) != 0) FT_New_Face(ft, cjk, 0, &face);
            if (face) set_font_size(11);
        }
    }
    ~Canvas() {
        if (face) FT_Done_Face(face);
        if (ft) FT_Done_FreeType(ft);
        if (fb_fd >= 0) ::close(fb_fd);
    }
    void set_font_size(int px) {
        if (!face || cur_px == px) return;
        FT_Set_Pixel_Sizes(face, 0, px);
        cur_px = px;
    }
    void clear(RGB c) { std::fill(back.begin(), back.end(), c); }
    void fill_rect(int x, int y, int w, int h, RGB c) {
        int x0 = std::max(0, x), y0 = std::max(0, y);
        int x1 = std::min(SCREEN_W, x + w), y1 = std::min(SCREEN_H, y + h);
        for (int yy = y0; yy < y1; ++yy)
            for (int xx = x0; xx < x1; ++xx)
                back[yy * SCREEN_W + xx] = c;
    }
    void fill_rect_alpha(int x, int y, int w, int h, RGB c, uint8_t a) {
        int x0 = std::max(0, x), y0 = std::max(0, y);
        int x1 = std::min(SCREEN_W, x + w), y1 = std::min(SCREEN_H, y + h);
        for (int yy = y0; yy < y1; ++yy)
            for (int xx = x0; xx < x1; ++xx)
                back[yy * SCREEN_W + xx] = blend_rgb(back[yy * SCREEN_W + xx], c, a);
    }
    void draw_border(int x, int y, int w, int h, RGB c, int t = 1) {
        fill_rect(x, y, w, t, c);
        fill_rect(x, y + h - t, w, t, c);
        fill_rect(x, y, t, h, c);
        fill_rect(x + w - t, y, t, h, c);
    }
    void blit(int dx, int dy, const Image &img) {
        if (!img.valid()) return;
        for (int y = 0; y < img.h; ++y) {
            int yy = dy + y;
            if (yy < 0 || yy >= SCREEN_H) continue;
            for (int x = 0; x < img.w; ++x) {
                int xx = dx + x;
                if (xx < 0 || xx >= SCREEN_W) continue;
                back[yy * SCREEN_W + xx] = img.pixels[y * img.w + x];
            }
        }
    }
    void draw_text(int x, int y, const std::string &text, RGB color, int px = 11, int max_w = SCREEN_W) {
        if (!face) return;
        set_font_size(px);
        int pen_x = x, baseline = y + px;
        const char *p = text.c_str();
        while (*p) {
            uint32_t cp = utf8_next(p);
            if (!cp) break;
            if (FT_Load_Char(face, cp, FT_LOAD_RENDER) != 0) continue;
            FT_GlyphSlot g = face->glyph;
            int adv = (int)(g->advance.x >> 6);
            if (pen_x - x + adv > max_w) break;
            int gx = pen_x + g->bitmap_left, gy = baseline - g->bitmap_top;
            for (unsigned int r = 0; r < g->bitmap.rows; ++r) {
                int yy = gy + (int)r;
                if (yy < 0 || yy >= SCREEN_H) continue;
                for (unsigned int c = 0; c < g->bitmap.width; ++c) {
                    int xx = gx + (int)c;
                    if (xx < 0 || xx >= SCREEN_W) continue;
                    uint8_t a = g->bitmap.buffer[r * g->bitmap.pitch + c];
                    if (a) back[yy * SCREEN_W + xx] = blend_rgb(back[yy * SCREEN_W + xx], color, a);
                }
            }
            pen_x += adv;
        }
    }
    void present() {
        if (fb_fd < 0) return;
        std::vector<uint16_t> buf((size_t)SCREEN_W * SCREEN_H);
        for (size_t i = 0; i < buf.size(); ++i) buf[i] = to565(back[i]);
        ::lseek(fb_fd, 0, SEEK_SET);
        (void)::write(fb_fd, buf.data(), buf.size() * sizeof(uint16_t));
    }
};

static int open_keyboard() {
    const char *cands[] = {
        "/dev/input/cardputer-zero-internal",
        "/dev/input/event3", "/dev/input/event2", "/dev/input/event1", "/dev/input/event0"
    };
    for (const char *p : cands) {
        int fd = ::open(p, O_RDONLY | O_NONBLOCK);
        if (fd >= 0) return fd;
    }
    return -1;
}

static std::string favs_path() { return cfg_dir() + "/favorites.txt"; }

static std::vector<std::string> load_favs() {
    std::vector<std::string> out;
    std::ifstream ifs(favs_path());
    std::string line;
    while (std::getline(ifs, line)) {
        if (!line.empty()) out.push_back(line);
    }
    return out;
}

static bool is_fav(const std::string &id, const std::vector<std::string> &favs) {
    return std::find(favs.begin(), favs.end(), id) != favs.end();
}

static void toggle_fav(const std::string &id, std::vector<std::string> &favs) {
    auto it = std::find(favs.begin(), favs.end(), id);
    if (it != favs.end()) favs.erase(it);
    else favs.push_back(id);
    fs::create_directories(cfg_dir());
    std::ofstream ofs(favs_path());
    for (const auto &s : favs) ofs << s << "\n";
}

static bool is_en() {
    std::string l = read_text(cfg_dir() + "/lang.conf");
    return !l.empty() && (l[0] == 'e' || l[0] == 'E');
}

static void toggle_lang() {
    fs::create_directories(cfg_dir());
    bool next_en = !is_en();
    std::ofstream(cfg_dir() + "/lang.conf") << (next_en ? "en\n" : "zh\n");
}

static bool is_auto_on() {
    std::string j = read_text(cfg_dir() + "/auto.json");
    return json_bool(j, "enabled", false);
}

static bool is_web_running() {
    return std::system("pgrep -f '[z]erotheme_web.py' >/dev/null 2>&1") == 0;
}

static int run_gui() {
    auto themes = scan_local_themes();
    auto favs = load_favs();
    auto wallpapers = scan_wallpapers();
    const std::vector<std::string> cats_zh = {"全部", "游戏", "动漫", "风景", "科幻", "收藏"};
    const std::vector<std::string> cats_en = {"All", "Game", "Anime", "Scene", "SciFi", "Fav"};
    int cat_idx = 0;
    const std::vector<std::string> accent_palette = {"#22D3EE", "#F5D061", "#FF4FA3", "#4ADE80", "#F97316", "#A855F7", "#EF4444", "#38BDF8"};
    int accent_idx = 0;
    auto visible_themes = [&]() -> std::vector<int> {
        std::vector<int> res;
        for (size_t i = 0; i < themes.size(); ++i) {
            const auto &c = themes[i].category;
            if (cat_idx == 0) res.push_back((int)i);
            else if (cat_idx == 1 && (c.find("游戏") != std::string::npos || c.find("MOBA") != std::string::npos || c.find("战术") != std::string::npos || c.find("开放") != std::string::npos || c.find("策略") != std::string::npos || c.find("冒险") != std::string::npos)) res.push_back((int)i);
            else if (cat_idx == 2 && (c.find("动漫") != std::string::npos || c.find("插画") != std::string::npos)) res.push_back((int)i);
            else if (cat_idx == 3 && (c.find("风景") != std::string::npos || c.find("复古") != std::string::npos)) res.push_back((int)i);
            else if (cat_idx == 4 && c.find("科幻") != std::string::npos) res.push_back((int)i);
            else if (cat_idx == 5 && is_fav(themes[i].id, favs)) res.push_back((int)i);
        }
        return res;
    };
    std::string active_id = current_theme_id();
    Canvas cv;
    int kb_fd = open_keyboard();

    int tab = 0;       // 0=主题商店, 1=壁纸, 2=工具
    bool in_detail = false;
    int sel = 0;
    int sel_wp = 0;
    int sel_tool = 0;
    std::string toast = is_en()
        ? "F/X/Z/C Move · Enter Open · Hold Esc Exit"
        : "F上 X下 Z左 C右 · Enter详情/应用 · 长按Esc退出";
    std::map<std::string, Image> thumb_cache;
    bool esc_holding = false;
    bool show_submit_tip = false;
    std::chrono::steady_clock::time_point esc_start;
    int esc_pct = 0;

    auto get_thumb = [&](const std::string &path, int w, int h) -> const Image * {
        std::string key = path + "@" + std::to_string(w) + "x" + std::to_string(h);
        auto it = thumb_cache.find(key);
        if (it != thumb_cache.end()) return &it->second;
        Image src;
        if (!load_image(path, src)) return nullptr;
        thumb_cache[key] = resize_cover(src, w, h);
        return &thumb_cache[key];
    };

    auto render = [&]() {
        const RGB bg = {9, 13, 20};
        const RGB bar = {14, 20, 31};
        const RGB line = {34, 46, 66};
        const RGB accent = {34, 211, 238};
        const RGB fg = {238, 244, 252};
        const RGB muted = {140, 160, 188};
        const RGB gold = {251, 146, 60};

        cv.clear(bg);
        // Header bar
        cv.fill_rect(0, 0, SCREEN_W, 22, bar);
        cv.fill_rect(0, 21, SCREEN_W, 1, line);
        cv.fill_rect(6, 4, 14, 14, accent);
        cv.draw_text(8, 5, "Z", {6, 16, 22}, 10);
        cv.draw_text(24, 4, "ZeroTheme", fg, 11);

        const bool en = is_en();
        const char *tabs[3] = {en ? "Themes" : "主题", en ? "Walls" : "壁纸", en ? "Tools" : "工具"};
        int tx = 148;
        for (int i = 0; i < 3; ++i) {
            if (i == tab) {
                cv.fill_rect(tx, 3, 46, 15, accent);
                cv.draw_text(tx + (en ? 6 : 12), 4, tabs[i], {5, 16, 22}, 10);
            } else {
                cv.draw_text(tx + (en ? 6 : 12), 4, tabs[i], muted, 10);
            }
            tx += 56;
        }

        if (tab == 0 && in_detail && !themes.empty()) {
            const ThemeMeta &t = themes[sel];
            // Detail view: big artwork left, specs right, included badges bottom
            std::string wp = t.dir + "/wallpaper.png";
            if (const Image *img = get_thumb(wp, 156, 84)) {
                cv.blit(8, 28, *img);
                cv.draw_border(8, 28, 156, 84, parse_hex(t.accent), 2);
            } else {
                cv.fill_rect(8, 28, 156, 84, parse_hex(t.home_bg));
                cv.draw_border(8, 28, 156, 84, parse_hex(t.accent), 2);
            }
            cv.draw_text(172, 29, t.name, fg, 13, 140);
            cv.draw_text(172, 47, t.category + " · v" + t.version, accent, 10, 140);
            cv.draw_text(172, 62, (en ? "By: @" : "作者: @") + t.author, muted, 10, 140);

            // Color swatches
            std::vector<RGB> sw = {parse_hex(t.home_bg), parse_hex(t.surface), parse_hex(t.accent), parse_hex(t.card_border_side), parse_hex(t.title_text)};
            for (size_t i = 0; i < sw.size(); ++i) {
                cv.fill_rect(172 + (int)i * 22, 80, 18, 12, sw[i]);
                cv.draw_border(172 + (int)i * 22, 80, 18, 12, line);
            }
            bool is_cur = (t.id == active_id);
            cv.fill_rect(172, 97, 108, 18, is_cur ? RGB{26, 46, 56} : parse_hex(t.accent));
            cv.draw_text(182, 100, is_cur ? (en ? "Active" : "当前正在使用") : (en ? "Enter: Apply" : "Enter 应用此主题"), is_cur ? accent : RGB{8, 14, 18}, 10);

            // Included content pills
            const char *pills_zh[] = {"主页壁纸", "锁屏", "桌面", "开关机音", "按键音"};
            const char *pills_en[] = {"Home", "Lock", "Desk", "BootSFX", "KeySFX"};
            int px = 8;
            for (int i = 0; i < 5; ++i) {
                bool on = (i < 3) || t.has_audio;
                cv.fill_rect(px, 120, 56, 17, on ? RGB{20, 34, 52} : RGB{18, 22, 30});
                cv.draw_border(px, 120, 56, 17, on ? accent : line);
                cv.draw_text(px + 6, 123, en ? pills_en[i] : pills_zh[i], on ? fg : muted, 9);
                px += 61;
            }
        } else if (tab == 0) {
            // 2x2 Poster Grid (true handheld theme store layout!)
            if (themes.empty()) {
                cv.draw_text(20, 60, "未找到本地主题，请先同步商店", muted, 11);
            } else {
                int page = sel / 4;
                int base = page * 4;
                int cw = 150, ch = 53, gap_x = 8, gap_y = 4;
                for (int slot = 0; slot < 4; ++slot) {
                    int idx = base + slot;
                    if (idx >= (int)themes.size()) break;
                    int col = slot % 2, row = slot / 2;
                    int cx = 6 + col * (cw + gap_x);
                    int cy = 26 + row * (ch + gap_y);
                    const ThemeMeta &t = themes[idx];
                    bool is_sel = (idx == sel);
                    bool is_cur = (t.id == active_id);

                    std::string wp = t.dir + "/wallpaper.png";
                    if (const Image *th = get_thumb(wp, cw, ch)) {
                        cv.blit(cx, cy, *th);
                    } else {
                        cv.fill_rect(cx, cy, cw, ch, parse_hex(t.home_bg));
                    }
                    // Bottom translucent title overlay
                    cv.fill_rect_alpha(cx, cy + ch - 17, cw, 17, {6, 10, 18}, 195);
                    cv.draw_text(cx + 5, cy + ch - 14, t.name, fg, 10, cw - 20);
                    // Accent swatch dot
                    cv.fill_rect(cx + cw - 12, cy + ch - 12, 7, 7, parse_hex(t.accent));
                    // Top badges
                    if (is_cur) {
                        cv.fill_rect(cx + 4, cy + 4, 30, 12, accent);
                        cv.draw_text(cx + 7, cy + 5, en ? "ON" : "已用", {4, 16, 22}, 8);
                    }
                    if (t.has_audio) {
                        cv.fill_rect(cx + cw - 34, cy + 4, 30, 12, gold);
                        cv.draw_text(cx + cw - 31, cy + 5, en ? "SFX" : "含音", {32, 14, 2}, 8);
                    }
                    cv.draw_border(cx, cy, cw, ch, is_sel ? accent : line, is_sel ? 2 : 1);
                }
                int pages = ((int)themes.size() + 3) / 4;
                std::string pg = en
                    ? (std::to_string(themes.size()) + " themes · " + std::to_string(page + 1) + "/" + std::to_string(pages))
                    : ("共 " + std::to_string(themes.size()) + " 套 · " + std::to_string(page + 1) + "/" + std::to_string(pages));
                cv.draw_text(8, 139, en ? "F/X/Z/C Move · Enter Detail" : "F/X/Z/C 移动 · Enter 详情", muted, 8);
                cv.draw_text(218, 139, pg, accent, 8);
            }
        } else if (tab == 1) {
            // 2x2 Wallpaper Thumbnail Grid (matching Theme Store look!)
            if (wallpapers.empty()) {
                cv.draw_text(18, 56, "未发现自定义壁纸", fg, 12);
                cv.draw_text(18, 76, "可放入 ~/Pictures 或用 Web 上传", muted, 10);
            } else {
                int page = sel_wp / 4;
                int base = page * 4;
                int cw = 150, ch = 53, gap_x = 8, gap_y = 4;
                for (int slot = 0; slot < 4; ++slot) {
                    int idx = base + slot;
                    if (idx >= (int)wallpapers.size()) break;
                    int col = slot % 2, row = slot / 2;
                    int cx = 6 + col * (cw + gap_x);
                    int cy = 26 + row * (ch + gap_y);
                    bool is_sel = (idx == sel_wp);
                    if (const Image *th = get_thumb(wallpapers[idx], cw, ch)) {
                        cv.blit(cx, cy, *th);
                    } else {
                        cv.fill_rect(cx, cy, cw, ch, {20, 28, 40});
                    }
                    cv.fill_rect_alpha(cx, cy + ch - 16, cw, 16, {6, 10, 18}, 190);
                    std::string nm = fs::path(wallpapers[idx]).stem().string();
                    cv.draw_text(cx + 5, cy + ch - 13, nm, fg, 9, cw - 10);
                    cv.draw_border(cx, cy, cw, ch, is_sel ? accent : line, is_sel ? 2 : 1);
                }
                int pages = ((int)wallpapers.size() + 3) / 4;
                std::string pg = en
                    ? (std::to_string(wallpapers.size()) + " walls · " + std::to_string(page + 1) + "/" + std::to_string(pages))
                    : ("共 " + std::to_string(wallpapers.size()) + " 张 · " + std::to_string(page + 1) + "/" + std::to_string(pages));
                cv.draw_text(8, 139, en ? "F/X/Z/C Move · Enter Apply" : "F/X/Z/C 移动 · Enter 应用", muted, 8);
                cv.draw_text(218, 139, pg, accent, 8);
            }
        } else {
            bool web_on = is_web_running();
            bool auto_on = is_auto_on();
            std::vector<std::string> items = en ? std::vector<std::string>{
                "Sync GitHub Theme Store",
                web_on ? "Stop Web Store (:8765)" : "Start Web Store (:8765)",
                "Export Current DIY (.ztheme)",
                auto_on ? "Auto Day/Night: ON" : "Auto Day/Night: OFF",
                "Language: English / 中文",
                "Restore Factory Default",
            } : std::vector<std::string>{
                "从 GitHub 同步商店主题",
                web_on ? "关闭 Web 商店/传图 (:8765)" : "开启 Web 商店/传图 (:8765)",
                "导出当前搭配为 .ztheme (DIY)",
                auto_on ? "关闭 昼夜/低电量自动切换" : "开启 昼夜/低电量自动切换",
                "语言切换: 简体中文 / English",
                "一键恢复原厂默认(立即重启)",
            };
            cv.fill_rect(6, 24, 308, 124, {16, 22, 34});
            cv.draw_border(6, 24, 308, 124, line);
            for (size_t i = 0; i < items.size(); ++i) {
                int ry = 27 + (int)i * 17;
                bool s = ((int)i == sel_tool);
                if (s) {
                    cv.fill_rect(11, ry, 298, 16, {34, 62, 86});
                    cv.fill_rect(11, ry, 4, 16, accent);
                }
                cv.draw_text(20, ry + 1, (s ? "> " : "  ") + items[i], s ? fg : muted, 10, 282);
            }
            cv.fill_rect(11, 131, 298, 1, line);
            cv.draw_text(16, 134, en ? "Submit: github.com/wwhebian-sudo/zerotheme-store" : "上架投稿: github.com/wwhebian-sudo/zerotheme-store", accent, 8, 292);
        }

        // Submit-to-store guide modal after DIY export
        if (show_submit_tip) {
            cv.fill_rect_alpha(0, 0, SCREEN_W, SCREEN_H, {4, 7, 12}, 190);
            cv.fill_rect(18, 24, 284, 122, {15, 22, 34});
            cv.draw_border(18, 24, 284, 122, accent, 2);
            cv.draw_text(30, 32, en ? "DIY Exported! How to Publish" : "DIY 主题已导出！如何上架到商店", accent, 11, 260);
            cv.draw_text(30, 52, en ? "1. File saved in ~/ZeroTheme/exports/" : "1. 主题包已保存至 ~/ZeroTheme/exports/", fg, 9, 260);
            cv.draw_text(30, 68, en ? "2. Open github.com/wwhebian-sudo/zerotheme-store" : "2. 打开 github.com/wwhebian-sudo/zerotheme-store", fg, 9, 260);
            cv.draw_text(30, 84, en ? "3. Unzip into themes/<your-id>/ & submit PR" : "3. 解压放入 themes/<id>/ 后提交 Pull Request", fg, 9, 260);
            cv.draw_text(30, 100, en ? "4. Auto-check passes -> live in store!" : "4. Actions 自动校验合并后即全网同步上架", muted, 9, 260);
            cv.draw_text(30, 122, en ? "Press Enter / Esc to close" : "按 Enter 或 Esc 关闭此提示", gold, 9, 260);
        }

        // Long-press Esc exit progress bar overlay
        if (esc_holding && esc_pct > 0) {
            cv.fill_rect(0, 140, SCREEN_W, 10, {10, 16, 26});
            int bw = (SCREEN_W - 16) * std::min(100, esc_pct) / 100;
            cv.fill_rect(8, 142, SCREEN_W - 16, 6, {30, 44, 62});
            cv.fill_rect(8, 142, bw, 6, accent);
        }

        // Bottom hint bar
        cv.fill_rect(0, 150, SCREEN_W, 20, bar);
        cv.fill_rect(0, 150, SCREEN_W, 1, line);
        std::string bottom_msg = (esc_holding && esc_pct > 0)
            ? ((en ? "Hold Esc to exit... " : "继续长按 Esc 退出... ") + std::to_string(std::min(100, esc_pct)) + "%")
            : toast;
        cv.draw_text(8, 153, bottom_msg, fg, 9, SCREEN_W - 16);
        cv.present();
    };

    render();

    bool running = true;
    int last_drawn_pct = -1;
    while (running) {
        if (esc_holding) {
            auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - esc_start).count();
            int pct = (int)std::min<long long>(100, ms * 100 / 2000);
            if (pct >= 100) {
                running = false;
                break;
            }
            if (pct / 2 != last_drawn_pct / 2) {
                esc_pct = pct;
                last_drawn_pct = pct;
                render();
            }
        }
        if (kb_fd < 0) { usleep(50000); kb_fd = open_keyboard(); continue; }
        struct input_event ev{};
        if (::read(kb_fd, &ev, sizeof(ev)) != sizeof(ev)) { usleep(16000); continue; }
        if (ev.type != EV_KEY) continue;

        // Dismiss submit guide modal on any key press
        if (show_submit_tip && ev.value == 1) {
            show_submit_tip = false;
            render();
            continue;
        }

        // Handle Esc long-press (2 seconds) vs short-press
        if (ev.code == KEY_ESC) {
            if (ev.value == 1) {
                if (in_detail) {
                    in_detail = false;
                    toast = "F上 X下 Z左 C右 · Enter详情 · 长按Esc退出";
                    render();
                } else {
                    esc_holding = true;
                    esc_start = std::chrono::steady_clock::now();
                    esc_pct = 1;
                    last_drawn_pct = -1;
                    render();
                }
            } else if (ev.value == 0 && esc_holding) {
                esc_holding = false;
                esc_pct = 0;
                toast = "已取消退出（长按 Esc 2秒可退出）";
                render();
            }
            continue;
        }
        if (ev.value != 1 && ev.value != 2) continue;

        bool changed = false;
        // Cardputer Zero native no-Fn navigation: F(up) X(down) Z(left) C(right)
        switch (ev.code) {
            case KEY_Q:
                running = false;
                break;
            case KEY_BACKSPACE:
                if (in_detail) { in_detail = false; toast = "F上 X下 Z左 C右 · Enter详情 · 长按Esc退出"; changed = true; }
                break;
            case KEY_TAB:
                in_detail = false;
                tab = (tab + 1) % 3;
                toast = (tab == 0) ? "F/X/Z/C 选卡片 · Enter 看详情" : (tab == 1 ? "F/X 选壁纸 · Enter 应用" : "F/X 选择工具 · Enter 执行");
                changed = true;
                break;
            case KEY_P: // Preview sound effect in detail view without restarting!
                if (tab == 0 && in_detail && !themes.empty()) {
                    std::string wav = themes[sel].dir + "/audio/startup.wav";
                    if (fs::exists(wav)) {
                        toast = is_en() ? "Playing preview SFX..." : "正在试听主题开机音效...";
                        std::system(("aplay -q \"" + wav + "\" >/dev/null 2>&1 &").c_str());
                    } else {
                        toast = is_en() ? "No custom SFX in this theme" : "此主题为原厂默认音效";
                    }
                    changed = true;
                }
                break;
            case KEY_H: // Toggle favorite
                if (tab == 0 && !themes.empty()) {
                    toggle_fav(themes[sel].id, favs);
                    toast = is_fav(themes[sel].id, favs)
                        ? (is_en() ? "Added to Favorites" : "已收藏该主题")
                        : (is_en() ? "Removed from Favorites" : "已取消收藏");
                    changed = true;
                }
                break;
            case KEY_E: // DIY accent color cycle in detail view
                if (tab == 0 && in_detail && !themes.empty()) {
                    accent_idx = (accent_idx + 1) % (int)accent_palette.size();
                    themes[sel].accent = accent_palette[accent_idx];
                    themes[sel].card_border_center = accent_palette[accent_idx];
                    themes[sel].osd_border = accent_palette[accent_idx];
                    toast = (is_en() ? "DIY Accent: " : "DIY 强调色: ") + themes[sel].accent;
                    changed = true;
                }
                break;
            case KEY_R: // Cycle category filter
                if (tab == 0 && !in_detail) {
                    cat_idx = (cat_idx + 1) % 6;
                    auto vis = visible_themes();
                    if (!vis.empty()) sel = vis[0];
                    toast = (is_en() ? "Filter: " + cats_en[cat_idx] : "分类筛选: " + cats_zh[cat_idx]) +
                            " (" + std::to_string(vis.size()) + ")";
                    changed = true;
                }
                break;
            case KEY_1: in_detail = false; tab = 0; changed = true; break;
            case KEY_2: in_detail = false; tab = 1; changed = true; break;
            case KEY_3: in_detail = false; tab = 2; changed = true; break;
            case KEY_Z: // Cardputer Zero LEFT
            case KEY_LEFT:
            case KEY_A:
                if (tab == 0 && !in_detail && !themes.empty()) { sel = (sel + (int)themes.size() - 1) % (int)themes.size(); changed = true; }
                else if (tab == 1 && !wallpapers.empty()) { sel_wp = (sel_wp + (int)wallpapers.size() - 1) % (int)wallpapers.size(); changed = true; }
                else { in_detail = false; tab = (tab + 2) % 3; changed = true; }
                break;
            case KEY_C: // Cardputer Zero RIGHT
            case KEY_RIGHT:
            case KEY_D:
                if (tab == 0 && !in_detail && !themes.empty()) { sel = (sel + 1) % (int)themes.size(); changed = true; }
                else if (tab == 1 && !wallpapers.empty()) { sel_wp = (sel_wp + 1) % (int)wallpapers.size(); changed = true; }
                else { in_detail = false; tab = (tab + 1) % 3; changed = true; }
                break;
            case KEY_F: // Cardputer Zero UP (no Fn)
            case KEY_UP:
            case KEY_W:
            case KEY_K:
                if (tab == 0 && !in_detail && !themes.empty()) sel = (sel + (int)themes.size() - 2) % (int)themes.size();
                else if (tab == 1 && !wallpapers.empty()) sel_wp = (sel_wp + (int)wallpapers.size() - 2) % (int)wallpapers.size();
                else if (tab == 2) sel_tool = (sel_tool + 5) % 6;
                changed = true;
                break;
            case KEY_X: // Cardputer Zero DOWN (no Fn)
            case KEY_DOWN:
            case KEY_S:
            case KEY_J:
                if (tab == 0 && !in_detail && !themes.empty()) sel = (sel + 2) % (int)themes.size();
                else if (tab == 1 && !wallpapers.empty()) sel_wp = (sel_wp + 2) % (int)wallpapers.size();
                else if (tab == 2) sel_tool = (sel_tool + 1) % 6;
                changed = true;
                break;
            case KEY_ENTER:
            case KEY_KPENTER:
            case KEY_SPACE:
                if (tab == 0 && !themes.empty()) {
                    if (!in_detail) {
                        in_detail = true;
                        toast = "Enter 立即应用(含壁纸与音效) · Esc 返回";
                    } else {
                        // Also symlink startup.gif if theme includes one
                        if (fs::exists(themes[sel].dir + "/startup.gif")) {
                            std::error_code ec;
                            std::string cur_gif = home_dir() + "/.local/share/zerotheme/current/startup.gif";
                            fs::create_directories(home_dir() + "/.local/share/zerotheme/current", ec);
                            fs::remove(cur_gif, ec);
                            fs::create_symlink(themes[sel].dir + "/startup.gif", cur_gif, ec);
                        }
                        auto draw_transition = [&](const std::string &title, const std::string &sub, int pct, RGB ac) {
                            cv.fill_rect_alpha(0, 0, SCREEN_W, SCREEN_H, {5, 8, 14}, 170);
                            cv.fill_rect(42, 48, 236, 74, {16, 23, 36});
                            cv.draw_border(42, 48, 236, 74, ac, 2);
                            cv.draw_text(58, 60, title, {238, 244, 252}, 12, 204);
                            cv.draw_text(58, 79, sub, {150, 170, 196}, 9, 204);
                            cv.fill_rect(58, 98, 204, 8, {28, 40, 58});
                            cv.fill_rect(58, 98, 204 * std::clamp(pct, 0, 100) / 100, 8, ac);
                            cv.present();
                        };
                        RGB ac = parse_hex(themes[sel].accent);
                        draw_transition("正在应用「" + themes[sel].name + "」", "写入主题配色与免 root 音效...", 35, ac);
                        apply_theme_native_fast(themes[sel]);
                        active_id = themes[sel].id;
                        draw_transition("正在应用「" + themes[sel].name + "」", "正在平滑重启启动器...", 75, ac);
                        for (int p = 80; p <= 100; p += 10) {
                            usleep(30000);
                            draw_transition("正在应用「" + themes[sel].name + "」", "即将进入新主题...", p, ac);
                        }
                        if (kb_fd >= 0) {
                            struct input_event drain{};
                            while (::read(kb_fd, &drain, sizeof(drain)) == sizeof(drain)) {}
                            ::close(kb_fd); kb_fd = -1;
                        }
                        if (cv.fb_fd >= 0) { ::close(cv.fb_fd); cv.fb_fd = -1; }
                        std::system("setsid sh -c 'sleep 0.25 && systemctl --user restart APPLaunch.service' >/dev/null 2>&1 </dev/null &");
                        running = false;
                    }
                } else if (tab == 1 && !wallpapers.empty()) {
                    toast = "正在应用壁纸并重启启动器...";
                    render();
                    apply_custom_wallpaper(wallpapers[sel_wp]);
                    if (kb_fd >= 0) {
                        struct input_event drain{};
                        while (::read(kb_fd, &drain, sizeof(drain)) == sizeof(drain)) {}
                        ::close(kb_fd); kb_fd = -1;
                    }
                    if (cv.fb_fd >= 0) { ::close(cv.fb_fd); cv.fb_fd = -1; }
                    std::system("setsid sh -c 'sleep 0.25 && systemctl --user restart APPLaunch.service' >/dev/null 2>&1 </dev/null &");
                    running = false;
                } else if (tab == 2) {
                    if (sel_tool == 0) {
                        toast = "正在从 GitHub 同步主题商店...";
                        render();
                        int rc = std::system(("python3 " + home_dir() + "/ZeroTheme/zerotheme_store.py --sync-all >/dev/null 2>&1").c_str());
                        themes = scan_local_themes();
                        thumb_cache.clear();
                        sel = 0;
                        toast = (rc == 0) ? ("同步完成，共 " + std::to_string(themes.size()) + " 套主题") : "同步失败，请检查网络";
                    } else if (sel_tool == 1) {
                        if (is_web_running()) {
                            std::system("pkill -f '[z]erotheme_web.py' >/dev/null 2>&1");
                            toast = "Web 商店服务已关闭";
                        } else {
                            std::system(("nohup python3 " + home_dir() + "/ZeroTheme/zerotheme_web.py >/tmp/zerotheme_web.log 2>&1 </dev/null &").c_str());
                            usleep(200000);
                            toast = "Web 商店已开启：http://<IP>:8765";
                        }
                    } else if (sel_tool == 2) {
                        bool en_now = is_en();
                        toast = en_now ? "Exporting DIY package..." : "正在导出 DIY 主题包到 ~/ZeroTheme/exports ...";
                        render();
                        int rc = std::system(("python3 " + home_dir() + "/ZeroTheme/zerotheme_store.py --export-diy >/dev/null 2>&1").c_str());
                        if (rc == 0) {
                            show_submit_tip = true;
                            toast = en_now ? "Exported! Follow guide to publish" : "导出成功！按提示即可提 PR 上架商店";
                        } else {
                            toast = en_now ? "Export failed: apply a theme first" : "导出失败：请先应用一个主题";
                        }
                    } else if (sel_tool == 3) {
                        std::system(("python3 " + home_dir() + "/ZeroTheme/zerotheme_store.py --toggle-auto >/dev/null 2>&1").c_str());
                        toast = is_auto_on() ? "已开启昼夜/低电量自动切换" : "已关闭自动切换";
                    } else if (sel_tool == 4) {
                        toggle_lang();
                        toast = is_en() ? "Switched to English" : "已切换为简体中文";
                    } else if (sel_tool == 5) {
                        const RGB ac_r = {34, 211, 238};
                        cv.fill_rect_alpha(0, 0, SCREEN_W, SCREEN_H, {5, 8, 14}, 170);
                        cv.fill_rect(42, 48, 236, 74, {16, 23, 36});
                        cv.draw_border(42, 48, 236, 74, ac_r, 2);
                        cv.draw_text(58, 60, "正在恢复原厂默认", {238, 244, 252}, 12, 204);
                        cv.draw_text(58, 79, "清除自定义配置并重启启动器...", {150, 170, 196}, 9, 204);
                        cv.fill_rect(58, 98, 204, 8, {28, 40, 58});
                        cv.fill_rect(58, 98, 100, 8, ac_r);
                        cv.present();
                        std::system(("python3 " + home_dir() + "/ZeroTheme/zerotheme_store.py --restore-factory >/dev/null 2>&1").c_str());
                        active_id = "default";
                        cv.fill_rect(58, 98, 204, 8, ac_r);
                        cv.present();
                        if (kb_fd >= 0) {
                            struct input_event drain{};
                            while (::read(kb_fd, &drain, sizeof(drain)) == sizeof(drain)) {}
                            ::close(kb_fd); kb_fd = -1;
                        }
                        if (cv.fb_fd >= 0) { ::close(cv.fb_fd); cv.fb_fd = -1; }
                        std::system("setsid sh -c 'sleep 0.25 && systemctl --user restart APPLaunch.service' >/dev/null 2>&1 </dev/null &");
                        running = false;
                    }
                }
                changed = true;
                break;
            default:
                break;
        }
        if (changed) render();
    }

    if (kb_fd >= 0) {
        struct input_event drain{};
        while (::read(kb_fd, &drain, sizeof(drain)) == sizeof(drain)) {}
        ::close(kb_fd);
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc >= 2) {
        std::string cmd = argv[1];
        if (cmd == "--list") {
            std::string cur = current_theme_id();
            for (const auto &t : scan_local_themes())
                std::cout << (t.id == cur ? "* " : "  ") << t.id << "\t" << t.name << "\t" << t.desc << "\n";
            return 0;
        }
        if (cmd == "--apply" && argc >= 3) {
            return apply_theme_via_python(argv[2], false) ? 0 : 1;
        }
    }
    return run_gui();
}
