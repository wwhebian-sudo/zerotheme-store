<!-- en-overview-added -->
> **English Overview** · *Full Chinese documentation is preserved below.*

# zerotheme-store

Theme store & launcher customization hub for **M5Stack CardputerZero** (`320×170`).

- **Hardware / Platform**: M5Stack CardputerZero (ARM64 Linux, 320×170)
- **Author**: [Hebian (`wwhebian-sudo`)](https://github.com/wwhebian-sudo)

---

# ZeroTheme Store · Cardputer Zero 主题商店

面向 M5Stack Cardputer Zero（`320×170`）的开源主题商店仓库。  
通过 **GitHub PR 投稿 + GitHub Actions 自动校验 + GitHub Pages 静态分发**，零服务器成本运行。

## 目录结构

```text
zerotheme-store/
├── .github/workflows/build-registry.yml   # 自动校验与构建工作流
├── scripts/validate_and_build.py          # 主题校验、打包 .ztheme、生成 registry.json
├── themes/
│   ├── cyber-green/
│   │   ├── theme.json                     # 必填：主题配置
│   │   ├── wallpaper.png                  # 必填：320×170 桌面/锁屏壁纸
│   │   └── home_bg.png                    # 可选：320×150 启动器主页背景
│   └── ...
├── dist/                                  # 自动生成（GitHub Pages 发布目录）
│   ├── registry.json
│   └── packages/
│       └── <id>-<version>.ztheme
└── README.md
```

## 社区投稿规则

1. **Fork 本仓库**，在 `themes/<你的主题id>/` 下新建目录。
2. 主题 `id` 仅允许小写字母、数字、连字符（`a-z0-9-`），长度 `2~32`。
3. **必备文件**：
   - `theme.json`：包含 `id`、`name`、`author`、`version`、`desc` 及配色字段（`#RRGGBB`）。
   - `wallpaper.png`：推荐 `320×170` PNG（最大不超过 `2048×2048`）。
4. **安全限制**：
   - 仅允许 `.json`、`.png`、`.jpg`、`.jpeg`、`.wav`、`.mp3` 文件。
   - **严禁**任何脚本、可执行文件或隐藏文件。
   - 单主题总大小不超过 `5MB`。
5. 提交 **Pull Request**，Actions 自动校验通过后由维护者合并上架。

## `theme.json` 示例

```json
{
  "id": "cyber-green",
  "name": "赛博黑绿",
  "author": "hebian",
  "version": "1.0.0",
  "desc": "黑底荧光绿与科技网格",
  "home_bg": "#070D0A",
  "surface": "#0D1913",
  "accent": "#00FF88",
  "card_border_center": "#00FF88",
  "card_border_side": "#18402E",
  "title_text": "#E6FFF2",
  "slider_bg": "#102219",
  "toast_bg": "#0D3322",
  "osd_bg": "#0C1A13",
  "osd_bar_bg": "#1E3D2E",
  "osd_border": "#00AA5B",
  "loading_bg": "#0D3322"
}
```

## 推送到 GitHub 并启用商店

```bash
git init
git add .
git commit -m "init ZeroTheme Store with 6 built-in themes"
git branch -M main
git remote add origin https://github.com/<你的用户名>/zerotheme-store.git
git push -u origin main
```

然后在 GitHub 仓库 → **Settings → Pages → Build and deployment → Source** 选择 **GitHub Actions**。  
发布完成后，商店索引地址即为：

```text
https://<你的用户名>.github.io/zerotheme-store/registry.json
```
