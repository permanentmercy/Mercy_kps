# MercyKPS 性能设计与热路径规范

MercyKPS 面向高刷新率音游与实时直播场景设计，核心目标是 **亚毫秒输入响应**、**稳定 60 FPS 渲染** 与 **极低空闲资源占用**。

## 1. 60 FPS 渲染预算（16.6 ms / 帧）

- 浮窗（`OverlayWindow`）基于 Win32 `UpdateLayeredWindow` 执行逐像素 Alpha 合成，对 OBS 窗口捕获友好且避免闪烁。
- 每帧渲染预算严格控制在 **< 4 ms**（占 16.6 ms 预算不到 25%），为游戏与录屏软件留出充足 CPU/GPU 余量。
- 浮窗与编辑器均使用 **缓存 32-bit ARGB DIB Section 后备缓冲**（仅在窗口尺寸变化时重建）与 **缓存 GDI+ 字体 / 画刷**，消除每帧重复 `CreateDIBSection` 与字体构建开销。

## 2. 空闲定时器休眠策略

- 仅当存在以下活跃动画源时维持 60 FPS（~16 ms）渲染定时器：
  - 键雨池中仍有活跃 `RainBar`；
  - 当前布局启用了频谱可视化组件（`visualizer`）；
  - 统计组件（KPS / BPM）处于非零活跃窗口。
- 当所有动画归零且无新输入事件时，主动停用高频定时器进入事件驱动休眠，空闲 CPU 占用保持接近 **0%**。

## 3. 亚毫秒全局输入钩子

- `InputHook` 使用 `WH_KEYBOARD_LL` 与 `WH_MOUSE_LL` 捕获全局键鼠事件。
- 钩子回调严格保持 **O(1) 轻量执行**：
  - 仅执行虚拟键码映射与最小必要状态更新；
  - 严禁在回调内执行文件读写、JSON 序列化、GDI+ 绘制或阻塞等待；
  - 立即调用 `CallNextHookEx`，避免触发 Windows 低级钩子超时（`LowLevelHooksTimeout`）导致钩子被系统静默摘除。

## 4. 键雨与频谱零分配热路径

- **键雨引擎（`RainEngine`）**：
  - `tick()` 采用 **原地压缩（in-place compaction）** 剔除已消失的 `RainBar`，避免每帧重新分配临时 `std::vector`；
  - 所有速度参数（`grow_speed`、`speed_up`、`fade_speed`）做非负钳制，防止异常配置导致柱体无限驻留。
- **频谱引擎（`SpectrumEngineNative`）**：
  - 构造期预计算 1024 点 Hann 窗、位反转表与基 2 Cooley-Tukey 旋转因子；
  - 复用类成员工作缓冲区（`fft_re_`、`fft_im_`、`mag_`），渲染热路径零堆分配；
  - 采样值入口过滤 `NaN` / `Inf`，并将频谱柱数量上限钳制在 `<= 256`；
  - WASAPI Loopback 采集运行在独立低优先级线程，通过固定 1024 采样环形缓冲（`kRingSize`）与 UI 线程解耦，音频静音超过 150 ms 自动平滑衰减。

## 5. 产物体积与启动预算

- 发布版启用 MSVC `/O2 /Os /GL /Gy /Gw` 与链接期 `/LTCG /OPT:REF /OPT:ICF`，静态链接 CRT（`MultiThreaded`）。
- CI 门禁强制校验 `MercyKPS.exe` 体积 **< 5 MB**（当前实际约 0.55 MB），冷启动至浮窗可见 **< 100 ms**。
