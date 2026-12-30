#pragma once

#include <filesystem>
#include <string_view>

namespace mercy {

enum class LogLevel {
    Debug = 0,
    Info = 1,
    Warn = 2,
    Error = 3,
};

void init_logger(const std::filesystem::path& base_dir);
void shutdown_logger();
void log_msg(LogLevel level, const char* module, std::string_view message);

inline void log_debug(const char* mod, std::string_view msg) { log_msg(LogLevel::Debug, mod, msg); }
inline void log_info(const char* mod, std::string_view msg) { log_msg(LogLevel::Info, mod, msg); }
inline void log_warn(const char* mod, std::string_view msg) { log_msg(LogLevel::Warn, mod, msg); }
inline void log_error(const char* mod, std::string_view msg) { log_msg(LogLevel::Error, mod, msg); }

}  // namespace mercy
