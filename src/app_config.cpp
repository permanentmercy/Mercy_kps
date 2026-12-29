#include "app_config.hpp"
#include "logger.hpp"

#include <windows.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>
#include <variant>

namespace mercy {
namespace {

// Minimal zero-dependency JSON value & recursive-descent parser for setting.json / settings/*.json
struct JsonVal;
using JsonObj = std::map<std::string, JsonVal>;
using JsonArr = std::vector<JsonVal>;

struct JsonVal {
    std::variant<std::nullptr_t, bool, double, std::string, JsonArr, JsonObj> data = nullptr;

    bool is_obj() const { return std::holds_alternative<JsonObj>(data); }
    bool is_arr() const { return std::holds_alternative<JsonArr>(data); }
    bool is_str() const { return std::holds_alternative<std::string>(data); }
    bool is_num() const { return std::holds_alternative<double>(data); }
    bool is_bool() const { return std::holds_alternative<bool>(data); }

    const JsonObj* as_obj() const { return std::get_if<JsonObj>(&data); }
    const JsonArr* as_arr() const { return std::get_if<JsonArr>(&data); }

    const JsonVal* get(const std::string& key) const {
        if (auto* o = as_obj()) {
            auto it = o->find(key);
            if (it != o->end()) return &it->second;
        }
        return nullptr;
    }

    std::string str(const std::string& fallback = "") const {
        if (auto* s = std::get_if<std::string>(&data)) return *s;
        return fallback;
    }

    int integer(int fallback = 0) const {
        if (auto* d = std::get_if<double>(&data)) {
            if (!std::isfinite(*d)) return fallback;
            const double clamped = std::clamp(
                *d,
                static_cast<double>((std::numeric_limits<int>::min)()),
                static_cast<double>((std::numeric_limits<int>::max)()));
            return static_cast<int>(std::llround(clamped));
        }
        return fallback;
    }

    float flt(float fallback = 0.0f) const {
        if (auto* d = std::get_if<double>(&data)) return static_cast<float>(*d);
        return fallback;
    }

    bool boolean(bool fallback = false) const {
        if (auto* b = std::get_if<bool>(&data)) return *b;
        return fallback;
    }
};

class JsonParser {
public:
    explicit JsonParser(const std::string& src) : src_(src) {}

    bool parse(JsonVal& out) {
        skip_ws();
        // Skip optional UTF-8 BOM
        if (pos_ == 0 && src_.size() >= 3 &&
            static_cast<unsigned char>(src_[0]) == 0xEF &&
            static_cast<unsigned char>(src_[1]) == 0xBB &&
            static_cast<unsigned char>(src_[2]) == 0xBF) {
            pos_ = 3;
            skip_ws();
        }
        return parse_value(out);
    }

private:
    const std::string& src_;
    size_t pos_ = 0;

