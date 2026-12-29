# MercyKPS PR 审查清单

本清单用于规范 C++20 桌面端核心与 UI 模块的代码审查，确保每次合入都满足零依赖、低延迟、资源安全与可维护性要求。

## 1. 架构边界与单一真源

- **零外部依赖**：仓库严禁重新引入 `.py` 文件、第三方 DLL 或外部运行时；发布版 `MercyKPS.exe` 体积必须 `< 5 MB`。
- **单向依赖**：核心模块（`app_config`、`audio_spectrum`、`i18n`、`input_hook`、`logger`、`rain_engine`、`stats_engine`）严禁 `#include` 窗口层头文件（`editor_window.hpp`、`overlay_window.hpp`、`dialogs.hpp`、`tray_menu.hpp`）。
- **视觉令牌单一真源**：所有 Monochrome OLED 色值、圆角半径、字体与 DWM 样式统一复用 `src/theme.hpp`，禁止在业务窗口中散落硬编码色值。
- **文案单一真源**：所有界面文案集中维护在 `src/i18n.cpp` 的 `kDict` 中，保证中英文双语完整且严禁使用括号补充说明。

## 2. 零静默异常与日志安全

- **禁止静默 `catch`**：严禁出现空的 `catch (...) {}` 或 `catch (const std::exception&) {}`，所有捕获分支必须记录诊断日志或做显式降级处理。
- **统一日志出口**：`src/` 运行期模块严禁调用 `std::cout`、`std::cerr`、`printf` 或 `fprintf(stdout/stderr, ...)`，统一通过 `src/logger.hpp` 输出。
- **配置容错安全**：配置文件解析失败时不得覆盖或清空用户现有 `setting.json` 或 `settings/*.json`。
- **路径安全**：严禁硬编码绝对盘符路径（如 `C:\...`），所有运行期路径经 `get_exe_dir()` 解析。

## 3. Win32 / GDI+ / COM 资源生命周期

- **句柄成对释放**：所有 `HDC`、`HBITMAP`、`HFONT`、`HBRUSH`、`HPEN`、`HICON`、`HRGN`、`HWND`、`HANDLE` 必须在作用域结束、窗口 `destroy()` 或析构函数中成对释放，并先选回旧 GDI 对象再 `DeleteObject`。
- **钩子与定时器清理**：`WH_KEYBOARD_LL` / `WH_MOUSE_LL` 钩子与 `SetTimer` 必须在退出或关闭时 `UnhookWindowsHookEx` / `KillTimer`。
- **COM 与 WASAPI 线程规范**：工作线程中 `CoInitializeEx` 与 `CoUninitialize` 必须配对；`IAudioClient` / `IAudioCaptureClient` / `IMMDevice` 等 COM 接口必须及时 `Release()`；线程析构前必须 `stop()` 并 `join()`。
- **DIB / 后备缓冲重建**：窗口尺寸变化时释放旧 DIB Section，避免 GDI 对象数随缩放持续增长。

## 4. 性能与热路径红线

- **输入钩子亚毫秒返回**：`WH_KEYBOARD_LL` / `WH_MOUSE_LL` 回调仅做轻量键码映射与消息投递，严禁磁盘 I/O、复杂加锁或耗时渲染。
- **60 FPS 零抖动渲染**：浮窗渲染复用缓存 DIB 后备缓冲与字体对象，避免在每帧 `WM_TIMER` 中重复创建销毁字体或全量内存分配。
- **空闲休眠**：无活跃键雨、无频谱组件且无按键状态变化时主动停止高频定时器，保持空闲 CPU 接近 0%。
- **数值稳定性**：频谱 FFT 与键雨物理计算必须防范 `NaN` / `Inf` 污染与负速度参数，避免渲染异常或内存膨胀。

## 5. 自动化验证与桌面人工验收

- **提交前门禁必过**：
  ```powershell
  pwsh -File scripts/check_standards.ps1
  cmake -S . -B build -A x64
  cmake --build build --config Release
  ctest --test-dir build -C Release --output-on-failure
  ```
- **核心回归测试**：凡修复解析、统计、键雨、频谱或国际化缺陷，必须在 `tests/test_native_core.cpp` 补充对应回归用例。
- **桌面人工验收**：涉及 UI/渲染/钩子/托盘改动时，须实际启动 `MercyKPS.exe` 验证：浮窗透明置顶与穿透锁定、键雨上下方向、音频/KPS 频谱、中英文切换、方案切换与正常退出无残留进程。

## 6. Git 卫生

- 严禁提交运行期产物与本地文件：`setting.json`、`settings/`、`logs/`、`crash.txt`、`build/`、`dist/`、`release-packages/`、`public/`、`AGENTS.md`。
- 提交信息遵循 Conventional Commits（如 `feat:`、`fix:`、`refactor:`、`docs:`、`chore:`）。
