## 变更摘要

<!-- 简述本次 PR 解决的问题、改动范围及设计取舍 -->

## 关联 Issue

Closes #

## 自检清单（提交前必勾）

- [ ] **规范门禁通过**：已运行 `pwsh -File scripts/check_standards.ps1`（零 Python 文件、零静默 catch、i18n 中英文键完整无括号、核心模块零 UI 反向依赖）
- [ ] **构建与单测通过**：`Release` 与 `Debug` 均零警告编译，`ctest --test-dir build -C Release --output-on-failure` 全量通过
- [ ] **单文件体积红线**：`build/Release/MercyKPS.exe` 体积 `< 5 MB`
- [ ] **单一真源**：所有色值、字体、圆角复用 `src/theme.hpp`，文案定义于 `src/i18n.cpp`
- [ ] **资源生命周期**：新增 Win32 句柄、GDI/GDI+ 对象、COM 接口、定时器与钩子均在 `destroy()` / 析构函数中成对释放
- [ ] **性能与热路径**：渲染、键雨、频谱与全局输入钩子热路径无多余堆分配、无阻塞 I/O
- [ ] **Git 卫生**：未提交 `setting.json`、`settings/`、`logs/`、`crash.txt`、`build/`、`public/` 等本地文件

详细审查标准见 [docs/pr-review-checklist.md](../docs/pr-review-checklist.md)。