    void skip_ws() {
        while (pos_ < src_.size()) {
            char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool parse_value(JsonVal& out) {
        skip_ws();
        if (pos_ >= src_.size()) return false;
        char c = src_[pos_];
        if (c == '{') return parse_object(out);
        if (c == '[') return parse_array(out);
        if (c == '"') {
            std::string s;
            if (!parse_string(s)) return false;
            out.data = std::move(s);
            return true;
        }
        if (c == 't' && src_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            out.data = true;
            return true;
        }
        if (c == 'f' && src_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            out.data = false;
            return true;
        }
        if (c == 'n' && src_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
            out.data = nullptr;
            return true;
        }
        return parse_number(out);
    }

    bool parse_object(JsonVal& out) {
        ++pos_;  // '{'
        JsonObj obj;
        skip_ws();
        if (pos_ < src_.size() && src_[pos_] == '}') {
            ++pos_;
            out.data = std::move(obj);
            return true;
        }
        while (pos_ < src_.size()) {
            skip_ws();
            std::string key;
            if (!parse_string(key)) return false;
            skip_ws();
            if (pos_ >= src_.size() || src_[pos_] != ':') return false;
            ++pos_;
            JsonVal val;
            if (!parse_value(val)) return false;
            obj[std::move(key)] = std::move(val);
            skip_ws();
            if (pos_ < src_.size() && src_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < src_.size() && src_[pos_] == '}') {
                ++pos_;
                out.data = std::move(obj);
                return true;
            }
            return false;
        }
        return false;
    }

    bool parse_array(JsonVal& out) {
        ++pos_;  // '['
        JsonArr arr;
        skip_ws();
        if (pos_ < src_.size() && src_[pos_] == ']') {
            ++pos_;
            out.data = std::move(arr);
            return true;
        }
        while (pos_ < src_.size()) {
            JsonVal val;
            if (!parse_value(val)) return false;
            arr.push_back(std::move(val));
            skip_ws();
            if (pos_ < src_.size() && src_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < src_.size() && src_[pos_] == ']') {
                ++pos_;
                out.data = std::move(arr);
                return true;
            }
            return false;
        }
        return false;
    }

    static void append_utf8(std::string& out, uint32_t cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    bool parse_hex4(uint32_t& out) {
        if (pos_ + 4 > src_.size()) return false;
        uint32_t cp = 0;
        for (int i = 0; i < 4; ++i) {
            char h = src_[pos_++];
            cp <<= 4;
            if (h >= '0' && h <= '9') cp |= static_cast<uint32_t>(h - '0');
            else if (h >= 'a' && h <= 'f') cp |= static_cast<uint32_t>(10 + h - 'a');
            else if (h >= 'A' && h <= 'F') cp |= static_cast<uint32_t>(10 + h - 'A');
            else return false;
        }
        out = cp;
        return true;
    }

    bool parse_string(std::string& out) {
        if (pos_ >= src_.size() || src_[pos_] != '"') return false;
        ++pos_;
        out.clear();
        while (pos_ < src_.size()) {
            char c = src_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= src_.size()) return false;
                char esc = src_[pos_++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        uint32_t cp = 0;
                        if (!parse_hex4(cp)) return false;
                        if (cp >= 0xD800u && cp <= 0xDBFFu) {
                            if (pos_ + 2 <= src_.size() && src_[pos_] == '\\' && src_[pos_ + 1] == 'u') {
                                const size_t saved_pos = pos_;
                                pos_ += 2;
                                uint32_t low = 0;
                                if (parse_hex4(low) && low >= 0xDC00u && low <= 0xDFFFu) {
                                    cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
                                } else {
                                    pos_ = saved_pos;
                                    cp = 0xFFFDu;
                                }
                            } else {
                                cp = 0xFFFDu;
                            }
                        } else if (cp >= 0xDC00u && cp <= 0xDFFFu) {
                            cp = 0xFFFDu;
                        }
                        append_utf8(out, cp);
                        break;
                    }
                    default: out.push_back(esc); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool parse_number(JsonVal& out) {
        size_t start = pos_;
        if (pos_ < src_.size() && src_[pos_] == '-') ++pos_;
        bool digits = false;
        while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') {
            ++pos_;
            digits = true;
        }
        if (pos_ < src_.size() && src_[pos_] == '.') {
            ++pos_;
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') {
                ++pos_;
                digits = true;
            }
        }
        if (!digits) return false;
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
            bool exp_digits = false;
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') {
                ++pos_;
                exp_digits = true;
            }
            if (!exp_digits) return false;
        }
        double val = 0.0;
        const char* begin = src_.data() + start;
        const char* end = src_.data() + pos_;
        auto [ptr, ec] = std::from_chars(begin, end, val);
        if (ec != std::errc{} || ptr != end || !std::isfinite(val)) {
            return false;
        }
        out.data = val;
        return true;
    }
};

ColorRGBA parse_rgba(const JsonVal* v, ColorRGBA def) {
    if (!v || !v->is_arr()) return def;
    const auto& arr = *v->as_arr();
    if (arr.size() < 3) return def;
    auto clamp_u8 = [](int x) -> uint8_t {
        return static_cast<uint8_t>(std::clamp(x, 0, 255));
    };
    ColorRGBA c;
    c.r = clamp_u8(arr[0].integer(def.r));
    c.g = clamp_u8(arr[1].integer(def.g));
    c.b = clamp_u8(arr[2].integer(def.b));
    c.a = arr.size() >= 4 ? clamp_u8(arr[3].integer(def.a)) : 255;
    return c;
}

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 4);
    for (char c : s) {
        const unsigned char uc = static_cast<unsigned char>(c);
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (uc < 0x20) {
                    char buf[7];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(uc));
                    out += buf;
                } else {
                    out.push_back(c);
                }
                break;
        }
    }
    return out;
}

