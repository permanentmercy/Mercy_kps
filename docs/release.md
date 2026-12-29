# MercyKPS 规范化发布指南

本项目使用 `scripts/release.py` 与 `.github/workflows/release.yml` 完成版本准备、校验、打包与 GitHub Release 自动发布。

---

## 一、发布前准备

1. 在 `CHANGELOG.md` 的 `## [Unreleased]` 章节下整理本次面向用户的变更（推荐按 `### 新增`、`### 修复`、`### 优化` 分类）。
2. 确保本地已通过桌面实机验收（按键监听、键雨特效、WASAPI 音频频谱与浮窗拖拽）且工作区干净。
3. 不删除或移动已发布的版本标签；若 GitHub Release CI 某一步失败，直接在 GitHub Actions 中重跑该标签工作流即可。

---

## 二、一键发布命令

### 1. 预演检查（推荐先执行）

不修改任何文件、不创建提交或标签，仅校验版本号、规范门禁与 Release Notes 预览：

```powershell
python scripts/release.py prepare 2.1.0 --dry-run
```

### 2. 正式准备并推送标签触发自动发布

自动执行规范门禁与单元测试 → 同步 `pyproject.toml` 与 `core/version.py` → 将 `CHANGELOG.md` 的 `Unreleased` 切分为 `## [2.1.0] - YYYY-MM-DD` → 提交 `chore(release): release v2.1.0` → 创建附注标签 `v2.1.0` → 推送分支与标签到 `origin`：

```powershell
python scripts/release.py prepare 2.1.0 --push
```

> 如仅需在本地生成提交与标签、稍后手动推送，省略 `--push` 即可；非交互环境可追加 `--yes`。

---

## 三、本地独立子命令

```powershell
# 校验版本一致性并提取对应版本的 Release Notes
python scripts/release.py notes v2.0.0 .local/release-notes.md

# 本地使用 PyInstaller 构建 Windows 便携版 ZIP 与 SHA256SUMS.txt（需先 pip install pyinstaller）
python scripts/release.py package v2.0.0 --out-dir release-packages --clean-out

# 按 SHA256SUMS.txt 逐文件复核产物完整性
python scripts/release.py verify release-packages
```

---

## 四、GitHub Release CI 流程说明

推送 `v*` 标签（或在 Actions 中手动触发 **Release** 工作流）后，`.github/workflows/release.yml` 自动执行：

1. **Build Windows x64 Portable**（`contents: read`）：
   - 运行 `compileall`、`scripts/check_standards.py --with-ui` 与 `unittest` 发布脚本单测。
   - 校验标签与 `pyproject.toml`、`core/version.py` 版本一致并从 `CHANGELOG.md` 提取 Release Notes。
   - 使用 PyInstaller 构建 `MercyKPS.exe`，打包 `MercyKPS_<version>_windows_x64_portable.zip` 与 `SHA256SUMS.txt`，上传至 Actions Artifact（保留 14 天）。
2. **Publish GitHub Release**（`contents: write`）：
   - 下载产物并再次复核 `SHA256SUMS.txt`，自动创建或更新对应标签的 GitHub Release 并附带便携 ZIP 与校验文件。
