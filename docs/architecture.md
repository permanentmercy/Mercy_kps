# MercyKPS 架构设计说明

## 模块分层

MercyKPS 为纯原生 C++20（Win32 + GDI+ + WASAPI）桌面应用，所有源码位于 `src/`，分为两层并严格遵守单向依赖规则：

1. **核心业务层（严禁反向依赖窗口层）**：
   - `app_config.hpp/.cpp`：零依赖 JSON 解析/序列化、多配置方案持久化与网格布局坐标换算。
   - `audio_spectrum.hpp/.cpp`：WASAPI Loopback 系统音频采集与 1024 点基 2 FFT / CAVA / Monstercat 频谱引擎。
   - `input_hook.hpp/.cpp`：`WH_KEYBOARD_LL` 与 `WH_MOUSE_LL` 全局低级输入钩子及修饰键别名匹配。
   - `stats_engine.hpp/.cpp`：滑动窗口 KPS、Peak KPS 与 BPM 统计引擎。
   - `rain_engine.hpp/.cpp`：60 FPS 上下双向键雨物理引擎。
   - `i18n.hpp/.cpp`：中英文词典与 UTF-8/UTF-16 转换。
   - `logger.hpp/.cpp`：线程安全轮转文件日志（`logs/mercy_kps.log`，2 MiB × 5）。
   - `theme.hpp`：Monochrome OLED 设计令牌单一真源与 Win11 DWM 圆角工具。

2. **窗口与交互层（单向依赖核心层）**：
   - `overlay_window.hpp/.cpp`：`UpdateLayeredWindow` 透明置顶浮窗、键雨与频谱渲染、拖拽定位与点击穿透锁定。
   - `editor_window.hpp/.cpp`：Monochrome OLED 无边框可视化编辑器（标题栏、左侧边栏、1:1 网格画布、右侧属性检查器）。
   - `dialogs.hpp/.cpp`：无边框深色弹窗（添加按键、应用设置、配置方案管理）。
   - `tray_menu.hpp/.cpp`：系统托盘图标与右键菜单。
   - `main.cpp`：应用入口、Per-Monitor V2 DPI 感知、单实例互斥量与未捕获异常崩溃记录。

## 门禁约束

`scripts/check_standards.ps1` 会自动阻止核心层 `#include` 任何窗口层头文件，并禁止仓库内混入任何 Python 文件。