float safe_float(float v, float fallback) {
    return std::isfinite(v) ? v : fallback;
}

std::string read_text_file(const std::filesystem::path& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return {};
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

std::vector<KeyItem> build_default_keys() {
    std::vector<KeyItem> keys;
    const char* labels[4] = {"Z", "X", "C", "V"};
    const char* codes[4] = {"z", "x", "c", "v"};
    for (int i = 0; i < 4; ++i) {
        KeyItem k;
        k.id = "key_00" + std::to_string(i + 1);
        k.key_code = codes[i];
        k.display_name = labels[i];
        k.x = i * 2;
        k.y = 6;
        k.show_counter = true;
        keys.push_back(std::move(k));
    }
    KeyItem kps;
    kps.id = "key_005";
    kps.key_type = "kps";
    kps.display_name = "KPS";
    kps.x = 8;
    kps.y = 6;
    keys.push_back(std::move(kps));
    return keys;
}

std::filesystem::path resolve_profile_path(const std::filesystem::path& base_dir, const std::string& rel) {
    std::u8string_view u8v(reinterpret_cast<const char8_t*>(rel.data()), rel.size());
    std::filesystem::path p(u8v);
    if (p.is_absolute()) return p;
    return base_dir / p;
}

}  // namespace

std::filesystem::path get_exe_dir() {
    std::wstring buf(MAX_PATH, L'\0');
    while (true) {
        DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0) return std::filesystem::current_path();
        if (len < buf.size()) {
            buf.resize(len);
            return std::filesystem::path(buf).parent_path();
        }
        if (buf.size() >= 32768) return std::filesystem::current_path();
        buf.resize(buf.size() * 2);
    }
}

