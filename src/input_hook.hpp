#pragma once

#include <windows.h>

#include <bitset>
#include <cstdint>
#include <functional>
#include <string_view>

namespace mercy {

bool key_code_matches(std::string_view configured, std::string_view pressed);

class InputHook {
public:
    using Callback = std::function<void(std::string_view key_code, bool pressed)>;

    InputHook() = default;
    ~InputHook();

    bool start(Callback cb);
    void stop();
    void reset_pressed();
    bool is_running() const { return running_; }

private:
    static LRESULT CALLBACK kb_proc(int nCode, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK mouse_proc(int nCode, WPARAM wParam, LPARAM lParam);
    static std::string_view vk_to_key_code(DWORD vk, DWORD flags);

    void handle_vk_event(DWORD vk, DWORD flags, bool pressed);
    void handle_mouse_event(uint8_t button_idx, bool pressed);

    static InputHook* instance_;
    HHOOK kb_hook_ = nullptr;
    HHOOK mouse_hook_ = nullptr;
    bool running_ = false;
    Callback callback_;
    std::bitset<256> pressed_vks_;
    uint8_t pressed_mouse_mask_ = 0;
};

}  // namespace mercy
