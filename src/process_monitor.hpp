#pragma once

#include <functional>
#include <string>
#include <unordered_set>
#include <vector>

namespace mercy {

// Monitors whether any configured target executable is currently running
// using a single Win32 Toolhelp process snapshot per poll.
class ProcessMonitor {
public:
    using StateCallback = std::function<void(bool any_running)>;

    void configure(bool enabled, const std::vector<std::string>& app_paths);
    bool is_active() const;
    bool is_target_running() const;
    bool poll_once();
    void set_callback(StateCallback cb);

private:
    bool enabled_ = false;
    bool running_ = false;
    std::unordered_set<std::wstring> targets_;
    StateCallback callback_;
};

}  // namespace mercy
