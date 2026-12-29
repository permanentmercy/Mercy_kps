# MercyKPS 代码与样式规范

本规范参考成熟桌面端工程实践制定，适用于 MercyKPS 全仓库代码、样式表、SVG 资产与协作流程。所有提交在合并前均应通过 `python scripts/check_standards.py --with-ui` 检查。

---

## 一、架构与模块边界（红线）

1. **目录职责划分**：
   - `core/`：纯业务逻辑、配置持久化、事件总线、主题令牌、坐标换算、音频采集与频谱算法、系统工具。**严禁**依赖 `widgets/` 或 `windows/`。
   - `widgets/`：可复用 UI 控件、弹窗与画布组件。仅允许依赖 `core/` 及同层公共原语（如 `widgets/ui_kit.py`、`widgets/frameless_dialog.py`）。
   - `windows/`：顶层窗口编排（`ControlWindow`、`DisplayWindow`），负责组装组件并串联业务事件。
   - `assets/`：静态样式表（`assets/styles/dark_theme.qss`）与 SVG 图标（`assets/images/*.svg`）。
   - `scripts/`：开发校验、构建与辅助脚本。
2. **单一真源（Single Source of Truth）**：
   - 颜色、字号、圆角令牌仅定义在 `core/theme.py` 的 `Theme.TOKENS`。
   - 配置读写与默认配置仅经由 `core/config_manager.py`。
   - 坐标映射与画布网格换算仅经由 `core/coordinate_utils.py`。
   - 国际化文案仅经由 `core/i18n.py` 的 `Trans.t(...)`。
3. **禁止硬编码绝对路径**：
   - 代码中严禁出现盘符绝对路径（如 `C:\...`、`D:\...`、`H:\...`）；所有资源与数据路径统一通过 `core/paths.py` 的 `get_resource_path(...)` 与 `get_data_path(...)` 解析。

---

## 二、UI 组件与样式复用规范（红线）

1. **组件优先复用**：
   - 新增或修改界面前，先检查能否复用或抽取共享原语（`widgets/ui_kit.py`、`widgets/frameless_dialog.py`）；共同行为与外观由共享组件维护，场景差异通过少量明确参数表达。
   - 所有无边框弹窗必须继承 `FramelessDialog` 并使用 `add_dialog_header(...)`，禁止重复编写 `FramelessWindowHint` + `dialogBg` + 标题栏关闭按钮样板。
   - 所有滑块行复用 `create_slider_row(...)`，所有透明棋盘格复用 `draw_checkerboard(...)`，所有弹窗/面板关闭按钮复用 `create_close_button(...)`（与 `TitleBar` 的 `#btn_close` 共享 `assets/images/close.svg` 及 `close_hover` / `close_pressed` 样式，禁止用字符 `"×"` 拼装关闭键）。
   - 无边框窗口边缘缩放检测统一复用 `core/window_utils.py` 的 `hit_resize_edges(...)` 与 `cursor_for_resize_edges(...)`。
   - **简洁文案原则**：界面标签、复选框、按钮与下拉选项禁止使用括号补充说明（如 `（即时生效）`、`(Bars)`、`(Peak Hold)`），保持文案简明直白；如需额外说明，应通过 `setToolTip(...)` 呈现。
2. **严禁内联 `setStyleSheet(...)`**：
   - 除 `core/theme.py` 的 `Theme.apply(app)` 外，任何业务代码不得调用 `setStyleSheet(...)`。
   - 样式变体统一通过 `set_style_props(widget, variant=..., role=...)` 绑定语义属性，并在 `assets/styles/dark_theme.qss` 中集中声明。
3. **严禁硬编码主题色、字体与圆角**：
   - `assets/styles/dark_theme.qss` 中禁止出现裸 `#RRGGBB` 十六进制色值，必须使用 `{{token}}` 占位符。
   - `widgets/` 与 `windows/` 的自定义 `QPainter` 绘图禁止硬编码主题 `QColor("#...")` 或重复构造 `QFont("Segoe UI", ...)` / `QFont("Consolas", ...)`；必须复用 `Theme.qcolor(...)`、`Theme.px(...)`、`Theme.ui_font(...)`、`Theme.mono_font(...)`。
   - `assets/images/*.svg` 中的描边与填充色必须取自 `Theme.TOKENS` 调色板（如 `#FAFAFA`、`#D4D4D8`、`#A1A1AA`、`#09090B`）。
4. **QSS 选择器安全约束**：
   - 严禁编写 `QGroupBox QWidget { ... }` 等宽泛后代规则覆盖子类控件背景；仅针对纯容器 `QWidget` 时必须使用精确类选择器 `.QWidget`（如 `QGroupBox .QWidget`）。
   - 可选中/切换类按钮（`:checked`）必须同时定义 `:checked:hover` 与 `:checked:pressed` 状态，保持与 `variant="primary"` 一致的交互反馈。
5. **交互与破坏性操作**：
   - 删除配置等破坏性操作必须提供二次确认弹窗，按钮文案与语义（`variant="danger"`）保持一致。

