#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace mercy {

struct ReleaseInfo {
    std::string version;
    std::string tag;
    std::string html_url;
    std::string notes;
    std::string zip_url;
    std::string zip_name;
    std::string sha256_url;
};

struct UpdateCheckResult {
    bool ok = false;
    bool has_update = false;
    std::string error;
    ReleaseInfo release;
};

// Compares two SemVer strings (optional leading 'v'/'V', optional prerelease/build metadata).
// Returns -1 if a < b, 0 if a == b, +1 if a > b.
int compare_semver(std::string_view a, std::string_view b);

// Parses a SHA256SUMS.txt payload and extracts the lowercase 64-hex SHA-256 digest for `filename`.
bool parse_sha256_for_file(std::string_view sums_text, std::string_view filename, std::string& out_hex);

// Computes the lowercase 64-hex SHA-256 digest of a file using Windows CNG (BCrypt).
std::string compute_file_sha256_hex(const std::filesystem::path& file_path);

// Queries GitHub Releases API for the latest release and compares it with `current_version`.
UpdateCheckResult check_latest_release(std::string_view current_version,
                                       std::string_view repo = "permanentmercy/Mercy_kps");

// Downloads the release ZIP and SHA256SUMS.txt into %TEMP%\MercyKPS_update\,
// verifies SHA-256 fail-closed, extracts MercyKPS.exe, and spawns a detached
// replacement script that waits for the current PID to exit and relaunches the app.
bool download_and_apply_update(const ReleaseInfo& info,
                               const std::filesystem::path& app_dir,
                               const std::atomic<bool>& cancel_flag,
                               std::function<void(int pct, const std::wstring& status)> on_progress,
                               std::string& out_error);

}  // namespace mercy