AppConfig load_app_config(const std::filesystem::path& base_dir) {
    AppConfig cfg;
    const auto setting_path = base_dir / "setting.json";
    if (std::filesystem::exists(setting_path)) {
        JsonVal root;
        if (JsonParser(read_text_file(setting_path)).parse(root) && root.is_obj()) {
            if (auto* v = root.get("language")) cfg.language = v->str(cfg.language);
            if (auto* v = root.get("enable_listener")) cfg.enable_listener = v->boolean(true);
            if (auto* v = root.get("autostart_enabled")) cfg.autostart_enabled = v->boolean(false);
            if (auto* v = root.get("last_profile")) cfg.last_profile = v->str(cfg.last_profile);

            if (auto* dw = root.get("display_window"); dw && dw->is_obj()) {
                if (auto* v = dw->get("x")) cfg.display.x = v->integer(cfg.display.x);
                if (auto* v = dw->get("y")) cfg.display.y = v->integer(cfg.display.y);
                if (auto* v = dw->get("width")) cfg.display.width = v->integer(cfg.display.width);
                if (auto* v = dw->get("height")) cfg.display.height = v->integer(cfg.display.height);
                if (auto* v = dw->get("grid_visible")) cfg.display.grid_visible = v->boolean(true);
                if (auto* v = dw->get("grid_size")) cfg.display.grid_size = v->integer(cfg.display.grid_size);
                if (auto* v = dw->get("editor_key_size")) cfg.display.editor_key_size = v->integer(cfg.display.editor_key_size);
                if (auto* v = dw->get("key_spacing")) cfg.display.key_spacing = v->integer(cfg.display.key_spacing);
                if (auto* v = dw->get("click_through")) cfg.display.click_through = v->boolean(false);
                cfg.display.background_color = parse_rgba(dw->get("background_color"), cfg.display.background_color);
            }

            if (auto* rain = root.get("rain"); rain && rain->is_obj()) {
                if (auto* v = rain->get("enabled")) cfg.rain.enabled = v->boolean(true);
                if (auto* v = rain->get("direction")) cfg.rain.direction = v->str("up");
                if (auto* v = rain->get("speed_up")) cfg.rain.speed_up = v->flt(6.0f);
                if (auto* v = rain->get("grow_speed")) cfg.rain.grow_speed = v->flt(6.0f);
                if (auto* v = rain->get("fade_speed")) cfg.rain.fade_speed = v->flt(0.018f);
                if (auto* v = rain->get("fade_enabled")) cfg.rain.fade_enabled = v->boolean(true);
                if (auto* v = rain->get("color_link")) cfg.rain.color_link = v->boolean(true);
            }
        } else {
            log_warn("config", "Failed to parse setting.json; using defaults");
        }
    }

    if (cfg.last_profile.empty()) {
        cfg.last_profile = "settings/default.json";
    }
    cfg.display.grid_size = std::max(0, cfg.display.grid_size);
    cfg.rain.speed_up = std::max(0.1f, safe_float(cfg.rain.speed_up, 6.0f));
    cfg.rain.grow_speed = std::max(0.0f, safe_float(cfg.rain.grow_speed, 6.0f));
    cfg.rain.fade_speed = std::max(0.0f, safe_float(cfg.rain.fade_speed, 0.018f));

    const auto profile_path = resolve_profile_path(base_dir, cfg.last_profile);
    std::error_code exists_ec;
    if (!std::filesystem::exists(profile_path, exists_ec)) {
        cfg.keys = build_default_keys();
        save_app_config_state(base_dir, cfg);
        save_profile_counters(base_dir, cfg);
    } else {
        JsonVal prof;
        if (JsonParser(read_text_file(profile_path)).parse(prof) && prof.is_obj()) {
            if (auto* arr = prof.get("keys"); arr && arr->is_arr()) {
                for (const auto& kv : *arr->as_arr()) {
                    if (!kv.is_obj()) continue;
                    KeyItem item;
                    if (auto* v = kv.get("id")) item.id = v->str();
                    if (auto* v = kv.get("key_type")) item.key_type = v->str("normal");
                    if (auto* v = kv.get("key_code")) {
                        item.key_code = v->str();
                        std::transform(item.key_code.begin(), item.key_code.end(), item.key_code.begin(),
                                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                    }
                    if (auto* v = kv.get("display_name")) item.display_name = v->str();
                    if (auto* v = kv.get("nickname")) item.nickname = v->str();
                    if (auto* v = kv.get("x")) item.x = v->integer(0);
                    if (auto* v = kv.get("y")) item.y = v->integer(0);
                    if (auto* v = kv.get("display_width")) item.width = v->integer(60);
                    else if (auto* v2 = kv.get("width")) item.width = v2->integer(60);
                    if (auto* v = kv.get("display_height")) item.height = v->integer(60);
                    else if (auto* v2 = kv.get("height")) item.height = v2->integer(60);

                    item.bg_color = parse_rgba(kv.get("bg_color"), item.bg_color);
                    if (auto* pb = kv.get("pressed_bg_color"); pb && pb->is_arr()) {
                        item.has_pressed_bg = true;
                        item.pressed_bg_color = parse_rgba(pb, item.pressed_bg_color);
                    }
                    item.border_color = parse_rgba(kv.get("border_color"), item.border_color);
                    item.text_color = parse_rgba(kv.get("text_color"), item.text_color);
                    item.rain_color = parse_rgba(kv.get("rain_color"), item.rain_color);

                    if (auto* v = kv.get("border_width")) item.border_width = v->integer(2);
                    if (auto* v = kv.get("corner_radius")) item.corner_radius = v->integer(10);
                    if (auto* v = kv.get("font_size")) item.font_size = v->integer(16);
                    if (auto* v = kv.get("font_bold")) item.font_bold = v->boolean(true);
                    if (auto* v = kv.get("press_scale")) item.press_scale = safe_float(v->flt(0.92f), 0.92f);
                    if (auto* v = kv.get("show_counter")) item.show_counter = v->boolean(false);
                    if (auto* v = kv.get("counter")) item.counter = v->integer(0);
                    if (auto* v = kv.get("counter_size")) item.counter_size = v->integer(14);
                    if (auto* v = kv.get("counter_offset_x")) item.counter_offset_x = v->integer(0);
                    if (auto* v = kv.get("counter_offset_y")) item.counter_offset_y = v->integer(20);
                    if (auto* v = kv.get("text_offset_y")) item.text_offset_y = v->integer(0);
                    if (auto* v = kv.get("rain_offset_y")) item.rain_offset_y = v->integer(0);
                    if (auto* v = kv.get("rain_thickness")) item.rain_thickness = v->integer(0);
                    if (auto* v = kv.get("key_layer")) item.key_layer = v->integer(0);
                    if (auto* v = kv.get("rain_layer")) item.rain_layer = v->integer(0);

                    if (auto* v = kv.get("viz_source")) item.viz_source = v->str(item.viz_source);
                    if (auto* v = kv.get("viz_style")) item.viz_style = v->str(item.viz_style);
                    if (auto* v = kv.get("viz_bar_count")) item.viz_bar_count = v->integer(item.viz_bar_count);
                    if (auto* v = kv.get("viz_max_height")) item.viz_max_height = v->integer(item.viz_max_height);
                    if (auto* v = kv.get("viz_bar_gap")) item.viz_bar_gap = v->integer(item.viz_bar_gap);
                    if (auto* v = kv.get("viz_smoothing")) item.viz_smoothing = v->integer(item.viz_smoothing);
                    if (auto* v = kv.get("viz_mirror")) item.viz_mirror = v->boolean(item.viz_mirror);
                    if (auto* v = kv.get("viz_show_peaks")) item.viz_show_peaks = v->boolean(item.viz_show_peaks);
                    if (auto* v = kv.get("viz_show_name")) item.viz_show_name = v->boolean(item.viz_show_name);
                    item.viz_color_start = parse_rgba(kv.get("viz_color_start"), item.viz_color_start);
                    item.viz_color_end = parse_rgba(kv.get("viz_color_end"), item.viz_color_end);

                    cfg.keys.push_back(std::move(item));
                }
            }
        } else {
            log_error("config", "Failed to parse existing profile file; backing up as .corrupt without overwriting");
            auto backup_path = profile_path;
            backup_path += ".corrupt";
            std::error_code backup_ec;
            std::filesystem::copy_file(
                profile_path, backup_path,
                std::filesystem::copy_options::overwrite_existing, backup_ec);
            if (backup_ec) {
                log_warn("config", "Failed to create .corrupt backup: " + backup_ec.message());
            }
            cfg.keys = build_default_keys();
        }
    }

    return cfg;
}

bool save_app_config_state(const std::filesystem::path& base_dir, const AppConfig& cfg) {
    const auto setting_path = base_dir / "setting.json";
    std::ofstream ofs(setting_path, std::ios::binary | std::ios::trunc);
    if (!ofs) return false;
    ofs << "{\n"
        << "  \"version\": \"2.0\",\n"
        << "  \"language\": \"" << json_escape(cfg.language) << "\",\n"
        << "  \"enable_listener\": " << (cfg.enable_listener ? "true" : "false") << ",\n"
        << "  \"autostart_enabled\": " << (cfg.autostart_enabled ? "true" : "false") << ",\n"
        << "  \"display_window\": {\n"
        << "    \"x\": " << cfg.display.x << ",\n"
        << "    \"y\": " << cfg.display.y << ",\n"
        << "    \"width\": " << cfg.display.width << ",\n"
        << "    \"height\": " << cfg.display.height << ",\n"
        << "    \"grid_visible\": " << (cfg.display.grid_visible ? "true" : "false") << ",\n"
        << "    \"grid_size\": " << cfg.display.grid_size << ",\n"
        << "    \"editor_key_size\": " << cfg.display.editor_key_size << ",\n"
        << "    \"key_spacing\": " << cfg.display.key_spacing << ",\n"
        << "    \"click_through\": " << (cfg.display.click_through ? "true" : "false") << ",\n"
        << "    \"background_color\": ["
        << static_cast<int>(cfg.display.background_color.r) << ", "
        << static_cast<int>(cfg.display.background_color.g) << ", "
        << static_cast<int>(cfg.display.background_color.b) << ", "
        << static_cast<int>(cfg.display.background_color.a) << "]\n"
        << "  },\n"
        << "  \"rain\": {\n"
        << "    \"enabled\": " << (cfg.rain.enabled ? "true" : "false") << ",\n"
        << "    \"direction\": \"" << json_escape(cfg.rain.direction) << "\",\n"
        << "    \"speed_up\": " << safe_float(cfg.rain.speed_up, 6.0f) << ",\n"
        << "    \"grow_speed\": " << safe_float(cfg.rain.grow_speed, 6.0f) << ",\n"
        << "    \"fade_speed\": " << safe_float(cfg.rain.fade_speed, 0.018f) << ",\n"
        << "    \"fade_enabled\": " << (cfg.rain.fade_enabled ? "true" : "false") << ",\n"
        << "    \"color_link\": " << (cfg.rain.color_link ? "true" : "false") << "\n"
        << "  },\n"
        << "  \"last_profile\": \"" << json_escape(cfg.last_profile) << "\"\n"
        << "}\n";
    return ofs.good();
}

bool save_profile_counters(const std::filesystem::path& base_dir, const AppConfig& cfg) {
    const auto profile_path = resolve_profile_path(base_dir, cfg.last_profile);
    std::error_code ec;
    std::filesystem::create_directories(profile_path.parent_path(), ec);
    std::ofstream ofs(profile_path, std::ios::binary | std::ios::trunc);
    if (!ofs) return false;

    auto write_rgba = [&ofs](const ColorRGBA& c) {
        ofs << "[" << static_cast<int>(c.r) << ", " << static_cast<int>(c.g) << ", "
            << static_cast<int>(c.b) << ", " << static_cast<int>(c.a) << "]";
    };

    ofs << "{\n  \"version\": 2,\n  \"keys\": [\n";
    for (size_t i = 0; i < cfg.keys.size(); ++i) {
        const auto& k = cfg.keys[i];
        ofs << "    {\n"
            << "      \"id\": \"" << json_escape(k.id) << "\",\n"
            << "      \"key_type\": \"" << json_escape(k.key_type) << "\",\n"
            << "      \"key_code\": \"" << json_escape(k.key_code) << "\",\n"
            << "      \"display_name\": \"" << json_escape(k.display_name) << "\",\n"
            << "      \"nickname\": \"" << json_escape(k.nickname) << "\",\n"
            << "      \"x\": " << k.x << ", \"y\": " << k.y << ",\n"
            << "      \"display_width\": " << k.width << ", \"display_height\": " << k.height << ",\n"
            << "      \"bg_color\": ";
        write_rgba(k.bg_color);
        ofs << ",\n";
        if (k.has_pressed_bg) {
            ofs << "      \"pressed_bg_color\": ";
            write_rgba(k.pressed_bg_color);
            ofs << ",\n";
        }
        ofs << "      \"border_color\": ";
        write_rgba(k.border_color);
        ofs << ",\n      \"text_color\": ";
        write_rgba(k.text_color);
        ofs << ",\n      \"rain_color\": ";
        write_rgba(k.rain_color);
        ofs << ",\n      \"border_width\": " << k.border_width
            << ", \"corner_radius\": " << k.corner_radius
            << ", \"font_size\": " << k.font_size
            << ", \"font_bold\": " << (k.font_bold ? "true" : "false")
            << ", \"press_scale\": " << safe_float(k.press_scale, 0.92f)
            << ",\n      \"show_counter\": " << (k.show_counter ? "true" : "false")
            << ", \"counter\": " << k.counter
            << ", \"counter_size\": " << k.counter_size
            << ", \"counter_offset_x\": " << k.counter_offset_x
            << ", \"counter_offset_y\": " << k.counter_offset_y
            << ", \"text_offset_y\": " << k.text_offset_y
            << ",\n      \"rain_offset_y\": " << k.rain_offset_y
            << ", \"rain_thickness\": " << k.rain_thickness
            << ", \"key_layer\": " << k.key_layer
            << ", \"rain_layer\": " << k.rain_layer
            << ",\n      \"viz_source\": \"" << json_escape(k.viz_source) << "\""
            << ", \"viz_style\": \"" << json_escape(k.viz_style) << "\""
            << ", \"viz_bar_count\": " << k.viz_bar_count
            << ", \"viz_max_height\": " << k.viz_max_height
            << ", \"viz_bar_gap\": " << k.viz_bar_gap
            << ", \"viz_smoothing\": " << k.viz_smoothing
            << ",\n      \"viz_mirror\": " << (k.viz_mirror ? "true" : "false")
            << ", \"viz_show_peaks\": " << (k.viz_show_peaks ? "true" : "false")
            << ", \"viz_show_name\": " << (k.viz_show_name ? "true" : "false")
            << ",\n      \"viz_color_start\": ";
        write_rgba(k.viz_color_start);
        ofs << ",\n      \"viz_color_end\": ";
        write_rgba(k.viz_color_end);
        ofs << "\n    }" << (i + 1 < cfg.keys.size() ? "," : "") << "\n";
    }
    ofs << "  ]\n}\n";
    return ofs.good();
}

RectI compute_key_display_rect(const KeyItem& key, int grid_size, int key_spacing) {
    double pixel_x = (grid_size == 0) ? static_cast<double>(key.x)
                                      : static_cast<double>(key.x) * (60.0 / grid_size);
    double pixel_y = (grid_size == 0) ? static_cast<double>(key.y)
                                      : static_cast<double>(key.y) * (60.0 / grid_size);
    int mx = static_cast<int>(pixel_x + (pixel_x / 60.0) * key_spacing);
    int my = static_cast<int>(pixel_y + (pixel_y / 60.0) * key_spacing);
    return {mx, my, std::max(8, key.width), std::max(8, key.height)};
}

void compute_overlay_size(const AppConfig& cfg, int& out_w, int& out_h) {
    int eks = cfg.display.editor_key_size > 0 ? cfg.display.editor_key_size : 60;
    double scale = 60.0 / eks;
    out_w = std::max(200, static_cast<int>(cfg.display.width * scale));
    out_h = std::max(160, static_cast<int>(cfg.display.height * scale));
    for (const auto& k : cfg.keys) {
        RectI r = compute_key_display_rect(k, cfg.display.grid_size, cfg.display.key_spacing);
        out_w = std::max(out_w, r.x + r.w + 40);
        out_h = std::max(out_h, r.y + r.h + 40);
    }
}

ColorRGBA resolve_pressed_bg(const KeyItem& key) {
    if (key.has_pressed_bg) return key.pressed_bg_color;
    const auto& bg = key.bg_color;
    double lum = (bg.r + bg.g + bg.b) / 3.0;
    auto clamp_u8 = [](int x) -> uint8_t {
        return static_cast<uint8_t>(std::clamp(x, 0, 255));
    };
    if (lum > 210.0) {
        return {clamp_u8(bg.r - 45), clamp_u8(bg.g - 45), clamp_u8(bg.b - 45),
                clamp_u8(std::max<int>(bg.a, 180))};
    }
    return {clamp_u8(static_cast<int>(bg.r * 1.25) + 45),
            clamp_u8(static_cast<int>(bg.g * 1.25) + 45),
            clamp_u8(static_cast<int>(bg.b * 1.25) + 45),
            clamp_u8(std::max<int>(bg.a, 180))};
}

}  // namespace mercy
