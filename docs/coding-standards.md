# MercyKPS C++20 代码与样式规范

## 1. 纯 C++20 与零外部依赖

- 仓库仅包含原生 C++20 源码（`CMakeLists.txt`、`src/`、`tests/`）与 Windows PowerShell 工程脚本（`scripts/*.ps1`、`scripts/installer.iss`）。
- 严禁引入 Python 脚本或外部运行时依赖；发布版采用 MSVC `/MT` 静态链接 CRT，单文件 `MercyKPS.exe` 体积必须严格控制在 **< 5 MB**。

## 2. Monochrome OLED 视觉与文案规范

- 所有界面色值与圆角、字体配置统一定义在 `src/theme.hpp` 中，UI 模块必须复用其中令牌。
- UI 界面文案定义在 `src/i18n.cpp` 中，**严禁在文案中使用括号补充说明**（如 `（即时生效）`、`(Bars)`）。
- 所有无边框弹窗与主窗口统一使用深色表面层次与 Win11 DWM 圆角（`enable_dwm_rounded_corners`）。

## 3. 工程质量红线

- 严禁在源码中硬编码绝对盘符路径（如 `C:\...`、`D:\...`），所有运行期路径经 `get_exe_dir()` 解析。
- `src/` 运行期模块严禁使用 `std::cout` / `std::cerr` / `printf`，统一通过 `src/logger.hpp` 记录日志。
- 核心业务模块严禁反向 `#include` 窗口层头文件（`editor_window.hpp`、`overlay_window.hpp`、`dialogs.hpp`、`tray_menu.hpp`）。
- 所有 Win32 句柄、GDI 对象（`HFONT`、`HBRUSH`、`HBITMAP`、`HDC`）、定时器与全局钩子必须在析构函数或 `destroy()` 中完整释放。

## 4. 提交前必跑门禁

```powershell
pwsh -File scripts/check_standards.ps1
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## 5. 延伸工程文档

- PR 审查清单：[docs/pr-review-checklist.md](pr-review-checklist.md)
- 性能与热路径设计：[docs/performance.md](performance.md)
- 诊断日志与故障排查：[docs/diagnostics.md](diagnostics.md)
- 架构与模块边界：[docs/architecture.md](architecture.md)
- 规范化发布流程：[docs/release.md](release.md)
