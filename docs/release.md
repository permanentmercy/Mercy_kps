# MercyKPS 规范化发布指南

本项目使用纯 PowerShell 脚本 [scripts/release.ps1](../scripts/release.ps1) 与 GitHub Actions [release.yml](../.github/workflows/release.yml) 完成全自动编译、测试、打包与发布。

## 发布流程

1. 在 `CHANGELOG.md` 的 `## [Unreleased]` 下记录本次变更（或准备临时发布说明文件）。
2. 执行发布准备命令（自动校验门禁、同步 `CMakeLists.txt` 版本号、生成动态版本 Banner、提交并打 Tag、推送触发自动构建）：

```powershell
pwsh -File scripts/release.ps1 prepare 3.1.0 -Summary "版本概述" -Yes -Push
```

3. 推送 `v*` 标签后，GitHub Actions 自动执行：
   - 运行 `scripts/check_standards.ps1` 规范门禁；
   - 使用 MSVC + CMake 编译 `Release` 版本 `MercyKPS.exe` 并运行 `CTest` 单元测试；
   - 校验单文件体积 `< 5 MB`；
   - 打包 `MercyKPS_<版本>_windows_x64_portable.zip` 与 Inno Setup `MercyKPS_<版本>_windows_x64_setup.exe`；
   - 生成并校验 `SHA256SUMS.txt`，自动发布至 GitHub Releases。
