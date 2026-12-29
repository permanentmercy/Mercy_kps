# MercyKPS 诊断、日志与故障排查指南

MercyKPS 内置零依赖的线程安全轮转日志与未捕获异常崩溃记录机制，所有诊断文件均相对于程序所在目录（`get_exe_dir()`）生成，便于便携版与安装版统一排查。

## 1. 运行期日志（`logs/mercy_kps.log`）

- **输出路径**：`<MercyKPS目录>\logs\mercy_kps.log`
- **轮转策略**：单文件达到 **2 MiB** 自动轮转，最多保留 **5 个历史文件**（`mercy_kps.log.1` ~ `mercy_kps.log.5`），避免长期运行占满磁盘。
- **日志格式**：
  ```text
  2026-01-01 12:00:00.123 | INFO     | mercy_kps.main | MercyKPS started
  ```
- **日志级别控制**：可通过环境变量 `MERCYKPS_LOG_LEVEL` 调整输出详略（大小写不敏感）：
  - `DEBUG`：输出详细调试信息（窗口生命周期、钩子状态、配置加载细节）
  - `INFO`（默认）：常规启动、方案切换、频谱采集状态
  - `WARN` / `WARNING`：可恢复异常（如音频设备热插拔重连、配置字段回退）
  - `ERROR`：关键故障（如钩子注册失败、文件写入失败）

  示例（PowerShell 临时开启调试日志）：
  ```powershell
  $env:MERCYKPS_LOG_LEVEL = "DEBUG"
  .\MercyKPS.exe
  ```

## 2. 崩溃转储记录（`crash.txt`）

- `src/main.cpp` 在启动阶段注册了 `SetUnhandledExceptionFilter`。
- 若进程遇到未捕获的 SEH 异常，程序会将异常代码（`ExceptionCode`）、异常地址（`ExceptionAddress`）、时间戳与版本信息写入 `<MercyKPS目录>\crash.txt`。
- 反馈崩溃 Issue 时，请一并附上 `crash.txt` 与最近一份 `logs/mercy_kps.log`。

## 3. 常见问题排查

### 问题 1：全局按键在特定管理员权限游戏中无响应
- **原因**：Windows UIPI 机制限制普通权限进程的低级钩子接收高权限（Administrator）前台窗口的输入消息。
- **解决**：右键 `MercyKPS.exe` 选择「以管理员身份运行」，或保持游戏与 MercyKPS 处于同一权限级别。

### 问题 2：系统音频频谱（WASAPI Loopback）无跳动
- **排查步骤**：
  1. 确认组件 `viz_source` 已设置为「系统音频（`audio`）」而非「KPS 点击（`kps`）」。
  2. 检查系统默认播放设备是否有实际音频输出且未静音。
  3. 开启 `MERCYKPS_LOG_LEVEL=DEBUG` 查看 `logs/mercy_kps.log` 中 `audio_spectrum` 模块的设备初始化或重连日志。

### 问题 3：浮窗无法拖拽或点击无反应
- **原因**：可能开启了「锁定浮窗穿透（Click-Through）」。
- **解决**：在系统托盘右键菜单或编辑器设置中取消勾选「锁定浮窗穿透」。

### 问题 4：配置修改未生效或 JSON 损坏
- **排查步骤**：
  1. 检查 `<MercyKPS目录>\setting.json` 与 `settings/*.json` 权限是否可写（安装版默认安装于 `%LOCALAPPDATA%\Programs\MercyKPS`，标准用户可直接写入）。
  2. 若手动编辑 JSON 引入语法错误，程序会保留原文件不覆盖并回退默认内存配置；修复 JSON 语法后重启即可恢复。
