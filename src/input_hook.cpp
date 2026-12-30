#include "input_hook.hpp"

#include <array>

namespace mercy {
namespace {

constexpr std::array<std::string_view, 5> kMouseButtonNames = {
    "mouse_left",
    "mouse_right",
    "mouse_middle",
    "mouse_x1",
    "mouse_x2",
};

constexpr std::array<std::string_view, 256> build_vk_table() {
    std::array<std::string_view, 256> t{};

    t['A'] = "a"; t['B'] = "b"; t['C'] = "c"; t['D'] = "d"; t['E'] = "e";
    t['F'] = "f"; t['G'] = "g"; t['H'] = "h"; t['I'] = "i"; t['J'] = "j";
    t['K'] = "k"; t['L'] = "l"; t['M'] = "m"; t['N'] = "n"; t['O'] = "o";
    t['P'] = "p"; t['Q'] = "q"; t['R'] = "r"; t['S'] = "s"; t['T'] = "t";
    t['U'] = "u"; t['V'] = "v"; t['W'] = "w"; t['X'] = "x"; t['Y'] = "y";
    t['Z'] = "z";

    t['0'] = "0"; t['1'] = "1"; t['2'] = "2"; t['3'] = "3"; t['4'] = "4";
    t['5'] = "5"; t['6'] = "6"; t['7'] = "7"; t['8'] = "8"; t['9'] = "9";

    t[VK_NUMPAD0] = "num_0"; t[VK_NUMPAD1] = "num_1"; t[VK_NUMPAD2] = "num_2";
    t[VK_NUMPAD3] = "num_3"; t[VK_NUMPAD4] = "num_4"; t[VK_NUMPAD5] = "num_5";
    t[VK_NUMPAD6] = "num_6"; t[VK_NUMPAD7] = "num_7"; t[VK_NUMPAD8] = "num_8";
    t[VK_NUMPAD9] = "num_9";

    t[VK_MULTIPLY] = "num_*";
    t[VK_ADD] = "num_+";
    t[VK_SUBTRACT] = "num_-";
    t[VK_DECIMAL] = "num_.";
    t[VK_DIVIDE] = "num_/";

    t[VK_F1] = "f1";   t[VK_F2] = "f2";   t[VK_F3] = "f3";   t[VK_F4] = "f4";
    t[VK_F5] = "f5";   t[VK_F6] = "f6";   t[VK_F7] = "f7";   t[VK_F8] = "f8";
    t[VK_F9] = "f9";   t[VK_F10] = "f10"; t[VK_F11] = "f11"; t[VK_F12] = "f12";
    t[VK_F13] = "f13"; t[VK_F14] = "f14"; t[VK_F15] = "f15"; t[VK_F16] = "f16";
    t[VK_F17] = "f17"; t[VK_F18] = "f18"; t[VK_F19] = "f19"; t[VK_F20] = "f20";
    t[VK_F21] = "f21"; t[VK_F22] = "f22"; t[VK_F23] = "f23"; t[VK_F24] = "f24";

    t[VK_SPACE] = "space";
    t[VK_RETURN] = "enter";
    t[VK_BACK] = "backspace";
    t[VK_TAB] = "tab";
    t[VK_ESCAPE] = "esc";
    t[VK_CAPITAL] = "caps_lock";
    t[VK_NUMLOCK] = "num_lock";
    t[VK_SCROLL] = "scroll_lock";
    t[VK_SNAPSHOT] = "print_screen";
    t[VK_PAUSE] = "pause";
    t[VK_LWIN] = "win_l";
    t[VK_RWIN] = "win_r";
    t[VK_LSHIFT] = "shift_l";
    t[VK_RSHIFT] = "shift_r";
    t[VK_SHIFT] = "shift";
    t[VK_LCONTROL] = "ctrl_l";
    t[VK_RCONTROL] = "ctrl_r";
    t[VK_CONTROL] = "ctrl";
    t[VK_LMENU] = "alt_l";
    t[VK_RMENU] = "alt_r";
    t[VK_MENU] = "alt";
    t[VK_UP] = "up";
    t[VK_DOWN] = "down";
    t[VK_LEFT] = "left";
    t[VK_RIGHT] = "right";
    t[VK_PRIOR] = "page_up";
    t[VK_NEXT] = "page_down";
    t[VK_INSERT] = "insert";
    t[VK_DELETE] = "delete";
    t[VK_HOME] = "home";
    t[VK_END] = "end";
    t[VK_OEM_1] = ";";
    t[VK_OEM_PLUS] = "=";
    t[VK_OEM_COMMA] = ",";
    t[VK_OEM_MINUS] = "-";
    t[VK_OEM_PERIOD] = ".";
    t[VK_OEM_2] = "/";
    t[VK_OEM_3] = "`";
    t[VK_OEM_4] = "[";
    t[VK_OEM_5] = "\\";
    t[VK_OEM_6] = "]";
    t[VK_OEM_7] = "'";

    return t;
}

constexpr auto kVkTable = build_vk_table();

}  // namespace

InputHook* InputHook::instance_ = nullptr;

bool key_code_matches(std::string_view configured, std::string_view pressed) {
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
    pressed_vks_.reset();
    pressed_mouse_mask_ = 0;
    instance_ = this;

    HMODULE hmod = GetModuleHandleW(nullptr);
    kb_hook_ = SetWindowsHookExW(WH_KEYBOARD_LL, kb_proc, hmod, 0);
    mouse_hook_ = SetWindowsHookExW(WH_MOUSE_LL, mouse_proc, hmod, 0);
    if (!kb_hook_) {
        if (mouse_hook_) {
            UnhookWindowsHookEx(mouse_hook_);
            mouse_hook_ = nullptr;
        }
        if (instance_ == this) instance_ = nullptr;
        running_ = false;
        return false;
    }
    running_ = true;
    return true;
}

void InputHook::stop() {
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
    const auto vks = pressed_vks_;
    const uint8_t mouse = pressed_mouse_mask_;
    pressed_vks_.reset();
    pressed_mouse_mask_ = 0;
    if (!callback_) return;

    if (vks.any()) {
        for (size_t vk = 0; vk < vks.size(); ++vk) {
            if (vks.test(vk)) {
                const std::string_view code = vk_to_key_code(static_cast<DWORD>(vk), 0);
                if (!code.empty()) {
                    callback_(code, false);
                }
            }
        }
    }
    if (mouse != 0) {
        for (uint8_t i = 0; i < 5; ++i) {
            if ((mouse & static_cast<uint8_t>(1u << i)) != 0) {
                callback_(kMouseButtonNames[i], false);
            }
        }
    }
}

void InputHook::handle_vk_event(DWORD vk, DWORD flags, bool pressed) {
    if (vk >= 256 || !callback_) return;
    const std::string_view code = vk_to_key_code(vk, flags);
    if (code.empty()) return;
    const size_t idx = static_cast<size_t>(vk);
    if (pressed) {
        if (pressed_vks_.test(idx)) return;
        pressed_vks_.set(idx);
        callback_(code, true);
    } else {
        if (!pressed_vks_.test(idx)) return;
        pressed_vks_.reset(idx);
        callback_(code, false);
    }
}

void InputHook::handle_mouse_event(uint8_t button_idx, bool pressed) {
    if (button_idx >= 5 || !callback_) return;
    const uint8_t bit = static_cast<uint8_t>(1u << button_idx);
    if (pressed) {
        if ((pressed_mouse_mask_ & bit) != 0) return;
        pressed_mouse_mask_ |= bit;
        callback_(kMouseButtonNames[button_idx], true);
    } else {
        if ((pressed_mouse_mask_ & bit) == 0) return;
        pressed_mouse_mask_ &= static_cast<uint8_t>(~bit);
        callback_(kMouseButtonNames[button_idx], false);
    }
}

std::string_view InputHook::vk_to_key_code(DWORD vk, DWORD flags) {
    (void)flags;
    if (vk >= kVkTable.size()) return {};
    return kVkTable[static_cast<size_t>(vk)];
}

LRESULT CALLBACK InputHook::kb_proc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && instance_) {
        const auto* info = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
        const bool is_down = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);
        const bool is_up = (wParam == WM_KEYUP || wParam == WM_SYSKEYUP);
        if (is_down || is_up) {
            instance_->handle_vk_event(info->vkCode, info->flags, is_down);
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

LRESULT CALLBACK InputHook::mouse_proc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (wParam == WM_MOUSEMOVE) {
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }
    if (nCode == HC_ACTION && instance_) {
        switch (wParam) {
            case WM_LBUTTONDOWN: instance_->handle_mouse_event(0, true); break;
            case WM_LBUTTONUP:   instance_->handle_mouse_event(0, false); break;
            case WM_RBUTTONDOWN: instance_->handle_mouse_event(1, true); break;
            case WM_RBUTTONUP:   instance_->handle_mouse_event(1, false); break;
            case WM_MBUTTONDOWN: instance_->handle_mouse_event(2, true); break;
            case WM_MBUTTONUP:   instance_->handle_mouse_event(2, false); break;
            case WM_XBUTTONDOWN: {
                const auto* info = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
                WORD xbtn = HIWORD(info->mouseData);
                if (xbtn == XBUTTON1) {
                    instance_->handle_mouse_event(3, true);
                } else if (xbtn == XBUTTON2) {
                    instance_->handle_mouse_event(4, true);
                }
                break;
            }
            case WM_XBUTTONUP: {
                const auto* info = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
                WORD xbtn = HIWORD(info->mouseData);
                if (xbtn == XBUTTON1) {
                    instance_->handle_mouse_event(3, false);
                } else if (xbtn == XBUTTON2) {
                    instance_->handle_mouse_event(4, false);
                }
                break;
            }
            default: break;
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

}  // namespace mercy
