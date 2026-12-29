#include "logger.hpp"

#include <windows.h>

#include <cstdio>
#include <fstream>
#include <mutex>

namespace mercy {
namespace {

constexpr uintmax_t kMaxLogBytes = 2 * 1024 * 1024;
constexpr int kBackupCount = 5;

std::mutex g_log_mutex;
std::filesystem::path g_log_file;
std::ofstream g_log_stream;
LogLevel g_min_level = LogLevel::Info;

void rotate_if_needed() {
    if (g_log_file.empty()) return;
    std::error_code ec;
    auto sz = std::filesystem::file_size(g_log_file, ec);
    if (ec || sz < kMaxLogBytes) return;

    g_log_stream.close();
    for (int i = kBackupCount; i >= 1; --i) {
        auto dst = g_log_file;
        dst += "." + std::to_string(i);
        if (i == kBackupCount) {
            std::filesystem::remove(dst, ec);
        }
        auto src = (i == 1) ? g_log_file : std::filesystem::path(g_log_file.string() + "." + std::to_string(i - 1));
        if (std::filesystem::exists(src, ec)) {
            std::filesystem::rename(src, dst, ec);
        }
    }
    g_log_stream.open(g_log_file, std::ios::app | std::ios::binary);
}

const char* level_str(LogLevel lvl) {
    switch (lvl) {
        case LogLevel::Debug: return "DEBUG   ";
        case LogLevel::Info:  return "INFO    ";
        case LogLevel::Warn:  return "WARNING ";
        case LogLevel::Error: return "ERROR   ";
    }
    return "INFO    ";
}

}  // namespace

void init_logger(const std::filesystem::path& base_dir) {
    std::lock_guard<std::mutex> lock(g_log_mutex);
    if (g_log_stream.is_open()) return;

    wchar_t env_buf[32] = {};
    if (GetEnvironmentVariableW(L"MERCYKPS_LOG_LEVEL", env_buf, 32) > 0) {
        std::wstring v(env_buf);
        if (v == L"DEBUG" || v == L"debug") g_min_level = LogLevel::Debug;
        else if (v == L"WARNING" || v == L"WARN") g_min_level = LogLevel::Warn;
        else if (v == L"ERROR") g_min_level = LogLevel::Error;
    }

    auto log_dir = base_dir / "logs";
    std::error_code ec;
    std::filesystem::create_directories(log_dir, ec);
    g_log_file = log_dir / "mercy_kps.log";
    g_log_stream.open(g_log_file, std::ios::app | std::ios::binary);
}

void shutdown_logger() {
    std::lock_guard<std::mutex> lock(g_log_mutex);
    if (g_log_stream.is_open()) {
        g_log_stream.flush();
        g_log_stream.close();
    }
}

void log_msg(LogLevel level, const char* module, const std::string& message) {
    if (static_cast<int>(level) < static_cast<int>(g_min_level)) return;
    std::lock_guard<std::mutex> lock(g_log_mutex);
    if (!g_log_stream.is_open()) return;

    rotate_if_needed();
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char ts[32];
    std::snprintf(ts, sizeof(ts), "%04d-%02d-%02d %02d:%02d:%02d.%03d",
                  st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    g_log_stream << ts << " | " << level_str(level) << " | mercy_kps." << module << " | " << message << "\n";
    g_log_stream.flush();
}

}  // namespace mercy
