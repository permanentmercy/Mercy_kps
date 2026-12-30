# Changelog

本文档记录 MercyKPS 的所有重要变更。版本遵循 [Semantic Versioning](https://semver.org/)，格式遵循 [Keep a Changelog](https://keepachangelog.com/)。

## [Unreleased]

## [3.1.0] - 2026-12-30

![MercyKPS v3.1.0](https://raw.githubusercontent.com/permanentmercy/Mercy_kps/v3.1.0/docs/release-banner.png)

全面移除 Python 遗留代码并升级至纯 C++20 根目录工程，重构 Monochrome OLED 编辑器绘制与弹窗架构，修复音频捕获线程死锁并收紧测试与规范门禁。

### 新增与重构

- **纯 C++20 根目录架构**：彻底移除 Python 源代码与字节码残留，将原生 C++20 工程提升至仓库根目录，启用 MSVC 多线程编译（`/MP`、`/cgthreads8`）与 `CMakePresets.json`。
- **Monochrome OLED 视觉与弹窗体系**：重建 HSV+Alpha 取色器，持久化编辑窗与取色器窗口几何位置，拆分 `dialogs.cpp` 为独立弹窗模块（添加按键、应用设置、配置方案管理），将公共按钮与无边框基类收敛至 `ui_primitives`。
- **国际化与规范门禁**：补齐剩余 UI 文案与托盘提示至 `i18n.cpp`（154 个词条），新增 `docs/testing-standards.md`，强化 `scripts/check_standards.ps1` 对窄/宽中文字符串、注释空 `catch`、核心模块 `.hpp` 隔离与 `< 5 MB` 产物体积的检查。

### 性能优化

- **编辑器零漂移网格与最小脏矩形**：使用不透明 `PixelFormat32bppRGB` 位图按 `(grid_size, editor_key_size, key_spacing, cv_w, cv_h)` 缓存网格并以子区域直拷绘制；移除冗余圆角裁剪路径与属性面板半透明叠加；将拖拽、悬停、框选与属性面板移动收紧为局部脏矩形刷新，并移除拖动期间逐帧 `overlay_.sync_config_in_memory()`。
- **后台内存释放与缓存上限**：编辑器隐藏到托盘（`SW_HIDE`）时释放后备缓冲、网格/棋盘格缓存、字体对象与 `redo_stack_`；`undo_stack_` / `redo_stack_` 切换为 `std::deque`；`FontCache::get` 增加 128 项上限；收紧后备缓冲缩容阈值至 `256px`。
- **覆盖层属性守卫**：`OverlayWindow::set_click_through` 与 `update_window_size` 仅在状态/位置实际变化时调用 `SetWindowLongPtrW` / `SetWindowPos`。

### 修复

- **修复音频捕获死锁**：`AudioCaptureNative::capture_loop` 改为按值接收目标设备名，消除 `stop()` 持锁 `join()` 时与工作线程互等的死锁风险，并在 `MercyKPS_Tests` 中新增 `audio_capture_start_stop` 快速启停回归测试（16/16 通过）。
- **修正更新检查状态顺序**：将 `update_checking.store(false)` 移至 `PostThreadMessageW` 完成之后。

## [3.0.0] - 2026-12-30

![MercyKPS v3.0.0](https://raw.githubusercontent.com/permanentmercy/Mercy_kps/v3.0.0/docs/release-banner.png)

纯原生 C++20 重构版本：零外部依赖、0.55 MB 单文件体积，完整复刻 Monochrome OLED 可视化编辑器与 WASAPI 实时频谱。

### 新增

- **纯原生 C++20 引擎 (`native/`)**：基于 Win32 API、GDI+、WASAPI Loopback 与静态 CRT（`/MT`）重构，单文件可执行程序仅约 **0.55 MB**（便携 ZIP 约 **0.30 MB**），零外部运行时依赖。
- **Monochrome OLED 可视化编辑器与无边框弹窗**：完整复刻 44px 标题栏、左侧设置栏、1:1 网格画布（多选、框选、拖拽、格式刷、撤销/重做、复制/粘贴、方向键微调）与右侧属性检查器，以及添加按键、应用设置（语言/显示器/开机自启）和配置方案管理（切换/新建/导入/导出/删除）弹窗。
- **原生 60 FPS 音频 / KPS 频谱引擎**：内置纯 C++ WASAPI Loopback 系统音频采集、1024 点基 2 FFT、CAVA 自动增益、Monstercat 空间平滑与峰值浮标。
- **原生核心单元测试与 CI 门禁**：新增 `MercyKPS_Tests`（CTest）覆盖配置序列化、布局计算、统计引擎、键雨物理、多语言与轮转日志，并在 GitHub Actions CI/Release 中强制校验 `< 5 MB` 体积预算。

### 优化

- **极致体积压缩**：Windows 发布包体积从 38.1 MB 降至 **< 1 MB**（便携 ZIP 约 0.30 MB，安装包约 1 MB 级），体积缩减超过 **98%**。
- **配置完全兼容**：无缝读取现有 `setting.json` 与 `settings/*.json` 配置方案，支持键盘与鼠标五键、Peak KPS、BPM、上下双向键雨及一键锁定鼠标穿透。

## [2.4.2] - 2026-12-30

![MercyKPS v2.4.2](https://raw.githubusercontent.com/permanentmercy/Mercy_kps/v2.4.2/docs/release-banner.png)

新增纯 Python 零依赖 FFT 与音频环形缓冲实现，发行包彻底移除 NumPy / OpenBLAS（~57 MB 原始体积），进一步大幅压缩便携包与安装包体积。

### 优化

- `core/spectrum_engine.py` 与 `core/audio_capture.py` 新增纯 Python 零依赖 1024 点预计算基-2 FFT 与 `array('f')` 环形缓冲回退实现（~2.2 ms/帧，保持 60 FPS 流畅）。
- 发行打包排除 `numpy` / `scipy_openblas`（原始 ~57 MB）及 `avcodec` / `avformat` / `avutil` / `swscale` / `swresample` 多媒体 DLL，进一步大幅缩减便携 ZIP 与 Windows 安装包体积。

## [2.4.1] - 2026-12-30

![MercyKPS v2.4.1](https://raw.githubusercontent.com/permanentmercy/Mercy_kps/v2.4.1/docs/release-banner.png)

大幅缩减便携版与 Windows 安装包体积（移除未用 pywin32、排除未用模块并精准裁剪 Qt/NumPy 冗余文件）。

### 优化

- 移除 `requirements.txt` 中运行期未使用的 `pywin32` 依赖。
- 优化 PyInstaller 打包参数（`--noupx`、`--optimize 1` 与 50+ 项未用模块排除），并新增构建后精准裁剪（清理 `opengl32sw.dll`、`d3dcompiler_47.dll`、未用 Qt 子模块/插件/多语言翻译与 `numpy` 开发测试文件），显著缩减便携 ZIP 与 Windows 安装版体积。

## [2.4.0] - 2026-12-30

![MercyKPS v2.4.0](https://raw.githubusercontent.com/permanentmercy/Mercy_kps/v2.4.0/docs/release-banner.png)

新增自定义按下背景色、键雨方向切换、峰值 KPS / 实时 BPM 组件以及配置方案导入导出。

### 新增

- 支持为每个按键独立配置按下背景色（`pressed_bg_color`），未配置时自动对纯黑/纯白按键提供高对比度回退。
- 键雨特效支持「向上 / 向下」方向切换，可在侧边栏「键雨效果」卡片一键调整。
- 新增「峰值 KPS（`max_kps`）」与「实时 BPM（`bpm`）」特殊统计组件。
- 配置方案管理新增 JSON「导入配置」与「导出配置」（带格式校验与重名自动编号）。

### 修复

- 收窄 `core/logger.py` 中的异常处理并补齐中英文翻译与单元测试（33 项核心/UI 用例）。

## [2.3.0] - 2026-12-30

![MercyKPS v2.3.0](https://raw.githubusercontent.com/permanentmercy/Mercy_kps/v2.3.0/docs/release-banner.png)

新增浮窗鼠标穿透锁定、鼠标五键监听与 Windows 安装版发布。

### 新增

- 新增浮窗鼠标穿透 / 锁定模式（Click-Through），支持侧边栏与系统托盘一键切换并持久化保存。
- 新增鼠标五键（左键 / 右键 / 中键 / 侧键 1 / 侧键 2）全局监听与快捷添加，无缝复用高亮、计数、KPS 与键雨特效。
- 发布流水线新增 Windows 安装版（Inno Setup `MercyKPS_<版本>_windows_x64_setup.exe`），与便携 ZIP 一起校验 SHA-256 并发布。

### 修复

- 修复 Release 说明正文自动嵌入对应版本头图链接的问题。

## [2.2.0] - 2026-12-30

![MercyKPS v2.2.0](https://raw.githubusercontent.com/permanentmercy/Mercy_kps/v2.2.0/docs/release-banner.png)

新增内置自动更新与外置多语言包，重构设置页卡片排版，全面优化空闲重绘与音频环形缓冲性能。

### 新增

- 内置 GitHub Release 自动更新检查、下载校验与 Windows 便携版自更新弹窗。
- 国际化文案外置为 `assets/locales/*.json` 语言包，支持动态扫描与即时切换。
- 重新设计设置页为 Monochrome OLED 三卡片布局，统一表面层级、紧凑分段切换与底栏排版。
- 更新中英双语 `README.md`，同步最新特性、目录结构与本地校验命令。

### 优化

- 减少空闲态无效重绘，缓存 DSP / 字体缓冲区，并将音频采集改为环形缓冲以降低 CPU 占用。
- 拆分大型控件模块并补齐更多核心与更新器单元测试（28 项核心/UI 用例）。

### 修复

- 加固更新包 SHA-256 校验与安全解压路径检查，防止路径穿越与损坏包覆盖。
- 审计并补齐异常降级路径的日志记录，消除静默吞错。

## [2.1.1] - 2026-12-29

完善 CI 核心行为测试与规范门禁，修复 Release 产物校验路径并为便携包附带版本说明。

﻿### 新增

- 新增核心逻辑、配置持久化与离屏 PyQt6 行为单元测试套件（13 项用例）。
- 增强规范门禁脚本：支持 AST 模块边界检查、版本同步校验与错误日志审计（--audit-errors）。
- 发布脚本支持 --summary 版本概述、--notes-file 外部说明文件，并将完整版本说明写入附注标签与便携包 RELEASE_NOTES.md。

### 修复

- 修复 GitHub Release 工作流下载产物时的目录层级问题，确保 SHA256SUMS.txt 校验与发布正常通过。
- 修复 ConfigManager.resolve_profile_path 相对路径基准与 Ruff 静态检查问题。

## [2.1.0] - 2026-12-29

### 新增

- 建立集中式轮转日志系统（`logs/mercy_kps.log`，2 MiB × 5 轮转、支持 `MERCYKPS_LOG_LEVEL` 分级、全局/子线程异常钩子与 Qt 消息转发）。
- 建立统一的代码规范文档、自动化样式与日志门禁脚本（`scripts/check_standards.py`）与规范化发布流水线（`scripts/release.py` + GitHub Release 自动打包）。

### 修复

- 统一弹窗与面板关闭键样式（复用 `close.svg` 与标准悬停反馈），清理界面文案中的括号补充说明。

## [2.0.0] - 2026-12-29

Monochrome OLED 深色设计系统与 CAVA 实时频谱可视化重构版本，支持 Windows x64 桌面浮窗与可视化编辑器。

### 新增

- 全新 Monochrome OLED 深色主题令牌系统（`core/theme.py` + `assets/styles/dark_theme.qss`）与原生 Win11 DWM 圆角渲染。
- CAVA / audioMotion 风格 60 FPS 音频与 KPS 频谱可视化（支持柱状、曲线、LED 与峰值浮标）。
- 浮动属性检查器支持单键与多键批量编辑、格式刷、撤销/重做及方向键微调。

### 修复

- 修复 `QGroupBox` 后代选择器优先级覆盖子控件背景的问题。
- 抽取 `FramelessDialog` 与 `ui_kit` 公共组件，消除弹窗与滑块行重复样式。
