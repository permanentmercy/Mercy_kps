# MercyKPS

[简体中文](#简体中文) | [English](#english)

---

## 简体中文

### 项目概述

**MercyKPS** 是一款面向 Windows 桌面的 Monochrome OLED 深色风格键盘按键统计、键雨特效与实时频谱可视化浮窗工具。自 **v3.0.0** 起，Windows 发布版采用 **纯原生 C++20（Win32 + GDI+ + WASAPI）** 构建，单文件可执行程序仅约 **0.55 MB**（便携 ZIP 约 **0.30 MB**），零外部运行时依赖、极低输入延迟与内存占用，并完整保留 1:1 网格编辑器、配置方案管理与音频频谱功能（仓库同时保留 Python/PyQt6 参考实现与自动化校验套件）。

- **透明置顶浮窗（Display Window）**：对 OBS 捕获友好、自动隐藏任务栏图标，支持自由拖拽定位、一键锁定鼠标穿透（Click-Through）与多显示器切换。
- **可视化编辑器（Control Window）**：1:1 网格画布、浮动属性检查器与多配置方案管理，所有修改实时同步到浮窗并自动保存。

### 核心特性

- **实时按键、鼠标与统计组件**：支持键盘按键与鼠标五键（左/右/中/侧键）监听，以及每秒点击（KPS）、总点击数（Total）、当前触发（Active）与独立按压计数。
- **60 FPS 音频 / KPS 频谱可视化**：内置 CAVA / audioMotion 风格频谱引擎，支持 Windows WASAPI Loopback 系统音频与 KPS 脉冲两种数据源，提供经典柱状、丝滑曲线、分段霓虹样式以及峰值浮标、镜像对称与 Monstercat 平滑。
- **键雨特效**：可配置上升速度、渐隐、粗细微调、垂直偏移、独立颜色与图层层级。
- **高效画布编辑**：
  - 网格吸附（1:1 缩放基准）与按键间距微调
  - 框选 / `Ctrl + 点击` 多选，浮动属性面板支持单键与多键批量编辑
  - 右键菜单「格式刷」快速同步样式
  - 快捷键：`Ctrl+Z / Ctrl+Y` 撤销重做、`Ctrl+C / Ctrl+X / Ctrl+V` 复制剪切粘贴、方向键微调、`Del` 删除、`Esc` 取消
- **多配置方案管理**：顶部配置胶囊一键切换、新建、重命名与删除布局方案（保存在 `settings/*.json`）。
- **桌面集成与自动更新**：
  - 系统托盘常驻（点击关闭默认收起至托盘，托盘菜单控制显隐与完全退出）
  - 支持开机自启、指定目标进程关联启动与启动时自动检查 GitHub Release 更新
  - 多语言支持（语言包位于 `assets/locales/*.json`，支持运行期即时切换）
  - 集中式轮转日志（`logs/mercy_kps.log`）与崩溃报告（`crash.txt`）

### 下载与运行

#### 方式一：直接下载安装包或便携版（推荐）

前往 [GitHub Releases](https://github.com/permanentmercy/Mercy_kps/releases) 下载：
- **Windows 安装版**：`MercyKPS_<版本>_windows_x64_setup.exe`（自动创建开始菜单快捷方式与卸载入口）
- **Windows 便携版**：`MercyKPS_<版本>_windows_x64_portable.zip`（解压即用）

#### 方式二：从源码构建原生 C++20 版本

需要 **Windows 10/11**、**CMake 3.20+** 与 **MSVC (Visual Studio 2022+)**。

```powershell
cmake -S native -B native/build -A x64
cmake --build native/build --config Release
ctest --test-dir native/build -C Release --output-on-failure
```

#### 方式三：运行 Python/PyQt6 参考实现

需要 **Windows 10/11** 与 **Python 3.10+**。

```powershell
git clone https://github.com/permanentmercy/Mercy_kps.git
cd Mercy_kps
pip install -r requirements.txt
python main.py
```

### 目录结构

```text
Mercy_kps/
├── native/                      # 纯原生 C++20 发布版（Win32 + GDI+ + WASAPI，< 1 MB 单文件）
│   ├── CMakeLists.txt           # CMake 构建与 CTest 单元测试配置
│   ├── src/                     # 浮窗、Monochrome OLED 编辑器、弹窗、WASAPI FFT、键雨与配置
│   └── tests/                   # 原生 C++20 核心单元测试
├── main.py                      # Python/PyQt6 参考入口、托盘与生命周期管理
├── core/                        # 核心业务层（严禁反向依赖 widgets/windows）
│   ├── audio_capture.py         # WASAPI Loopback 音频采集
│   ├── config_manager.py        # 全局配置与多方案持久化（setting.json / settings/*.json）
│   ├── coordinate_utils.py      # 画布与浮窗坐标换算
│   ├── events.py                # 全局事件总线
│   ├── i18n.py                  # 多语言加载与切换
│   ├── key_listener.py          # 全局键盘监听
│   ├── logger.py                # 轮转日志、异常钩子与 Qt 消息转发
│   ├── paths.py                 # 统一路径解析（兼容源码与 PyInstaller 打包）
│   ├── process_monitor.py       # 关联应用进程监测
│   ├── spectrum_engine.py       # 60 FPS FFT / KPS 频谱计算引擎
│   ├── startup_helper.py        # Windows 开机自启注册表工具
│   ├── theme.py                 # Monochrome OLED 设计令牌与字体/QSS 加载器
│   ├── undo_manager.py          # 撤销 / 重做快照栈
│   ├── updater.py               # GitHub Release 检查、下载与自更新
│   ├── version.py               # 运行期版本单一真源
│   └── window_utils.py          # 多屏边界校正、任务栏最小化与 Win11 DWM 圆角
├── widgets/                     # 可复用控件、无边框弹窗与画布组件
├── windows/                     # 顶层窗口（ControlWindow / DisplayWindow）
├── assets/
│   ├── styles/dark_theme.qss    # 全局统一样式表（令牌驱动）
│   ├── images/*.svg             # 调色板对齐的矢量图标
│   └── locales/*.json           # 语言包文件
├── tests/                       # 核心逻辑与离屏 PyQt6 行为单元测试
├── scripts/                     # 规范门禁（check_standards.py）与发布工具（release.py）
└── docs/                        # 架构、代码规范与发布文档
```

### 开发、校验与文档

提交前可运行全套本地校验门禁：

```powershell
python -m compileall -q main.py core widgets windows scripts tests
ruff check main.py core widgets windows scripts tests
python scripts/check_standards.py --with-ui --audit-errors
python -m unittest discover -s tests -v
python -m unittest discover -s scripts/tests -v
```

详细工程文档：
- 架构约束与模块边界：[docs/architecture.md](docs/architecture.md)
- 代码与样式复用规范：[docs/coding-standards.md](docs/coding-standards.md)
- 规范化发布指南：[docs/release.md](docs/release.md)

### 常见问题

- **部分游戏或管理员窗口内无法监听按键**：请以管理员权限运行 MercyKPS。
- **排查异常或日志**：查看程序目录下的 `logs/mercy_kps.log`（可通过环境变量 `MERCYKPS_LOG_LEVEL=DEBUG` 开启调试日志）或 `crash.txt`。

---

## English

### Overview

**MercyKPS** is a Monochrome OLED dark-themed key press visualizer, key rain overlay, and real-time audio/KPS spectrum widget for Windows. Starting with **v3.0.0**, official Windows releases are built in **pure native C++20 (Win32 + GDI+ + WASAPI)** as a **~0.55 MB** single-file executable (~0.30 MB portable ZIP) with zero external runtime dependencies, full 1:1 visual editor parity, and ultra-low input latency.

- **Display Window**: Transparent always-on-top overlay (OBS-friendly, hidden from the Windows taskbar) with drag positioning and multi-monitor support.
- **Control Window**: Visual 1:1 grid editor with a floating property inspector and multi-profile management; changes sync live and auto-save.

### Key Features

- **Key & Counter Widgets**: Real-time key highlights, KPS, Total Clicks, Active Keys, and per-key press counters.
- **60 FPS Audio / KPS Spectrum Visualizer**: CAVA / audioMotion-inspired spectrum engine supporting Windows WASAPI Loopback audio or KPS impulses, with Classic Bars, Smooth Wave, Segmented LED, Peak Hold caps, Mirror mode, and Monstercat smoothing.
- **Key Rain Effect**: Customizable rise speed, fade-out, thickness, vertical offset, per-key color linking, and layer ordering.
- **Visual Editor Workflow**:
  - Grid snapping, canvas scale base, and key spacing adjustment
  - Marquee drag or `Ctrl + Click` multi-selection with single & batch property editing
  - Right-click Format Painter to copy visual styles across keys
  - Shortcuts: `Ctrl+Z / Ctrl+Y` Undo/Redo, `Ctrl+C / Ctrl+X / Ctrl+V` Copy/Cut/Paste, Arrow keys nudge, `Del` delete, `Esc` cancel
- **Profiles, System Integration & Updates**:
  - Quick profile switching, creation, renaming, and deletion (`settings/*.json`)
  - System tray residence, Start on Boot, Associated App Startup, built-in GitHub Release auto-updater, JSON locales (`assets/locales/*.json`), and rotating file logs (`logs/mercy_kps.log`).

### Installation & Running

#### Option 1: Installer or Portable Release (Recommended)

Download from [GitHub Releases](https://github.com/permanentmercy/Mercy_kps/releases):
- **Windows Installer**: `MercyKPS_<version>_windows_x64_setup.exe`
- **Windows Portable**: `MercyKPS_<version>_windows_x64_portable.zip`

#### Option 2: Run from Source

Requires **Windows 10/11** and **Python 3.10+**.

```powershell
git clone https://github.com/permanentmercy/Mercy_kps.git
cd Mercy_kps
pip install -r requirements.txt
python main.py
```

### Verification & Documentation

```powershell
python -m compileall -q main.py core widgets windows scripts tests
ruff check main.py core widgets windows scripts tests
python scripts/check_standards.py --with-ui --audit-errors
python -m unittest discover -s tests -v
python -m unittest discover -s scripts/tests -v
```

- Architecture & boundaries: [docs/architecture.md](docs/architecture.md)
- Coding & style standards: [docs/coding-standards.md](docs/coding-standards.md)
- Release workflow: [docs/release.md](docs/release.md)

### License

MIT License — see [LICENSE](LICENSE).
