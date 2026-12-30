#include "i18n.hpp"

#include <windows.h>

#include <string_view>
#include <unordered_map>

namespace mercy {

std::string I18n::lang_ = "zh_CN";

void I18n::set_language(const std::string& lang) {
    lang_ = (lang == "en_US") ? "en_US" : "zh_CN";
}

const std::string& I18n::language() { return lang_; }

bool I18n::is_zh() { return lang_ != "en_US"; }

std::wstring I18n::utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

std::string I18n::wide_to_utf8(const std::wstring& w) {
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), len, nullptr, nullptr);
    return out;
}

const std::wstring& I18n::w(const char* key) {
    static const std::wstring kEmpty;
    if (!key) return kEmpty;
    static const std::unordered_map<std::string_view, std::pair<std::wstring, std::wstring>> kDict = {
        {"settings", {L"设置", L"Settings"}},
        {"enable_listener", {L"启用按键监听", L"Enable Listener"}},
        {"enable_rain", {L"启用键雨", L"Enable Key Rain"}},
        {"rain_speed", {L"键雨速度", L"Rain Speed"}},
        {"rain_fade", {L"上升时渐隐", L"Fade Out"}},
        {"rain_direction", {L"键雨方向", L"Rain Direction"}},
        {"rain_up", {L"向上", L"Upward"}},
        {"rain_down", {L"向下", L"Downward"}},
        {"show_grid", {L"在编辑器显示网格", L"Show Grid"}},
        {"lock_overlay", {L"锁定浮窗穿透", L"Lock Click-Through"}},
        {"grid_size", {L"网格吸附密度", L"Grid Density"}},
        {"key_spacing", {L"按键间距微调", L"Key Spacing"}},
        {"add_key", {L"＋  添加按键", L"＋  Add Key"}},
        {"profiles", {L"配置文件管理", L"Profiles"}},
        {"overlay_on", {L"浮窗已显示", L"Overlay On"}},
        {"overlay_off", {L"浮窗已隐藏", L"Overlay Off"}},
        {"edit_hint", {L"双击按键编辑属性 · 拖拽移动 · 右键格式刷 · Ctrl+Z 撤销",
                       L"Double-click edit · Drag move · Right-click painter · Ctrl+Z undo"}},
        {"prop_title", {L"属性编辑", L"Inspector"}},
        {"key_code", {L"触发键码", L"Key Code"}},
        {"nickname", {L"显示名称", L"Label"}},
        {"bg_color", {L"背景颜色", L"Background"}},
        {"pressed_color", {L"按下颜色", L"Pressed"}},
        {"border_color", {L"边框颜色", L"Border"}},
        {"text_color", {L"文字颜色", L"Text"}},
        {"rain_color", {L"键雨颜色", L"Rain"}},
        {"width", {L"显示宽度", L"Width"}},
        {"height", {L"显示高度", L"Height"}},
        {"border_width", {L"边框粗细", L"Border Width"}},
        {"corner_radius", {L"圆角大小", L"Corner Radius"}},
        {"font_size", {L"文字大小", L"Font Size"}},
        {"show_counter", {L"显示按压次数", L"Show Counter"}},
        {"reset_counter", {L"计数清零", L"Reset Counter"}},
        {"delete_key", {L"删除按键", L"Delete Key"}},
        {"add_key_prompt", {L"请按下您想要添加的按键", L"Press any key to add"}},
        {"add_key_esc", {L"按 Esc 取消", L"Press Esc to cancel"}},
        {"add_special", {L"或选择添加特殊功能组件", L"Or add a special widget"}},
        {"add_mouse", {L"或选择添加鼠标按键", L"Or add a mouse button"}},
        {"kps", {L"每秒点击", L"KPS"}},
        {"total", {L"总点击数", L"Total Clicks"}},
        {"active", {L"当前触发", L"Active Keys"}},
        {"visualizer", {L"频谱可视化", L"Audio Visualizer"}},
        {"max_kps", {L"峰值 KPS", L"Peak KPS"}},
        {"bpm", {L"实时 BPM", L"Live BPM"}},
        {"mouse_left", {L"左键", L"LMB"}},
        {"mouse_right", {L"右键", L"RMB"}},
        {"mouse_middle", {L"中键", L"MMB"}},
        {"mouse_x1", {L"侧键 1", L"MB4"}},
        {"mouse_x2", {L"侧键 2", L"MB5"}},
        {"general_settings", {L"常规设置", L"General"}},
        {"language", {L"语言 / Language", L"Language"}},
        {"autostart", {L"开机自启", L"Start on Boot"}},
        {"close", {L"关闭", L"Close"}},
        {"apply", {L"应用", L"Apply"}},
        {"create_new", {L"新建模板", L"New Profile"}},
        {"import_profile", {L"导入配置", L"Import"}},
        {"export_profile", {L"导出配置", L"Export"}},
        {"delete", {L"删除", L"Delete"}},
        {"edit_key", {L"编辑此按键", L"Edit Key"}},
        {"format_painter", {L"格式刷", L"Format Painter"}},
        {"viz_source", {L"频谱音源", L"Viz Source"}},
        {"viz_audio", {L"系统音频", L"System Audio"}},
        {"viz_kps", {L"KPS 点击", L"KPS Clicks"}},
        {"viz_style", {L"频谱样式", L"Viz Style"}},
        {"viz_bars", {L"经典柱状", L"Classic Bars"}},
        {"viz_wave", {L"丝滑曲线", L"Smooth Wave"}},
        {"viz_led", {L"分段霓虹", L"Segmented LED"}},
        {"viz_mirror", {L"镜像对称", L"Mirror"}},
        {"select_color", {L"选择颜色", L"Select Color"}},
        {"old_color", {L"旧", L"Old"}},
        {"new_color", {L"新", L"New"}},
        {"confirm", {L"确定", L"OK"}},
        {"cancel", {L"取消", L"Cancel"}},
        {"editor_key_size", {L"画布缩放基准", L"Canvas Scale"}},
        {"bind_key", {L"绑定", L"Bind"}},
        {"bind_listening", {L"请按键...", L"Press key..."}},
        {"group_basic", {L"基本信息", L"Basic"}},
        {"group_colors", {L"颜色", L"Colors"}},
        {"group_shape", {L"尺寸与圆角", L"Size & Shape"}},
        {"group_text_counter", {L"文字与计数", L"Text & Counter"}},
        {"group_rain_effect", {L"键雨效果", L"Key Rain"}},
        {"group_layers", {L"图层层级", L"Layers"}},
        {"group_visualizer", {L"可视化均衡器", L"Visualizer"}},
        {"font_bold", {L"粗体文字", L"Bold Font"}},
        {"text_offset_y", {L"文字偏移 Y", L"Text Offset Y"}},
        {"press_scale", {L"按压缩放", L"Press Scale"}},
        {"simulate_press", {L"数值变化模拟按压", L"Simulate Press"}},
        {"counter_size", {L"计数字号", L"Counter Size"}},
        {"counter_offset_x", {L"计数偏移 X", L"Counter Offset X"}},
        {"counter_offset_y", {L"计数偏移 Y", L"Counter Offset Y"}},
        {"counter_autofit", {L"计数自动缩放", L"Auto-fit Counter"}},
        {"rain_thickness", {L"键雨粗细微调", L"Rain Thickness"}},
        {"rain_offset_y", {L"键雨垂直偏移", L"Rain Offset Y"}},
        {"key_layer", {L"按键图层", L"Key Layer"}},
        {"rain_layer", {L"键雨图层", L"Rain Layer"}},
        {"viz_device", {L"音频设备", L"Audio Device"}},
        {"viz_default_device", {L"默认输出设备", L"Default Output"}},
        {"viz_color_start", {L"低频起始色", L"Start Color"}},
        {"viz_color_end", {L"高频结束色", L"End Color"}},
        {"viz_bar_count", {L"频谱柱数", L"Bar Count"}},
        {"viz_max_height", {L"最大高度", L"Max Height"}},
        {"viz_bar_gap", {L"柱体间距", L"Bar Gap"}},
        {"viz_smoothing", {L"平滑度", L"Smoothing"}},
        {"viz_show_peaks", {L"显示峰值浮标", L"Show Peaks"}},
        {"viz_monstercat", {L"Monstercat 平滑", L"Monstercat Smooth"}},
        {"viz_show_name", {L"显示组件名称", L"Show Name"}},
        {"editing_key", {L"正在编辑", L"Editing"}},
        {"batch_editing", {L"批量编辑", L"Batch Edit"}},
        {"rename", {L"重命名", L"Rename"}},
        {"rename_profile", {L"重命名配置方案", L"Rename Profile"}},
        {"confirm_delete_title", {L"确认删除", L"Confirm Delete"}},
        {"confirm_delete_msg", {L"确定要删除该配置方案吗？此操作无法撤销。", L"Delete this profile? This action cannot be undone."}},
        {"cannot_delete_last", {L"至少保留一个配置方案", L"At least one profile must remain"}},
        {"import_success", {L"配置导入成功", L"Profile imported"}},
        {"import_invalid", {L"配置文件格式无效", L"Invalid profile JSON"}},
        {"export_success", {L"配置导出成功", L"Profile exported"}},
        {"toast_undo", {L"已撤销", L"Undone"}},
        {"toast_redo", {L"已重做", L"Redone"}},
        {"toast_reset_counter", {L"计数已清零", L"Counters reset"}},
        {"associated_startup", {L"关联启动", L"Associated Startup"}},
        {"enable_associated", {L"启用关联应用自动显隐", L"Auto-show with linked apps"}},
        {"add_app", {L"添加程序", L"Add App"}},
        {"remove_app", {L"移除选中", L"Remove"}},
        {"no_linked_apps", {L"尚未添加关联程序", L"No linked apps yet"}},
        {"software_updates", {L"软件更新", L"Software Updates"}},
        {"check_updates_startup", {L"启动时自动检查更新", L"Check updates on startup"}},
        {"check_updates_now", {L"检查更新", L"Check Now"}},
        {"update_checking", {L"正在检查更新...", L"Checking for updates..."}},
        {"update_latest", {L"当前已是最新版本", L"You are up to date"}},
        {"update_failed", {L"检查更新失败", L"Update check failed"}},
        {"update_available_title", {L"发现新版本", L"Update Available"}},
        {"update_now", {L"立即更新", L"Update Now"}},
        {"update_later", {L"稍后提醒", L"Later"}},
        {"update_skip", {L"跳过此版本", L"Skip Version"}},
        {"update_open_page", {L"打开发布页", L"Release Page"}},
        {"update_downloading", {L"正在下载更新...", L"Downloading update..."}},
        {"update_verifying", {L"正在校验 SHA-256...", L"Verifying SHA-256..."}},
        {"update_installing", {L"正在安装并重启...", L"Installing and restarting..."}},
        {"tray_check_update", {L"检查更新", L"Check for Updates"}},
        {"overlay_monitor", {L"浮窗显示屏幕", L"Overlay Monitor"}},
        {"monitor_prefix", {L"屏幕 ", L"Monitor "}},
        {"lang_zh_cn", {L"简体中文", L"简体中文"}},
        {"format_painter_hint", {L"格式刷已激活 · 点击或框选目标按键 · 右键或 Esc 退出",
                                 L"Format Painter Active · Click or marquee keys · Right-click or Esc to exit"}},
        {"tray_open_editor", {L"打开编辑器", L"Open Editor"}},
        {"tray_hide_overlay", {L"隐藏浮窗", L"Hide Overlay"}},
        {"tray_show_overlay", {L"显示浮窗", L"Show Overlay"}},
        {"tray_lock_overlay", {L"锁定浮窗穿透", L"Lock Overlay Click-Through"}},
        {"tray_enable_rain", {L"启用键雨", L"Enable Rain Effect"}},
        {"tray_rain_dir_down", {L"键雨方向：向下", L"Rain Direction: Down"}},
        {"tray_rain_dir_up", {L"键雨方向：向上", L"Rain Direction: Up"}},
        {"tray_reset_counters", {L"计数清零", L"Reset Counters"}},
        {"tray_reload_config", {L"重新加载配置", L"Reload Config"}},
        {"tray_open_config_dir", {L"打开配置目录", L"Open Config Folder"}},
        {"tray_exit", {L"退出", L"Exit"}},
        {"tray_bg_running", {L"MercyKPS 已在后台运行，等待关联程序启动",
                             L"MercyKPS is running in the background"}},
    };
    auto it = kDict.find(std::string_view(key));
    if (it != kDict.end()) {
        return is_zh() ? it->second.first : it->second.second;
    }
    static std::unordered_map<std::string, std::wstring> fallback;
    auto [fit, inserted] = fallback.try_emplace(std::string(key));
    if (inserted) {
        fit->second = utf8_to_wide(fit->first);
    }
    return fit->second;
}

}  // namespace mercy
