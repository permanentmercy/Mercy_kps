# MercyKPS 架构约束与模块边界

本文记录 MercyKPS 当前有效的架构边界、设计约束与核心职责划分；运行命令与验证门禁见 [代码与样式规范](coding-standards.md)。

## 一、产品与平台范围

- **定位**：面向 Windows 桌面的 Monochrome OLED 风格按键统计（KPS / Total / Active）、键雨特效与音频/KPS 实时频谱可视化浮窗及可视化编辑器。
- **技术栈**：Python 3.10+、PyQt6、pynput、pywin32、NumPy、PyAudioWPatch。
- **性能优先级**：低延迟按键响应与浮窗渲染稳定性 > 音频频谱流畅度（60 FPS） > 编辑器交互体验 > 视觉装饰。

## 二、分层结构与单向依赖

```text
main.py
 ├── windows/          顶层窗口编排（ControlWindow、DisplayWindow）
 │    ├── widgets/     可复用 UI 控件、无边框弹窗、画布与自定义绘图
 │    └── core/        配置、主题令牌、事件总线、坐标换算、音频/频谱引擎、系统工具
 └── assets/           全局 QSS 样式表与 SVG 图标资产
```

- `core/` 保持独立，不反向导入 `widgets/` 或 `windows/`。
- `windows/display_window.py`（透明置顶浮窗，OBS 可捕获、任务栏隐藏）与 `windows/control_window.py`（可视化编辑器）通过 `core/events.py` 与 `core/config_manager.py` 解耦同步。

## 三、核心子系统约定

1. **主题与样式系统（`core/theme.py` + `assets/styles/dark_theme.qss`）**：
   - 运行时一次性加载 `dark_theme.qss` 并注入 `Theme.TOKENS`，通过 `QApplication.setStyleSheet` 全局生效。
   - 窗口采用原生 Win11 DWM 圆角（`enable_win32_dwm_rounded_corners`）而非 `WA_TranslucentBackground`，以保留完整的 ClearType RGB 次像素字体渲染。
   - 自定义 `QPainter` 控件与所有无边框弹窗分别复用 `Theme`、`widgets/ui_kit.py` 与 `widgets/frameless_dialog.py`。
2. **配置与多方案管理（`core/config_manager.py`）**：
   - 全局配置存放在 `setting.json`，按键布局方案存放在 `settings/*.json`；通过相对路径关联，不绑定绝对路径。
3. **坐标与网格系统（`core/coordinate_utils.py`）**：
   - 编辑器画布采用固定 1:1 网格单元缩放，窗口放大仅展示更多网格单元而非压缩按键；浮窗与画布的矩形计算统一由 `key_display_rect` / `key_canvas_rect` 提供。
4. **音频采集与频谱引擎（`core/audio_capture.py` + `core/spectrum_engine.py`）**：
   - WASAPI Loopback 采集运行在独立线程，60 FPS 渲染从最新 PCM 帧经 `SpectrumEngine` 计算柱状/曲线/LED 及峰值浮标；退出应用时统一释放音频流与 PortAudio 实例。
5. **关联启动与托盘（`core/process_monitor.py` + `main.py`）**：
   - 支持开机自启与目标进程关联启停，主窗口关闭默认收起至系统托盘，仅托盘“退出”触发完全销毁。
