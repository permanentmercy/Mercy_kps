# MercyKPS

[简体中文](#简体中文) | [English](#english)

---

## 简体中文

### 项目概述

**MercyKPS** 是一款面向 Windows 桌面的 Monochrome OLED 深色风格键盘按键统计、键雨特效与实时频谱可视化浮窗工具，采用 **纯原生 C++20（Win32 API + GDI+ + WASAPI）** 编写，单文件可执行程序仅约 **0.55 MB**（便携 ZIP 约 **0.30 MB**），零外部运行时依赖、极低输入延迟与内存占用。

- **透明置顶浮窗（Overlay Window）**：基于 `UpdateLayeredWindow` 逐像素 Alpha 渲染，对 OBS 捕获友好、自动隐藏任务栏图标，支持自由拖拽定位、一键锁定鼠标穿透（Click-Through）与多显示器切换。
- **可视化编辑器（Editor Window）**：Monochrome OLED 深色无边框控制窗口，内置 1:1 网格画布、右侧属性检查器与多配置方案管理，所有修改实时同步到浮窗并自动保存。

### 核心特性

- **实时按键、鼠标与统计组件**：支持键盘按键与鼠标五键（左/右/中/侧键）全局钩子监听，提供每秒点击（KPS）、峰值 KPS（Peak KPS）、实时 BPM、总点击数（Total）、当前触发（Active）与独立按压计数。
- **60 FPS 原生 WASAPI / KPS 频谱可视化**：内置纯 C++ WASAPI Loopback 系统音频采集、1024 点基 2 FFT、CAVA 自动增益、Monstercat 平滑与峰值浮标，支持柱状、曲线与镜像对称样式。
- **双向键雨特效**：支持向上 / 向下两种方向、速度、渐隐、粗细微调、垂直偏移与独立颜色配置。
- **高效画布编辑**：
  - 网格吸附（1:1 缩放基准）与按键间距微调
  - 框选 / `Ctrl + 点击` 多选，右侧属性检查器支持单键与多键批量编辑
  - 右键菜单「格式刷」快速同步样式
  - 快捷键：`Ctrl+Z / Ctrl+Y` 撤销重做、`Ctrl+C / Ctrl+X / Ctrl+V` 复制剪切粘贴、方向键微调、`Del` 删除、`Esc` 取消
- **多配置方案管理**：支持方案切换、新建、导入、导出与删除（保存在 `settings/*.json`）。
- **桌面集成与诊断日志**：
  - 系统托盘常驻、Windows 开机自启注册表集成、中英文界面即时切换
  - 集中式轮转日志（`logs/mercy_kps.log`）与未捕获异常崩溃记录（`crash.txt`）

### 下载与运行

#### 方式一：直接下载安装包或便携版（推荐）

前往 [GitHub Releases](https://github.com/permanentmercy/Mercy_kps/releases) 下载：
- **Windows 安装版**：`MercyKPS_<版本>_windows_x64_setup.exe`（自动创建开始菜单快捷方式与卸载入口）
- **Windows 便携版**：`MercyKPS_<版本>_windows_x64_portable.zip`（约 0.30 MB，解压即用）

#### 方式二：从源码编译

需要 **Windows 10/11**、**CMake 3.20+** 与 **MSVC (Visual Studio 2022+)**。

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

### 目录结构

```text
Mercy_kps/
├── CMakeLists.txt               # C++20 CMake 构建与 CTest 单元测试配置
├── src/
│   ├── main.cpp                 # 应用入口、DPI 感知、单实例互斥量与崩溃捕获
│   ├── app_config.hpp/.cpp      # 零依赖 JSON 配置解析与多方案持久化
│   ├── audio_spectrum.hpp/.cpp  # WASAPI Loopback 音频采集与 1024 点 FFT 频谱引擎
│   ├── dialogs.hpp/.cpp         # Monochrome OLED 无边框弹窗（添加按键/设置/方案管理）
│   ├── editor_window.hpp/.cpp   # 可视化 1:1 网格编辑器与属性检查器
│   ├── i18n.hpp/.cpp            # 中英文词典与 UTF-8/UTF-16 编码转换
│   ├── input_hook.hpp/.cpp      # WH_KEYBOARD_LL / WH_MOUSE_LL 全局输入钩子
│   ├── logger.hpp/.cpp          # 线程安全轮转文件日志（2 MiB × 5）
│   ├── overlay_window.hpp/.cpp  # 透明置顶浮窗、键雨与频谱渲染
│   ├── rain_engine.hpp/.cpp     # 60 FPS 上下双向键雨物理引擎
│   ├── stats_engine.hpp/.cpp    # 实时 KPS、Peak KPS、BPM 与点击统计
│   ├── theme.hpp                # Monochrome OLED 设计令牌单一真源与 DWM 圆角
│   ├── tray_menu.hpp/.cpp       # 系统托盘图标与右键菜单
│   └── resource.rc              # 应用图标资源定义
├── tests/
│   └── test_native_core.cpp     # C++20 核心逻辑单元测试（CTest）
├── assets/icons/                # 应用图标资源
├── scripts/
│   ├── check_standards.ps1      # C++20 代码规范与架构边界门禁
│   ├── release.ps1              # 规范化发版、打包、Banner 生成与 SHA-256 校验脚本
│   └── installer.iss            # Inno Setup Windows x64 安装包脚本
└── docs/                        # 架构、代码规范与发布文档
```

### 开发与校验门禁

```powershell
pwsh -File scripts/check_standards.ps1
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

详细工程文档：
- 架构约束与模块边界：[docs/architecture.md](docs/architecture.md)
- 代码与样式复用规范：[docs/coding-standards.md](docs/coding-standards.md)
- PR 审查清单：[docs/pr-review-checklist.md](docs/pr-review-checklist.md)
- 性能与热路径设计：[docs/performance.md](docs/performance.md)
- 诊断日志与故障排查：[docs/diagnostics.md](docs/diagnostics.md)
- 规范化发布指南：[docs/release.md](docs/release.md)

---

## English

### Overview

**MercyKPS** is a Monochrome OLED dark-themed key press visualizer, key rain overlay, and real-time audio/KPS spectrum widget for Windows, written in **pure native C++20 (Win32 API + GDI+ + WASAPI)**. The standalone executable is **~0.55 MB** (~0.30 MB portable ZIP) with zero external runtime dependencies and ultra-low input latency.

- **Overlay Window**: Per-pixel alpha layered window (`UpdateLayeredWindow`), OBS-friendly, hidden from the taskbar, with drag positioning, one-click click-through lock, and multi-monitor support.
- **Editor Window**: Frameless Monochrome OLED 1:1 grid editor with a right-hand property inspector and multi-profile management.

### Build from Source

Requires **Windows 10/11**, **CMake 3.20+**, and **MSVC (Visual Studio 2022+)**.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

### License

[MIT](LICENSE)
