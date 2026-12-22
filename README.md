<p align="center">
  <img src="Mixtape/sce_sys/icon0.png" width="128" alt="Vpod app icon">
</p>

<h1 align="center">Vpod</h1>

<p align="center">PS Vita 上的 iPod 风格音乐播放器 —— 网易云音乐、本地曲库与 CoverFlow。</p>

<p align="center">
  <img alt="license" src="https://img.shields.io/badge/license-MIT-blue.svg">
  <img alt="platform" src="https://img.shields.io/badge/platform-PS%20Vita-lightgrey.svg">
</p>

> **本软件仅供学习交流，详见[免责声明](DISCLAIMER.md)。** 本项目是非官方的第三方工具，与网易云音乐及 Apple 均无关联或授权关系。

## 功能简介

**Vpod**（原名 PocketPod）是一个为 PS Vita（PCH-1000）打造的个人音乐播放器，使用 Mixtape 0.9.2 作为播放核心，界面为清爽的浅色 iPod 风格。

- **两级首页**：`网易云音乐`（我创建的 / 我收藏的 / 最近播放）与 `本地音乐`（全部歌曲 / 按作者 / 按文件夹 / 最近添加）。
- **网易云音乐**：使用自己的网易云 Cookie 登录，浏览歌单与最近播放；支持动态专辑封面、在线歌词、封面/元数据缓存，以及标准 128 / 较高 192 / 极高 320 kbps 三档 MP3 音质。
- **本地音乐**：扫描 `ux0:/data/music/`（可在设置中更换），支持专辑封面、同名 `.lrc` 歌词、最近添加，以及 MP3、FLAC、WAV、Ogg Vorbis 等格式。
- **iPod 风界面**：iPod 风格菜单、右侧动态封面、带倒影的 CoverFlow 立体封面切换、正在播放页六行滚动歌词、进度条与触摸控制。
- **下载到本地**：正在播放网易云在线歌曲时按 **□**，保存为 `音乐文件夹/<歌手>/<专辑>/<歌名>.mp3`，并附带同名封面、歌词和 `.meta` 元数据；下载文件与 `ux0:/data/Vpod/cache/` 分开，清理缓存不会删除。
- **缓存上限**：在线缓存最多 100 首，设置 → 曲库 → 清理缓存可一次清空；在线封面走小图缓存，歌单 JSON 本地缓存。
- **按键提示**：○ 确认 / 打开 / 播放，× 取消 / 返回 / 收起 / 退出，□ 下载到本地或重新扫描（视页面而定），START 打开设置。

<p align="center">
  <img src="Mixtape/sce_sys/livearea/contents/bg.png" width="720" alt="Vpod LiveArea 背景">
</p>

## 安装

从本仓库的 **Releases** 下载最新版公开 VPK，用 VitaShell 安装即可。最新版直链：[Vpod_v1.24-net17.vpk](https://github.com/YAKKIIIIII/vpod-psv/releases/download/v1.24-net17/Vpod_v1.24-net17.vpk)（或查看 [所有 Releases](https://github.com/YAKKIIIIII/vpod-psv/releases)）。标题 ID 为 `PPODV0001`，可直接覆盖安装旧版。

- 公开 VPK **不包含任何人的 Cookie**。
- 自 v1.23 起用户数据目录为 `ux0:/data/Vpod/`：`settings.txt`、`cache/`、`quality.txt`、`cookie.txt` 和曲库缓存都在这里。旧版 `ux0:/data/PocketPod/` 不再读取。
- 本地音乐默认目录：`ux0:/data/music/`。
- 需要使用网易云音乐功能时，请使用 **本人账号** 的 Cookie，保存为 `ux0:/data/Vpod/cookie.txt`。步骤见[安装与使用说明](docs/安装与使用.md)。**请勿分享、上传或公开你的 Cookie。**

## 从源码构建

目录布局：

```
Mixtape/        PocketPod/Vpod 界面、Mixtape 播放核心与 VPK 工程
astro/          界面与图形库（MIT）
media-common/   公共文件/标签/封面代码（MIT）
```

依赖：PS Vita 的 [VitaSDK](https://vitasdk.org/)、CMake 3.x、MSYS2 bash。VitaSDK 安装路径通过环境变量 `VITASDK` 指定，并把 `cmake` 放进 `PATH`。示例（Git Bash / MSYS2）：

```bash
export VITASDK=/c/path/to/vitasdk
export PATH="$VITASDK/bin:/c/path/to/cmake/bin:$PATH"
bash ./run_mixtape_config.sh
bash ./run_mixtape_build.sh
```

输出为 `Mixtape/build-vita/Vpod.vpk`。

- 公开构建默认 `POCKETPOD_PRIVATE_COOKIE=OFF`，不编入、不携带 Cookie。
- 仓库中不存在 `netease_cookie_private.h`。如自行进行本地私有测试，请把自有 Cookie 头放在仓库外，并用 `-DPOCKETPOD_PRIVATE_COOKIE=ON` 与 `-DPOCKETPOD_PRIVATE_COOKIE_DIR=...` 指向它；**不要提交或分发这种构建**。
- 版本定义在 `Mixtape/CMakeLists.txt`：当前 `APP_VERSION 1.24-net-stage17`、`VITA_VERSION "01.24"`。
- 重新生成壁纸 / 图标 / LiveArea 素材：`python Mixtape/tools/make_vpod_branding.py`（需要 Pillow 和 numpy）。注意 `Mixtape/sce_sys` 下的三张 LiveArea 图必须是 8-bit 索引调色板 PNG。

## 免责声明与许可

- 使用前请阅读 **[DISCLAIMER.md](DISCLAIMER.md)**。本项目按“现状”提供，不保证可用性；使用第三方客户端可能不符合平台服务条款并带来账号风险。
- 本项目以 **MIT** 许可发布，见 [LICENSE](LICENSE)；上游 Mixtape、Astro、media-common 的版权与许可见各自目录及 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。字体、图标及其许可文件随仓库保留。
- 请勿把真实 Cookie、`netease_cookie_private.h`、私有构建或 `private_do_not_share/` 提交到仓库；`.gitignore` 已做保护。

## 致谢

- [Mixtape](Mixtape/) 0.9.2 播放核心
- [Astro](astro/) 图形与界面库
- [media-common](media-common/) 公共媒体代码
- 各第三方库、字体与图标作者，详见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)
