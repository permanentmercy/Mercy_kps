#include "input_hook.hpp"

#include <algorithm>

namespace mercy {

InputHook* InputHook::instance_ = nullptr;

bool key_code_matches(const std::string& configured, const std::string& pressed) {
    if (configured.empty() || pressed.empty()) return false;
    if (configured == pressed) return true;
    if (configured == "ctrl") return pressed == "ctrl_l" || pressed == "ctrl_r";
    if (configured == "shift") return pressed == "shift_l" || pressed == "shift_r";
    if (configured == "alt") return pressed == "alt_l" || pressed == "alt_r" || pressed == "alt_gr";
    return false;
}

InputHook::~InputHook() { stop(); }

bool InputHook::start(Callback cb) {
    if (running_) return true;
    callback_ = std::move(cb);
    pressed_keys_.clear();
    instance_ = this;

    HMODULE hmod = GetModuleHandleW(nullptr);
    kb_hook_ = SetWindowsHookExW(WH_KEYBOARD_LL, kb_proc, hmod, 0);
    mouse_hook_ = SetWindowsHookExW(WH_MOUSE_LL, mouse_proc, hmod, 0);
    running_ = (kb_hook_ != nullptr);
    return running_;
}

void InputHook::stop() {
    if (!running_) return;
    reset_pressed();
    if (kb_hook_) {
        UnhookWindowsHookEx(kb_hook_);
        kb_hook_ = nullptr;
    }
    if (mouse_hook_) {
        UnhookWindowsHookEx(mouse_hook_);
        mouse_hook_ = nullptr;
    }
    running_ = false;
    if (instance_ == this) instance_ = nullptr;
}

void InputHook::reset_pressed() {
    auto copy = pressed_keys_;
    pressed_keys_.clear();
    if (callback_) {
        for (const auto& k : copy) callback_(k, false);
    }
}

void InputHook::handle_event(const std::string& code, bool pressed) {
    if (code.empty() || !callback_) return;
    if (pressed) {
        if (pressed_keys_.contains(code)) return;
        pressed_keys_.insert(code);
        callback_(code, true);
    } else {
        if (!pressed_keys_.erase(code)) return;
        callback_(code, false);
    }
}

std::string InputHook::vk_to_key_code(DWORD vk, DWORD flags) {
    if (vk >= 'A' && vk <= 'Z') return std::string(1, static_cast<char>(vk - 'A' + 'a'));
    if (vk >= '0' && vk <= '9') return std::string(1, static_cast<char>(vk));
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return "num_" + std::to_string(vk - VK_NUMPAD0);
    if (vk >= VK_F1 && vk <= VK_F12) return "f" + std::to_string(vk - VK_F1 + 1);

    switch (vk) {
        case VK_SPACE: return "space";
        case VK_RETURN: return "enter";
        case VK_BACK: return "backspace";
        case VK_TAB: return "tab";
        case VK_ESCAPE: return "esc";
        case VK_CAPITAL: return "caps_lock";
        case VK_LSHIFT: return "shift_l";
        case VK_RSHIFT: return "shift_r";
        case VK_SHIFT: return "shift";
        case VK_LCONTROL: return "ctrl_l";
        case VK_RCONTROL: return "ctrl_r";
        case VK_CONTROL: return "ctrl";
        case VK_LMENU: return "alt_l";
        case VK_RMENU: return "alt_r";
        case VK_MENU: return "alt";
        case VK_UP: return "up";
        case VK_DOWN: return "down";
        case VK_LEFT: return "left";
        case VK_RIGHT: return "right";
        case VK_PRIOR: return "page_up";
        case VK_NEXT: return "page_down";
        case VK_INSERT: return "insert";
        case VK_DELETE: return "delete";
        case VK_HOME: return "home";
        case VK_END: return "end";
        case VK_OEM_1: return ";";
        case VK_OEM_PLUS: return "=";
        case VK_OEM_COMMA: return ",";
        case VK_OEM_MINUS: return "-";
        case VK_OEM_PERIOD: return ".";
        case VK_OEM_2: return "/";
        case VK_OEM_3: return "`";
        case VK_OEM_4: return "[";
        case VK_OEM_5: return "\\";
        case VK_OEM_6: return "]";
        case VK_OEM_7: return "'";
        default: break;
    }
    (void)flags;
    return {};
}

LRESULT CALLBACK InputHook::kb_proc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && instance_) {
        const auto* info = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
        const bool is_down = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);
        const bool is_up = (wParam == WM_KEYUP || wParam == WM_SYSKEYUP);
        if (is_down || is_up) {
            std::string code = vk_to_key_code(info->vkCode, info->flags);
            instance_->handle_event(code, is_down);
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

LRESULT CALLBACK InputHook::mouse_proc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && instance_) {
        const auto* info = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
        switch (wParam) {
            case WM_LBUTTONDOWN: instance_->handle_event("mouse_left", true); break;
            case WM_LBUTTONUP: instance_->handle_event("mouse_left", false); break;
            case WM_RBUTTONDOWN: instance_->handle_event("mouse_right", true); break;
            case WM_RBUTTONUP: instance_->handle_event("mouse_right", false); break;
            case WM_MBUTTONDOWN: instance_->handle_event("mouse_middle", true); break;
            case WM_MBUTTONUP: instance_->handle_event("mouse_middle", false); break;
            case WM_XBUTTONDOWN: {
                WORD xbtn = HIWORD(info->mouseData);
                instance_->handle_event(xbtn == XBUTTON1 ? "mouse_x1" : "mouse_x2", true);
                break;
            }
            case WM_XBUTTONUP: {
                WORD xbtn = HIWORD(info->mouseData);
                instance_->handle_event(xbtn == XBUTTON1 ? "mouse_x1" : "mouse_x2", false);
                break;
            }
            default: break;
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

}  // namespace mercy
