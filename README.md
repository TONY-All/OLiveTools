# OLiveTools — B站 OBS Studio 原生直播插件

参考 [ChaceQC/bilibili_live_stream_code](https://github.com/ChaceQC/bilibili_live_stream_code) 的 B 站直播协议实现的 **OBS Studio 原生 C++17 + Qt6 插件**，无需启动官方“哔哩哔哩直播姬”，直接在 OBS 内完成登录、推流码获取与开关播联动。

## 功能特性

- **OBS 原生停靠面板（Dock）**：安装后在 OBS 顶部菜单 `停靠窗口 -> B站直播助手` 打开，可自由停靠在主界面侧边。
- **B 站扫码登录与多账号管理**：内置二维码生成，支持多账号本地切换与退出；配置文件明文保存在 OBS 插件配置目录 `config.json`。
- **直播间管理**：支持修改并同步直播标题、主播公告、主/子分区。
- **开播获取推流码 & 人脸认证**：完整实现 APP 签名三步开播协议，自动处理 `60024` / `60043` 人脸核验弹窗，提取 `RTMP-1`、`RTMP-2`、`SRT` 三种推流协议信息。
- **OBS 推流深度联动**：
  - 开播后自动将推流地址与推流码写入 OBS 自定义推流服务（支持 RTMP 与 SRT）；
  - 可选开播后自动启动 OBS 推流；
  - 在 OBS 中点击「停止推流」时，默认弹窗二次确认后同步关闭 B 站直播间（可在面板中切换为自动关播或仅手动关播）。

## 构建说明

### 环境要求

- **CMake** >= 3.24
- **C++17 编译器**（Windows 推荐 Visual Studio 2022 + C++ 桌面开发组件）
- **OBS Studio SDK**（`libobs`、`obs-frontend-api`，兼容 OBS 30.x / 31.x+）
- **Qt6**（`Core`、`Widgets`、`Network`，建议与 OBS Studio 同版本）

### 1. 仅运行协议单元测试（无需 OBS / Qt）

```bash
cmake --preset tests-only
cmake --build --preset tests-only
ctest --test-dir build_tests --output-on-failure
```

### 2. 构建 OBS 插件（Windows x64 示例）

```bash
cmake --preset windows-x64 -DCMAKE_PREFIX_PATH="C:/path/to/obs-studio/build_x64/rundir/RelWithDebInfo;C:/path/to/qt6"
cmake --build --preset windows-x64-relwithdebinfo
cmake --install build_x64 --config RelWithDebInfo
```

## 安装到 OBS Studio（Windows）

将构建安装目录 `release/windows-x64/` 下的文件复制到 OBS Studio 安装目录（例如 `C:\Program Files\obs-studio\`）：

- `obs-plugins/64bit/olivetools.dll` → `<OBS安装目录>/obs-plugins/64bit/`
- `data/obs-plugins/olivetools/locale/*.ini` → `<OBS安装目录>/data/obs-plugins/olivetools/locale/`

重启 OBS Studio 后，在菜单栏 **停靠窗口（Docks） -> B站直播助手** 中开启面板即可使用。

## 声明

本项目仅用于技术学习与交流，请遵守 B 站平台相关规范，任何不当使用导致的问题自行负责。
