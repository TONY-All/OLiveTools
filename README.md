# OLiveTools — B站 OBS Studio 原生直播插件

[![License](https://img.shields.io/badge/license-Apache--2.0-blue.svg)](LICENSE)
[![OBS Studio](https://img.shields.io/badge/OBS%20Studio-30%2B%20%2F%2031%2B%20%2F%2032%2B-302E31.svg)](https://obsproject.com/)
[![Platform](https://img.shields.io/badge/platform-Windows%20x64-0078D6.svg)](https://github.com/TONY-All/OLiveTools/releases)

**OLiveTools** 是一个使用 **C++17 + Qt6** 编写的 **OBS Studio 原生插件**，让你无需启动官方「哔哩哔哩直播姬」，直接在 OBS 停靠面板（Dock）内完成 **B 站扫码登录、直播间信息管理、一键开播获取推流码、自动写入 OBS 推流设置以及开关播联动**。

> 本项目专注于「登录 + 直播间控制 + 推流联动」，不包含弹幕监控与发送功能，力求轻量化与 OBS 原生体验。

---

## 功能特性

- **OBS 原生停靠面板（Dock）**：完美融合 OBS 主题（支持 Yami / Grey / Light 等深浅色主题实时跟随），支持窄宽度自适应，无水平滚动条。
- **B 站扫码登录 & 多账号管理**：内置二维码生成，支持多账号本地切换、退出与 HiDPI 高清圆形头像显示。
- **直播间信息管理**：
  - 在二级「直播设置」弹窗中统一管理 **直播标题、主播公告、直播分区**，支持一键从 B 站同步房间信息；
  - **跨分类分区搜索**：支持中文名称与拼音实时模糊搜索、浮层下拉候选列表、相关性排序与键盘 `↑`/`↓`/`Enter`/`Esc` 快捷选择。
- **一键开播 & 人脸核验**：自动完成 B 站开播协议并提取 `RTMP-1 (默认)` / `RTMP-2 (备用)` 推流地址与推流码；触发 `60024` / `60043` 人脸认证时自动弹出认证二维码。
- **OBS 推流深度联动**：
  - 开播后**自动写入 OBS 自定义推流设置**，无需手动复制粘贴推流码；
  - 可选**开播后自动启动 OBS 推流**；
  - 支持**停播延迟缓冲**（默认 `10 秒`，`0~60 秒` 可调），避免推流结束立刻关播导致直播画面末尾内容被截断（倒计时期间支持随时点击「立即关播」）；
  - 监听 OBS 主界面「停止推流」事件，支持「弹窗二次确认后关播（默认）」「直接自动关播」「不联动」三种模式。

---

## 安装指引（Windows x64）

### 环境要求
- **OBS Studio**：推荐 **30.0 / 31.0 / 32.0+**（64 位 Windows 版本）
- 无需安装 Python 或额外运行库（Windows 端网络层使用系统原生 WinHTTP，UI 复用 OBS 内置 Qt6）。

### 安装步骤

前往 [Releases 页面](https://github.com/TONY-All/OLiveTools/releases) 下载最新版本的 `OLiveTools-vX.Y.Z-windows-x64.zip`，解压后按以下任一方式安装：

#### 方式一：安装到 OBS 官方插件目录（推荐，OBS 升级不会覆盖）

1. 关闭正在运行的 OBS Studio；
2. 创建以下目录并将解压出的文件放入对应位置：
   ```text
   C:\ProgramData\obs-studio\plugins\olivetools\
   ├── bin\
   │   └── 64bit\
   │       └── olivetools.dll          <-- 来自 zip 内的 obs-plugins/64bit/olivetools.dll
   └── data\
       └── locale\
           ├── zh-CN.ini               <-- 来自 zip 内的 data/obs-plugins/olivetools/locale/zh-CN.ini
           └── en-US.ini               <-- 来自 zip 内的 data/obs-plugins/olivetools/locale/en-US.ini
   ```
3. 重新启动 OBS Studio。

#### 方式二：直接解压到 OBS 安装目录

1. 关闭正在运行的 OBS Studio；
2. 将 zip 压缩包内的 `obs-plugins` 和 `data` 两个文件夹直接合并复制到 OBS 安装目录（通常为 `C:\Program Files\obs-studio\`）；
3. 重新启动 OBS Studio。

### 卸载方法
关闭 OBS Studio 后，删除上述安装目录中的 `olivetools` 文件夹（或 `olivetools.dll` 及 `data/obs-plugins/olivetools`）即可；插件配置文件位于 `%APPDATA%\obs-studio\plugin_config\olivetools\config.json`，可按需删除。

---

## 使用教程

1. 打开 OBS Studio，在顶部菜单栏点击 **停靠窗口（Docks） → B站直播助手**，将面板拖放到你习惯的位置；
2. 点击 **「扫码登录」**，使用 Bilibili App 扫描二维码完成登录；
3. 点击 **「直播设置」**，修改直播标题、主播公告，或在分区搜索框中输入中文/拼音快速选择分区并点击「更新」；
4. 按需调整 OBS 联动选项（自动写入推流设置、开播后自动推流、停播延迟秒数、OBS 停播联动行为）；
5. 回到主面板点击 **「▶ 开始直播」**（若首次开播触发人脸核验，扫码完成后点击「已完成认证，重新开播」即可）；
6. 直播结束后点击 **「⏹ 停止直播」**（或在 OBS 中点击「停止推流」），等待倒计时结束后会自动关闭 B 站直播间。

---

## 常见问题（FAQ）

**Q: 配置文件保存在哪里？**
- 保存在 OBS 标准插件配置目录：`%APPDATA%\obs-studio\plugin_config\olivetools\config.json`（明文 JSON 格式，包含已登录账号的 Cookie 与插件设置，请勿将此文件分享给他人）。

**Q: 为什么不提供 SRT 推流选项？**
- B 站开播接口在 `protocols[srt]` 中返回的是直播姬私有协议 `rtmpsrt://`（并非标准 `srt://`），上游 OBS Studio 原生不支持该私有协议。国内常规网络下直接使用 `RTMP-1` 即可获得稳定流畅的推流体验。

**Q: 为什么停播时有 10 秒倒计时？**
- 直播画面从推流端到观众端通常存在数秒缓冲延迟，如果停止推流的瞬间立刻调用 B 站关播接口，最后几秒画面会被截断。默认 10 秒缓冲可在「直播设置」中调整为 `0~60 秒`，倒计时期间也可以点击「立即关播」跳过等待。

---

## 自行构建

### 1. 仅运行协议单元测试（无需 OBS / Qt）

```bash
cmake --preset tests-only
cmake --build --preset tests-only
ctest --test-dir build_tests --output-on-failure
```

### 2. 构建 Windows x64 插件

需要 **CMake >= 3.24**、**Visual Studio 2022（C++ 桌面开发）**、**OBS Studio SDK** 和 **Qt6**：

```bash
cmake --preset windows-x64 -DCMAKE_PREFIX_PATH="C:/path/to/obs-sdk;C:/path/to/qt6"
cmake --build --preset windows-x64-relwithdebinfo
cmake --install build_x64 --config RelWithDebInfo
```

也可直接参考 [.github/workflows/build.yml](.github/workflows/build.yml) 使用 GitHub Actions 云端自动构建。

---

## 致谢

- 协议与接口设计参考了开源项目 [ChaceQC/bilibili_live_stream_code](https://github.com/ChaceQC/bilibili_live_stream_code)
- 二维码生成使用了 [Nayuki QR-Code-generator](https://github.com/nayuki/QR-Code-generator)（MIT License）

## 声明与协议

本项目基于 **Apache-2.0** 协议开源，仅用于技术学习与交流，请遵守 B 站平台相关规范，任何不当使用导致的问题自行负责。
