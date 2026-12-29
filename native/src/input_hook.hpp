#pragma once

#include <windows.h>

#include <functional>
#include <string>
#include <unordered_set>

namespace mercy {

bool key_code_matches(const std::string& configured, const std::string& pressed);

class InputHook {
public:
    using Callback = std::function<void(const std::string& key_code, bool pressed)>;

    InputHook() = default;
    ~InputHook();

    bool start(Callback cb);
    void stop();
    void reset_pressed();
    bool is_running() const { return running_; }

private:
    static LRESULT CALLBACK kb_proc(int nCode, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK mouse_proc(int nCode, WPARAM wParam, LPARAM lParam);
    static std::string vk_to_key_code(DWORD vk, DWORD flags);

    void handle_event(const std::string& code, bool pressed);

    static InputHook* instance_;
    HHOOK kb_hook_ = nullptr;
    HHOOK mouse_hook_ = nullptr;
    bool running_ = false;
    Callback callback_;
    std::unordered_set<std::string> pressed_keys_;
};

}  // namespace mercy
