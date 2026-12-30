#include "process_monitor.hpp"

#include "i18n.hpp"
#include "logger.hpp"

#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cwctype>
#include <string_view>

namespace mercy {
namespace {

struct HandleGuard {
    HANDLE handle = INVALID_HANDLE_VALUE;
    ~HandleGuard() {
        if (handle != INVALID_HANDLE_VALUE && handle != nullptr) {
            CloseHandle(handle);
        }
    }
    HandleGuard(const HandleGuard&) = delete;
    HandleGuard& operator=(const HandleGuard&) = delete;
    explicit HandleGuard(HANDLE h) : handle(h) {}
};

std::string_view trim_path_token(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' ||
                          s.front() == '\n' || s.front() == '"' || s.front() == '\'')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' ||
                          s.back() == '\n' || s.back() == '"' || s.back() == '\'')) {
        s.remove_suffix(1);
    }
    return s;
}

std::wstring extract_lower_exe_name(std::string_view raw_path) {
    std::string_view trimmed = trim_path_token(raw_path);
    if (trimmed.empty()) return {};

    const size_t slash = trimmed.find_last_of("/\\");
    if (slash != std::string_view::npos) {
        trimmed.remove_prefix(slash + 1);
    }
    if (trimmed.empty()) return {};

    std::wstring wide = I18n::utf8_to_wide(std::string(trimmed));
    if (wide.empty()) return {};

    CharLowerBuffW(wide.data(), static_cast<DWORD>(wide.size()));
    constexpr std::wstring_view kExeExt = L".exe";
    if (wide.size() < kExeExt.size() ||
        wide.compare(wide.size() - kExeExt.size(), kExeExt.size(), kExeExt) != 0) {
        wide.append(kExeExt);
    }
    return wide;
}

}  // namespace

void ProcessMonitor::configure(bool enabled, const std::vector<std::string>& app_paths) {
    enabled_ = enabled;
    targets_.clear();
    for (const auto& path : app_paths) {
        std::wstring exe = extract_lower_exe_name(path);
        if (!exe.empty()) {
            targets_.insert(std::move(exe));
        }
    }
    if (!is_active()) {
        running_ = false;
    }
}

bool ProcessMonitor::is_active() const {
    return enabled_ && !targets_.empty();
}

bool ProcessMonitor::is_target_running() const {
    return running_;
}

void ProcessMonitor::set_callback(StateCallback cb) {
    callback_ = std::move(cb);
}

bool ProcessMonitor::poll_once() {
    if (!is_active()) {
        if (running_) {
            running_ = false;
            if (callback_) callback_(false);
            return true;
        }
        return false;
    }

    HandleGuard snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (snap.handle == INVALID_HANDLE_VALUE) {
        log_warn("process_monitor", "CreateToolhelp32Snapshot failed");
        return false;
    }

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    bool found = false;
    std::wstring exe_buf;
    exe_buf.reserve(64);

    if (Process32FirstW(snap.handle, &pe)) {
        do {
            exe_buf.assign(pe.szExeFile);
            if (!exe_buf.empty()) {
                CharLowerBuffW(exe_buf.data(), static_cast<DWORD>(exe_buf.size()));
                if (targets_.find(exe_buf) != targets_.end()) {
                    found = true;
                    break;
                }
            }
        } while (Process32NextW(snap.handle, &pe));
    }

    if (found != running_) {
        running_ = found;
        if (callback_) {
            callback_(running_);
        }
        return true;
    }
    return false;
}

}  // namespace mercy
