# Changelog

本文档记录 MercyKPS 的所有重要变更。版本遵循 [Semantic Versioning](https://semver.org/)，格式遵循 [Keep a Changelog](https://keepachangelog.com/)。

## [Unreleased]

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