---

## 三、Python 代码风格与可维护性

1. **格式与静态规则**：
   - 遵循 `.editorconfig`（UTF-8、4 空格缩进、LF 换行、保留文件末尾换行）与 `pyproject.toml` 中的 Ruff 配置（双引号、行宽 110、按标准库 / 第三方 / 本地模块分块排序导入）。
   - 使用 Python 3.10+ 现代类型标注（`list[str]`、`dict[str, Any]`、`X | None`）。
2. **命名约定**：
   - 模块与文件：`snake_case.py`
   - 类名：`PascalCase`
   - 函数、方法、变量：`snake_case`；内部私有成员加单下划线前缀 `_helper`
   - 常量：`UPPER_SNAKE_CASE`
   - Qt 控件成员变量带语义前缀：`btn_`、`lbl_`、`chk_`、`edit_`、`combo_`、`slider_`、`group_`、`list_`
3. **文件体量与拆分**：
   - 单个文件若职责混杂或过于臃肿（如超过 ~600 行且包含多个独立子功能），应按功能拆分为独立小模块并在入口处清晰引用，避免“上帝类”。
4. **生命周期与资源清理**：
   - 凡动态创建的 `QTimer`、全局事件总线 `events.*` 连接、全局 `eventFilter` 或音频流，必须在组件 `cleanup()` / `closeEvent()` / `done()` 中显式停止并断开，防止悬空回调与内存泄漏。
5. **国际化（i18n）**：
   - 所有用户可见文本必须通过 `Trans.t(key, fallback)` 获取，并在控件的 `retranslate_ui()` 中支持运行期语言切换。

---

## 四、错误处理、日志与安全

1. **统一日志与禁止静默吞错**：
   - 运行期模块（`main.py`、`core/`、`widgets/`、`windows/`）严禁使用 `print(...)`，统一通过 `core/logger.py` 的 `get_logger(name)` 输出分级日志（轮转写入 `logs/mercy_kps.log`，支持 `MERCYKPS_LOG_LEVEL` 控制级别）。
   - 仅在 Qt 信号重复断开或可选平台 API（如 DWM 圆角）降级时允许安全忽略异常；文件 IO、配置保存、音频设备初始化等预期可恢复错误必须记录 `warning` / `error` 日志，未捕获主线程与子线程异常由 `install_exception_hooks()` 统一记录并写入 `crash.txt`。
2. **敏感信息保护**：
   - 严禁在日志、崩溃报告或仓库配置中写入用户凭据、Token 或隐私路径。
3. **成熟依赖优先**：
   - 音频采集、窗口句柄、信号处理优先使用 `requirements.txt` 中的成熟库（`PyQt6`、`numpy`、`pyaudiowpatch`、`pywin32`、`pynput`），避免重复造轮子。

---

## 五、测试、CI 门禁与提交规范

1. **行为优先测试（禁止纯样式/像素断言）**：
   - `tests/` 存放核心业务逻辑与离屏 PyQt6 行为测试（`test_core_logic.py`、`test_config_manager.py`、`test_ui_behavior.py`）；`scripts/tests/` 存放发布与日志基础设施测试。
   - 测试聚焦坐标换算、撤销重做、频谱算法、配置持久化和生命周期清理，禁止编写脆弱的像素坐标或样式字符串断言。
2. **提交前必跑检查**：
   ```powershell
   python -m compileall -q main.py core widgets windows scripts tests
   python scripts/check_standards.py --with-ui --audit-errors
   python -m unittest discover -s tests -v
   python -m unittest discover -s scripts/tests -v
   ```
3. **CI 分阶段门禁（`.github/workflows/ci.yml`）**：
   - `lint_and_standards`（Ubuntu 快速检查）：`compileall` → `ruff check` → `check_standards.py --audit-errors`（校验 QSS 令牌/选择器、SVG 调色板、弹窗基类复用、无括号文案、无运行期 `print`、无 `core/` 反向依赖、版本一致与错误日志审计）→ `scripts/tests`。
   - `test_windows_core_and_ui`（Windows）：完整运行 `tests/` 核心与离屏 UI 行为测试 + `check_standards.py --with-ui`。
4. **真机桌面人工验收**：
   - 自动化测试无法替代硬件与系统钩子链路验证：涉及全局按键监听、键雨特效、WASAPI 音频频谱、开机/关联启动或浮窗拖拽的改动，合并前须在 Windows 桌面实际运行 `python main.py` 复核。
5. **Git 与协作文档**：
   - 按改动主题分 commit，仅暂存业务与工程代码，严禁提交 `setting.json`、`settings/`、`public/`、`AGENTS.md`、`logs/`、`release-packages/`、`crash.txt` 等本地文件。
   - 阶段规划与执行结果文档统一记录在 `public/<功能模块>/<版本>/plan.md` 与 `result.md`，并在每次规划与完成后同步更新 `public/plan.md`。
