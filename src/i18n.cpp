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
