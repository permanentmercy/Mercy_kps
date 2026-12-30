#include "logger.hpp"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>
#include <string>

namespace mercy {
namespace {

constexpr size_t kMaxLogBytes = 2u * 1024u * 1024u;
constexpr int kBackupCount = 5;
constexpr int kRotateCooldownWrites = 100;

std::mutex g_log_mutex;
std::filesystem::path g_log_file;
std::ofstream g_log_stream;
std::atomic<LogLevel> g_min_level{LogLevel::Info};
size_t g_written_bytes = 0;
int g_rotate_cooldown = 0;

void rotate_if_needed() {
    if (g_log_file.empty()) return;
    if (g_written_bytes < kMaxLogBytes) return;
    if (g_rotate_cooldown > 0) {
        --g_rotate_cooldown;
        return;
    }

    g_log_stream.flush();
    g_log_stream.close();
    std::error_code ec;
    bool rename_failed = false;
    for (int i = kBackupCount; i >= 1; --i) {
        auto dst = g_log_file;
        dst += "." + std::to_string(i);
        if (i == kBackupCount) {
            std::filesystem::remove(dst, ec);
        }
        auto src = g_log_file;
        if (i > 1) {
            src += "." + std::to_string(i - 1);
        }
        if (std::filesystem::exists(src, ec)) {
            ec.clear();
            std::filesystem::rename(src, dst, ec);
            if (ec && i == 1) {
                rename_failed = true;
            }
        }
    }
    if (rename_failed) {
        g_rotate_cooldown = kRotateCooldownWrites;
    } else {
        g_written_bytes = 0;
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
        if (v == L"DEBUG" || v == L"debug") g_min_level.store(LogLevel::Debug, std::memory_order_relaxed);
        else if (v == L"WARNING" || v == L"WARN") g_min_level.store(LogLevel::Warn, std::memory_order_relaxed);
        else if (v == L"ERROR") g_min_level.store(LogLevel::Error, std::memory_order_relaxed);
    }

    g_rotate_cooldown = 0;
    g_written_bytes = 0;

    auto log_dir = base_dir / "logs";
    std::error_code ec;
    std::filesystem::create_directories(log_dir, ec);
    g_log_file = log_dir / "mercy_kps.log";
    auto existing_sz = std::filesystem::file_size(g_log_file, ec);
    if (!ec) {
        g_written_bytes = static_cast<size_t>(existing_sz);
    }
    g_log_stream.open(g_log_file, std::ios::app | std::ios::binary);
}

void shutdown_logger() {
    std::lock_guard<std::mutex> lock(g_log_mutex);
    if (g_log_stream.is_open()) {
        g_log_stream.flush();
        g_log_stream.close();
    }
    g_written_bytes = 0;
}

void log_msg(LogLevel level, const char* module, std::string_view message) {
    if (static_cast<int>(level) < static_cast<int>(g_min_level.load(std::memory_order_relaxed))) return;
    std::lock_guard<std::mutex> lock(g_log_mutex);
    if (!g_log_stream.is_open()) return;

    rotate_if_needed();
    SYSTEMTIME st{};
    GetLocalTime(&st);
    const char* mod = module ? module : "unknown";

    char buf[512];
    const int prefix_len = std::snprintf(
        buf, sizeof(buf),
        "%04d-%02d-%02d %02d:%02d:%02d.%03d | %s | mercy_kps.%s | ",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
        level_str(level), mod);

    if (prefix_len > 0) {
        const size_t p_len = static_cast<size_t>(prefix_len);
        const size_t total_len = p_len + message.size() + 1;
        if (total_len <= sizeof(buf)) {
            if (!message.empty()) {
                std::memcpy(buf + p_len, message.data(), message.size());
            }
            buf[p_len + message.size()] = '\n';
            g_log_stream.write(buf, static_cast<std::streamsize>(total_len));
            g_written_bytes += total_len;
        } else {
            std::string fallback;
            fallback.reserve(total_len);
            if (p_len < sizeof(buf)) {
                fallback.append(buf, p_len);
            } else {
                std::string prefix_buf(p_len + 1, '\0');
                std::snprintf(prefix_buf.data(), prefix_buf.size(),
                              "%04d-%02d-%02d %02d:%02d:%02d.%03d | %s | mercy_kps.%s | ",
                              st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
                              st.wMilliseconds, level_str(level), mod);
                fallback.append(prefix_buf.data(), p_len);
            }
            fallback.append(message.data(), message.size());
            fallback.push_back('\n');
            g_log_stream.write(fallback.data(), static_cast<std::streamsize>(fallback.size()));
            g_written_bytes += fallback.size();
        }
    }

    if (static_cast<int>(level) >= static_cast<int>(LogLevel::Warn)) {
        g_log_stream.flush();
    }
}

}  // namespace mercy
