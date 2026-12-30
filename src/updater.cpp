#include "updater.hpp"

#include "i18n.hpp"
#include "logger.hpp"

#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")

namespace mercy {
namespace {

// ============================================================================
// RAII Guards
// ============================================================================

struct WinHttpHandle {
    HINTERNET h = nullptr;
    WinHttpHandle() = default;
    explicit WinHttpHandle(HINTERNET handle) : h(handle) {}
    ~WinHttpHandle() {
        if (h) WinHttpCloseHandle(h);
    }
    WinHttpHandle(const WinHttpHandle&) = delete;
    WinHttpHandle& operator=(const WinHttpHandle&) = delete;
    explicit operator bool() const { return h != nullptr; }
};

struct BCryptAlgGuard {
    BCRYPT_ALG_HANDLE h = nullptr;
    ~BCryptAlgGuard() {
        if (h) BCryptCloseAlgorithmProvider(h, 0);
    }
    BCryptAlgGuard() = default;
    BCryptAlgGuard(const BCryptAlgGuard&) = delete;
    BCryptAlgGuard& operator=(const BCryptAlgGuard&) = delete;
};

struct BCryptHashGuard {
    BCRYPT_HASH_HANDLE h = nullptr;
    ~BCryptHashGuard() {
        if (h) BCryptDestroyHash(h);
    }
    BCryptHashGuard() = default;
    BCryptHashGuard(const BCryptHashGuard&) = delete;
    BCryptHashGuard& operator=(const BCryptHashGuard&) = delete;
};

struct WinHandleGuard {
    HANDLE h = nullptr;
    WinHandleGuard() = default;
    explicit WinHandleGuard(HANDLE handle) : h(handle) {}
    ~WinHandleGuard() {
        if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h);
    }
    WinHandleGuard(const WinHandleGuard&) = delete;
    WinHandleGuard& operator=(const WinHandleGuard&) = delete;
};

// ============================================================================
// String Helpers
// ============================================================================

std::string_view trim_sv(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) {
        s.remove_prefix(1);
    }
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) {
        s.remove_suffix(1);
    }
    return s;
}

std::string to_lower_ascii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

bool ends_with_ci(std::string_view s, std::string_view suffix) {
    if (s.size() < suffix.size()) return false;
    const size_t offset = s.size() - suffix.size();
    for (size_t i = 0; i < suffix.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(s[offset + i])) !=
            std::tolower(static_cast<unsigned char>(suffix[i]))) {
            return false;
        }
    }
    return true;
}

bool equals_ci(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

bool is_hex_64(std::string_view s) {
    if (s.size() != 64) return false;
    for (char c : s) {
        if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    }
    return true;
}

std::string_view basename_sv(std::string_view path) {
    const size_t pos = path.find_last_of("/\\");
    if (pos == std::string_view::npos) return path;
    return path.substr(pos + 1);
}

std::wstring ps_escape_single_quoted(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size() + 8);
    for (wchar_t c : s) {
        if (c == L'\'') out.append(L"''");
        else out.push_back(c);
    }
    return out;
}

// ============================================================================
// Minimal Zero-Dependency JSON Parser (for GitHub Releases API)
// ============================================================================

struct JsonVal;
using JsonObj = std::map<std::string, JsonVal, std::less<>>;
using JsonArr = std::vector<JsonVal>;

struct JsonVal {
    std::variant<std::nullptr_t, bool, double, std::string, JsonArr, JsonObj> data = nullptr;

    const JsonObj* as_obj() const { return std::get_if<JsonObj>(&data); }
    const JsonArr* as_arr() const { return std::get_if<JsonArr>(&data); }

    const JsonVal* get(std::string_view key) const {
        if (const auto* o = as_obj()) {
            auto it = o->find(key);
            if (it != o->end()) return &it->second;
        }
        return nullptr;
    }

    std::string str() const {
        if (const auto* s = std::get_if<std::string>(&data)) return *s;
        return {};
    }
};

class JsonParser {
public:
    explicit JsonParser(std::string_view src) : src_(src) {}

    bool parse(JsonVal& out) {
        skip_ws();
        if (pos_ == 0 && src_.size() >= 3 &&
            static_cast<unsigned char>(src_[0]) == 0xEF &&
            static_cast<unsigned char>(src_[1]) == 0xBB &&
            static_cast<unsigned char>(src_[2]) == 0xBF) {
            pos_ = 3;
            skip_ws();
        }
        return parse_value(out, 0);
    }

private:
    static constexpr int kMaxDepth = 32;
    std::string_view src_;
    size_t pos_ = 0;

    void skip_ws() {
        while (pos_ < src_.size()) {
            const char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool parse_value(JsonVal& out, int depth) {
        if (depth > kMaxDepth) return false;
        skip_ws();
        if (pos_ >= src_.size()) return false;
        const char c = src_[pos_];
        if (c == '{') return parse_object(out, depth + 1);
        if (c == '[') return parse_array(out, depth + 1);
        if (c == '"') {
            std::string s;
            if (!parse_string(s)) return false;
            out.data = std::move(s);
            return true;
        }
        if (c == 't' && src_.substr(pos_, 4) == "true") {
            pos_ += 4;
            out.data = true;
            return true;
        }
        if (c == 'f' && src_.substr(pos_, 5) == "false") {
            pos_ += 5;
            out.data = false;
            return true;
        }
        if (c == 'n' && src_.substr(pos_, 4) == "null") {
            pos_ += 4;
            out.data = nullptr;
            return true;
        }
        return parse_number(out);
    }

    bool parse_object(JsonVal& out, int depth) {
        ++pos_;  // '{'
        JsonObj obj;
        skip_ws();
        if (pos_ < src_.size() && src_[pos_] == '}') {
            ++pos_;
            out.data = std::move(obj);
            return true;
        }
        while (pos_ < src_.size()) {
            skip_ws();
            std::string key;
            if (!parse_string(key)) return false;
            skip_ws();
            if (pos_ >= src_.size() || src_[pos_] != ':') return false;
            ++pos_;
            JsonVal val;
            if (!parse_value(val, depth)) return false;
            obj[std::move(key)] = std::move(val);
            skip_ws();
            if (pos_ < src_.size() && src_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < src_.size() && src_[pos_] == '}') {
                ++pos_;
                out.data = std::move(obj);
                return true;
            }
            return false;
        }
        return false;
    }

    bool parse_array(JsonVal& out, int depth) {
        ++pos_;  // '['
        JsonArr arr;
        skip_ws();
        if (pos_ < src_.size() && src_[pos_] == ']') {
            ++pos_;
            out.data = std::move(arr);
            return true;
        }
        while (pos_ < src_.size()) {
            JsonVal val;
            if (!parse_value(val, depth)) return false;
            arr.push_back(std::move(val));
            skip_ws();
            if (pos_ < src_.size() && src_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < src_.size() && src_[pos_] == ']') {
                ++pos_;
                out.data = std::move(arr);
                return true;
            }
            return false;
        }
        return false;
    }

    static void append_utf8(std::string& out, uint32_t cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0x10FFFF) {
            out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    bool parse_hex4(uint32_t& out) {
        if (pos_ + 4 > src_.size()) return false;
        uint32_t val = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = src_[pos_++];
            val <<= 4;
            if (c >= '0' && c <= '9') val |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') val |= static_cast<uint32_t>(10 + c - 'a');
            else if (c >= 'A' && c <= 'F') val |= static_cast<uint32_t>(10 + c - 'A');
            else return false;
        }
        out = val;
        return true;
    }

    bool parse_string(std::string& out) {
        if (pos_ >= src_.size() || src_[pos_] != '"') return false;
        ++pos_;
        out.clear();
        while (pos_ < src_.size()) {
            const char c = src_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= src_.size()) return false;
                const char esc = src_[pos_++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        uint32_t u1 = 0;
                        if (!parse_hex4(u1)) return false;
                        if (u1 >= 0xD800 && u1 <= 0xDBFF &&
                            pos_ + 2 <= src_.size() &&
                            src_[pos_] == '\\' && src_[pos_ + 1] == 'u') {
                            pos_ += 2;
                            uint32_t u2 = 0;
                            if (!parse_hex4(u2)) return false;
                            if (u2 >= 0xDC00 && u2 <= 0xDFFF) {
                                const uint32_t cp = 0x10000u + (((u1 - 0xD800u) << 10) | (u2 - 0xDC00u));
                                append_utf8(out, cp);
                                break;
                            }
                        }
                        append_utf8(out, u1);
                        break;
                    }
                    default:
                        return false;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool parse_number(JsonVal& out) {
        const size_t start = pos_;
        if (pos_ < src_.size() && src_[pos_] == '-') ++pos_;
        bool has_digits = false;
        while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            has_digits = true;
            ++pos_;
        }
        if (!has_digits) return false;
        if (pos_ < src_.size() && src_[pos_] == '.') {
            ++pos_;
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                ++pos_;
            }
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                ++pos_;
            }
        }
        double val = 0.0;
        const auto res = std::from_chars(src_.data() + start, src_.data() + pos_, val);
        if (res.ec != std::errc()) return false;
        out.data = val;
        return true;
    }
};

// ============================================================================
// SemVer Parsing Helpers
// ============================================================================

struct SemVer {
    int major = 0;
    int minor = 0;
    int patch = 0;
    std::string prerelease;
};

int parse_nonneg_int(std::string_view s) {
    int val = 0;
    const auto res = std::from_chars(s.data(), s.data() + s.size(), val);
    if (res.ec != std::errc() || val < 0) return 0;
    return val;
}

SemVer parse_semver(std::string_view raw) {
    SemVer v;
    std::string_view s = trim_sv(raw);
    if (!s.empty() && (s.front() == 'v' || s.front() == 'V')) {
        s.remove_prefix(1);
    }
    const size_t plus = s.find('+');
    if (plus != std::string_view::npos) {
        s = s.substr(0, plus);
    }
    const size_t dash = s.find('-');
    if (dash != std::string_view::npos) {
        v.prerelease = std::string(s.substr(dash + 1));
        s = s.substr(0, dash);
    }
    const size_t dot1 = s.find('.');
    if (dot1 == std::string_view::npos) {
        v.major = parse_nonneg_int(s);
        return v;
    }
    v.major = parse_nonneg_int(s.substr(0, dot1));
    const std::string_view rest = s.substr(dot1 + 1);
    const size_t dot2 = rest.find('.');
    if (dot2 == std::string_view::npos) {
        v.minor = parse_nonneg_int(rest);
        return v;
    }
    v.minor = parse_nonneg_int(rest.substr(0, dot2));
    v.patch = parse_nonneg_int(rest.substr(dot2 + 1));
    return v;
}

bool is_all_digits(std::string_view s) {
    if (s.empty()) return false;
    for (char c : s) {
        if (!std::isdigit(static_cast<unsigned char>(c))) return false;
    }
    return true;
}

int compare_prerelease(std::string_view a, std::string_view b) {
    if (a.empty() && b.empty()) return 0;
    if (a.empty()) return 1;   // stable > prerelease
    if (b.empty()) return -1;  // prerelease < stable

    size_t pa = 0;
    size_t pb = 0;
    while (pa < a.size() || pb < b.size()) {
        if (pa >= a.size()) return -1;
        if (pb >= b.size()) return 1;

        const size_t na = a.find('.', pa);
        const size_t nb = b.find('.', pb);
        const std::string_view ia = (na == std::string_view::npos) ? a.substr(pa) : a.substr(pa, na - pa);
        const std::string_view ib = (nb == std::string_view::npos) ? b.substr(pb) : b.substr(pb, nb - pb);

        const bool da = is_all_digits(ia);
        const bool db = is_all_digits(ib);
        if (da && db) {
            const int va = parse_nonneg_int(ia);
            const int vb = parse_nonneg_int(ib);
            if (va != vb) return va < vb ? -1 : 1;
        } else if (da != db) {
            return da ? -1 : 1;  // numeric < alphanumeric per SemVer 2.0.0
        } else {
            const int cmp = ia.compare(ib);
            if (cmp != 0) return cmp < 0 ? -1 : 1;
        }

        pa = (na == std::string_view::npos) ? a.size() : na + 1;
        pb = (nb == std::string_view::npos) ? b.size() : nb + 1;
    }
    return 0;
}

// ============================================================================
// WinHTTP Helpers (HTTPS-only, Automatic System Proxy)
// ============================================================================

struct CrackedUrl {
    std::wstring host;
    std::wstring path_and_query;
    INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
};

bool crack_https_url(std::string_view url_utf8, CrackedUrl& out, std::string& out_error) {
    if (url_utf8.empty()) {
        out_error = "Empty URL";
        return false;
    }
    const std::wstring url_w = I18n::utf8_to_wide(std::string(url_utf8));
    URL_COMPONENTSW uc{};
    uc.dwStructSize = sizeof(uc);
    uc.dwSchemeLength = static_cast<DWORD>(-1);
    uc.dwHostNameLength = static_cast<DWORD>(-1);
    uc.dwUrlPathLength = static_cast<DWORD>(-1);
    uc.dwExtraInfoLength = static_cast<DWORD>(-1);

    if (!WinHttpCrackUrl(url_w.c_str(), static_cast<DWORD>(url_w.size()), 0, &uc)) {
        out_error = "Invalid URL";
        return false;
    }
    if (uc.nScheme != INTERNET_SCHEME_HTTPS) {
        out_error = "Only HTTPS URLs are permitted";
        return false;
    }
    if (!uc.lpszHostName || uc.dwHostNameLength == 0) {
        out_error = "Missing URL host";
        return false;
    }
    out.host.assign(uc.lpszHostName, uc.dwHostNameLength);
    out.port = uc.nPort ? uc.nPort : INTERNET_DEFAULT_HTTPS_PORT;
    if (uc.lpszUrlPath && uc.dwUrlPathLength > 0) {
        out.path_and_query.assign(uc.lpszUrlPath, uc.dwUrlPathLength);
    } else {
        out.path_and_query = L"/";
    }
    if (uc.lpszExtraInfo && uc.dwExtraInfoLength > 0) {
        out.path_and_query.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);
    }
    return true;
}

WinHttpHandle open_winhttp_session() {
    HINTERNET h = WinHttpOpen(
        L"MercyKPS-Updater/1.0",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0);
    if (!h) {
        h = WinHttpOpen(
            L"MercyKPS-Updater/1.0",
            WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
            WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS,
            0);
    }
    if (h) {
        WinHttpSetTimeouts(h, 10000, 15000, 15000, 30000);
        DWORD redirect_policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
        WinHttpSetOption(h, WINHTTP_OPTION_REDIRECT_POLICY, &redirect_policy, sizeof(redirect_policy));
    }
    return WinHttpHandle(h);
}

bool http_get_to_string(std::string_view url,
                        const wchar_t* extra_headers,
                        std::string& out_body,
                        std::string& out_error,
                        const std::atomic<bool>* cancel_flag = nullptr) {
    out_body.clear();
    CrackedUrl cracked;
    if (!crack_https_url(url, cracked, out_error)) {
        return false;
    }

    WinHttpHandle session = open_winhttp_session();
    if (!session) {
        out_error = "WinHttpOpen failed (" + std::to_string(GetLastError()) + ")";
        return false;
    }

    WinHttpHandle conn(WinHttpConnect(session.h, cracked.host.c_str(), cracked.port, 0));
    if (!conn) {
        out_error = "WinHttpConnect failed (" + std::to_string(GetLastError()) + ")";
        return false;
    }

    WinHttpHandle req(WinHttpOpenRequest(
        conn.h,
        L"GET",
        cracked.path_and_query.c_str(),
        nullptr,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        WINHTTP_FLAG_SECURE));
    if (!req) {
        out_error = "WinHttpOpenRequest failed (" + std::to_string(GetLastError()) + ")";
        return false;
    }

    if (extra_headers && extra_headers[0] != L'\0') {
        WinHttpAddRequestHeaders(req.h, extra_headers, static_cast<DWORD>(-1),
                                 WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
    }

    if (!WinHttpSendRequest(req.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
        out_error = "WinHttpSendRequest failed (" + std::to_string(GetLastError()) + ")";
        return false;
    }
    if (!WinHttpReceiveResponse(req.h, nullptr)) {
        out_error = "WinHttpReceiveResponse failed (" + std::to_string(GetLastError()) + ")";
        return false;
    }

    DWORD status_code = 0;
    DWORD status_size = sizeof(status_code);
    if (!WinHttpQueryHeaders(req.h,
                             WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX,
                             &status_code, &status_size, WINHTTP_NO_HEADER_INDEX)) {
        out_error = "Failed to query HTTP status code";
        return false;
    }
    if (status_code < 200 || status_code >= 300) {
        out_error = "HTTP " + std::to_string(status_code);
        return false;
    }

    constexpr size_t kMaxMemoryBody = 4 * 1024 * 1024;
    std::array<char, 16384> buf{};
    for (;;) {
        if (cancel_flag && cancel_flag->load()) {
            out_error = "Cancelled";
            return false;
        }
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(req.h, &avail)) {
            out_error = "WinHttpQueryDataAvailable failed (" + std::to_string(GetLastError()) + ")";
            return false;
        }
        if (avail == 0) break;
        const DWORD to_read = static_cast<DWORD>(std::min<size_t>(avail, buf.size()));
        DWORD bytes_read = 0;
        if (!WinHttpReadData(req.h, buf.data(), to_read, &bytes_read)) {
            out_error = "WinHttpReadData failed (" + std::to_string(GetLastError()) + ")";
            return false;
        }
        if (bytes_read == 0) break;
        if (out_body.size() + bytes_read > kMaxMemoryBody) {
            out_error = "Response exceeded maximum allowed size";
            return false;
        }
        out_body.append(buf.data(), bytes_read);
    }
    return true;
}

bool http_download_to_file(std::string_view url,
                           const std::filesystem::path& dest_path,
                           const std::atomic<bool>& cancel_flag,
                           const std::function<void(uint64_t downloaded, uint64_t total)>& on_bytes,
                           std::string& out_error) {
    CrackedUrl cracked;
    if (!crack_https_url(url, cracked, out_error)) {
        return false;
    }

    WinHttpHandle session = open_winhttp_session();
    if (!session) {
        out_error = "WinHttpOpen failed (" + std::to_string(GetLastError()) + ")";
        return false;
    }

    WinHttpHandle conn(WinHttpConnect(session.h, cracked.host.c_str(), cracked.port, 0));
    if (!conn) {
        out_error = "WinHttpConnect failed (" + std::to_string(GetLastError()) + ")";
        return false;
    }

    WinHttpHandle req(WinHttpOpenRequest(
        conn.h,
        L"GET",
        cracked.path_and_query.c_str(),
        nullptr,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        WINHTTP_FLAG_SECURE));
    if (!req) {
        out_error = "WinHttpOpenRequest failed (" + std::to_string(GetLastError()) + ")";
        return false;
    }

    if (!WinHttpSendRequest(req.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
        out_error = "WinHttpSendRequest failed (" + std::to_string(GetLastError()) + ")";
        return false;
    }
    if (!WinHttpReceiveResponse(req.h, nullptr)) {
        out_error = "WinHttpReceiveResponse failed (" + std::to_string(GetLastError()) + ")";
        return false;
    }

    DWORD status_code = 0;
    DWORD status_size = sizeof(status_code);
    if (!WinHttpQueryHeaders(req.h,
                             WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX,
                             &status_code, &status_size, WINHTTP_NO_HEADER_INDEX)) {
        out_error = "Failed to query HTTP status code";
        return false;
    }
    if (status_code < 200 || status_code >= 300) {
        out_error = "HTTP " + std::to_string(status_code);
        return false;
    }

    uint64_t content_length = 0;
    wchar_t cl_buf[64]{};
    DWORD cl_size = sizeof(cl_buf);
    if (WinHttpQueryHeaders(req.h, WINHTTP_QUERY_CONTENT_LENGTH,
                            WINHTTP_HEADER_NAME_BY_INDEX, cl_buf, &cl_size,
                            WINHTTP_NO_HEADER_INDEX)) {
        const std::string cl_utf8 = I18n::wide_to_utf8(cl_buf);
        uint64_t parsed = 0;
        const auto res = std::from_chars(cl_utf8.data(), cl_utf8.data() + cl_utf8.size(), parsed);
        if (res.ec == std::errc()) {
            content_length = parsed;
        }
    }

    std::ofstream ofs(dest_path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        out_error = "Failed to create download file";
        return false;
    }

    uint64_t downloaded = 0;
    std::array<char, 32768> buf{};
    for (;;) {
        if (cancel_flag.load()) {
            ofs.close();
            std::error_code ec;
            std::filesystem::remove(dest_path, ec);
            out_error = "Cancelled";
            return false;
        }
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(req.h, &avail)) {
            out_error = "WinHttpQueryDataAvailable failed (" + std::to_string(GetLastError()) + ")";
            return false;
        }
        if (avail == 0) break;
        const DWORD to_read = static_cast<DWORD>(std::min<size_t>(avail, buf.size()));
        DWORD bytes_read = 0;
        if (!WinHttpReadData(req.h, buf.data(), to_read, &bytes_read)) {
            out_error = "WinHttpReadData failed (" + std::to_string(GetLastError()) + ")";
            return false;
        }
        if (bytes_read == 0) break;
        ofs.write(buf.data(), static_cast<std::streamsize>(bytes_read));
        if (!ofs.good()) {
            out_error = "Failed to write downloaded data";
            return false;
        }
        downloaded += bytes_read;
        if (on_bytes) {
            on_bytes(downloaded, content_length);
        }
    }

    ofs.flush();
    if (!ofs.good()) {
        out_error = "Failed to flush downloaded file";
        return false;
    }
    return true;
}

std::filesystem::path get_temp_staging_dir() {
    wchar_t temp_buf[MAX_PATH + 1]{};
    const DWORD len = GetTempPathW(MAX_PATH, temp_buf);
    if (len == 0 || len > MAX_PATH) {
        return {};
    }
    return std::filesystem::path(temp_buf) / L"MercyKPS_update";
}

bool extract_zip_powershell(const std::filesystem::path& zip_path,
                            const std::filesystem::path& dest_dir,
                            const std::atomic<bool>& cancel_flag,
                            std::string& out_error) {
    const std::wstring zip_esc = ps_escape_single_quoted(zip_path.wstring());
    const std::wstring dest_esc = ps_escape_single_quoted(dest_dir.wstring());
    std::wstring cmd =
        L"powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command "
        L"\"Expand-Archive -LiteralPath '" + zip_esc +
        L"' -DestinationPath '" + dest_esc + L"' -Force\"";

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        out_error = "Failed to launch PowerShell Expand-Archive (" + std::to_string(GetLastError()) + ")";
        return false;
    }
    WinHandleGuard proc_guard(pi.hProcess);
    WinHandleGuard thread_guard(pi.hThread);

    for (;;) {
        const DWORD wait_rc = WaitForSingleObject(proc_guard.h, 100);
        if (wait_rc == WAIT_OBJECT_0) break;
        if (wait_rc != WAIT_TIMEOUT) {
            out_error = "Failed waiting for archive extraction";
            return false;
        }
        if (cancel_flag.load()) {
            TerminateProcess(proc_guard.h, 1);
            out_error = "Cancelled";
            return false;
        }
    }

    DWORD exit_code = 1;
    if (!GetExitCodeProcess(proc_guard.h, &exit_code) || exit_code != 0) {
        out_error = "Archive extraction failed (exit code " + std::to_string(exit_code) + ")";
        return false;
    }
    return true;
}

std::filesystem::path find_extracted_exe(const std::filesystem::path& extracted_dir) {
    std::error_code ec;
    const std::filesystem::path direct = extracted_dir / L"MercyKPS.exe";
    if (std::filesystem::is_regular_file(direct, ec) && std::filesystem::file_size(direct, ec) > 0) {
        return direct;
    }
    for (auto it = std::filesystem::recursive_directory_iterator(
             extracted_dir, std::filesystem::directory_options::skip_permission_denied, ec);
         !ec && it != std::filesystem::recursive_directory_iterator();
         it.increment(ec)) {
        if (it.depth() > 2) {
            it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(ec)) continue;
        const std::string name = I18n::wide_to_utf8(it->path().filename().wstring());
        if (equals_ci(name, "MercyKPS.exe") && std::filesystem::file_size(it->path(), ec) > 0) {
            return it->path();
        }
    }
    return {};
}

}  // namespace

// ============================================================================
// Public API
// ============================================================================

int compare_semver(std::string_view a, std::string_view b) {
    const SemVer va = parse_semver(a);
    const SemVer vb = parse_semver(b);
    if (va.major != vb.major) return va.major < vb.major ? -1 : 1;
    if (va.minor != vb.minor) return va.minor < vb.minor ? -1 : 1;
    if (va.patch != vb.patch) return va.patch < vb.patch ? -1 : 1;
    return compare_prerelease(va.prerelease, vb.prerelease);
}

bool parse_sha256_for_file(std::string_view sums_text, std::string_view filename, std::string& out_hex) {
    out_hex.clear();
    const std::string_view target_base = basename_sv(trim_sv(filename));
    if (target_base.empty()) return false;

    size_t pos = 0;
    while (pos < sums_text.size()) {
        size_t eol = sums_text.find('\n', pos);
        if (eol == std::string_view::npos) eol = sums_text.size();
        std::string_view line = trim_sv(sums_text.substr(pos, eol - pos));
        pos = (eol < sums_text.size()) ? eol + 1 : sums_text.size();

        if (line.empty() || line.front() == '#') continue;

        size_t sep = 0;
        while (sep < line.size() && !std::isspace(static_cast<unsigned char>(line[sep]))) {
            ++sep;
        }
        const std::string_view hash_tok = line.substr(0, sep);
        if (!is_hex_64(hash_tok)) continue;

        std::string_view file_tok = trim_sv(line.substr(sep));
        if (!file_tok.empty() && file_tok.front() == '*') {
            file_tok.remove_prefix(1);
            file_tok = trim_sv(file_tok);
        }
        if (file_tok.empty()) continue;

        if (equals_ci(file_tok, filename) || equals_ci(basename_sv(file_tok), target_base)) {
            out_hex = to_lower_ascii(hash_tok);
            return true;
        }
    }
    return false;
}

std::string compute_file_sha256_hex(const std::filesystem::path& file_path) {
    std::ifstream ifs(file_path, std::ios::binary);
    if (!ifs.is_open()) {
        log_error("updater", "compute_file_sha256_hex: unable to open file");
        return {};
    }

    BCryptAlgGuard alg;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&alg.h, BCRYPT_SHA256_ALGORITHM, nullptr, 0))) {
        log_error("updater", "BCryptOpenAlgorithmProvider(SHA256) failed");
        return {};
    }

    DWORD cb_hash_obj = 0;
    DWORD cb_data = 0;
    if (!BCRYPT_SUCCESS(BCryptGetProperty(
            alg.h, BCRYPT_OBJECT_LENGTH,
            reinterpret_cast<PUCHAR>(&cb_hash_obj), sizeof(cb_hash_obj), &cb_data, 0))) {
        log_error("updater", "BCryptGetProperty(OBJECT_LENGTH) failed");
        return {};
    }

    DWORD cb_hash = 0;
    if (!BCRYPT_SUCCESS(BCryptGetProperty(
            alg.h, BCRYPT_HASH_LENGTH,
            reinterpret_cast<PUCHAR>(&cb_hash), sizeof(cb_hash), &cb_data, 0)) ||
        cb_hash != 32) {
        log_error("updater", "BCryptGetProperty(HASH_LENGTH) failed");
        return {};
    }

    std::vector<UCHAR> hash_obj(cb_hash_obj);
    BCryptHashGuard hash;
    if (!BCRYPT_SUCCESS(BCryptCreateHash(
            alg.h, &hash.h, hash_obj.data(), cb_hash_obj, nullptr, 0, 0))) {
        log_error("updater", "BCryptCreateHash failed");
        return {};
    }

    std::array<char, 65536> buf{};
    while (ifs.good()) {
        ifs.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        const std::streamsize n = ifs.gcount();
        if (n > 0) {
            if (!BCRYPT_SUCCESS(BCryptHashData(
                    hash.h, reinterpret_cast<PUCHAR>(buf.data()), static_cast<ULONG>(n), 0))) {
                log_error("updater", "BCryptHashData failed");
                return {};
            }
        }
    }
    if (ifs.bad()) {
        log_error("updater", "File read error during SHA-256 computation");
        return {};
    }

    std::array<UCHAR, 32> digest{};
    if (!BCRYPT_SUCCESS(BCryptFinishHash(hash.h, digest.data(), cb_hash, 0))) {
        log_error("updater", "BCryptFinishHash failed");
        return {};
    }

    static constexpr char kHex[] = "0123456789abcdef";
    std::string hex;
    hex.reserve(64);
    for (UCHAR b : digest) {
        hex.push_back(kHex[(b >> 4) & 0x0F]);
        hex.push_back(kHex[b & 0x0F]);
    }
    return hex;
}

UpdateCheckResult check_latest_release(std::string_view current_version,
                                       std::string_view repo) {
    UpdateCheckResult result;
    const std::string api_url = "https://api.github.com/repos/" + std::string(repo) + "/releases/latest";
    std::string body;
    std::string err;
    constexpr const wchar_t* kApiHeaders =
        L"Accept: application/vnd.github+json\r\n"
        L"X-GitHub-Api-Version: 2022-11-28\r\n";

    if (!http_get_to_string(api_url, kApiHeaders, body, err)) {
        result.error = err;
        log_warn("updater", "check_latest_release request failed: " + err);
        return result;
    }

    JsonVal root;
    JsonParser parser(body);
    if (!parser.parse(root) || !root.as_obj()) {
        result.error = "Invalid GitHub release JSON";
        log_warn("updater", result.error);
        return result;
    }

    ReleaseInfo info;
    if (const auto* tag = root.get("tag_name")) {
        info.tag = tag->str();
    }
    if (info.tag.empty()) {
        result.error = "Release metadata missing tag_name";
        return result;
    }

    info.version = info.tag;
    if (!info.version.empty() && (info.version.front() == 'v' || info.version.front() == 'V')) {
        info.version.erase(info.version.begin());
    }
    if (const auto* html = root.get("html_url")) {
        info.html_url = html->str();
    }
    if (const auto* notes = root.get("body")) {
        info.notes = notes->str();
    }

    if (const auto* assets_val = root.get("assets")) {
        if (const auto* assets = assets_val->as_arr()) {
            for (const auto& item : *assets) {
                const auto* name_v = item.get("name");
                const auto* url_v = item.get("browser_download_url");
                if (!name_v || !url_v) continue;
                const std::string name = name_v->str();
                const std::string dl_url = url_v->str();
                if (ends_with_ci(name, "_windows_x64_portable.zip")) {
                    info.zip_name = name;
                    info.zip_url = dl_url;
                } else if (equals_ci(name, "SHA256SUMS.txt")) {
                    info.sha256_url = dl_url;
                }
            }
        }
    }

    result.ok = true;
    result.has_update = (compare_semver(info.version, current_version) > 0);
    result.release = std::move(info);
    log_info("updater", "Latest release " + result.release.tag +
                        (result.has_update ? " (update available)" : " (up to date)"));
    return result;
}

bool download_and_apply_update(const ReleaseInfo& info,
                               const std::filesystem::path& app_dir,
                               const std::atomic<bool>& cancel_flag,
                               std::function<void(int pct, const std::wstring& status)> on_progress,
                               std::string& out_error) {
    out_error.clear();
    auto report = [&](int pct, const std::wstring& status) {
        if (on_progress) on_progress(std::clamp(pct, 0, 100), status);
    };

    if (info.zip_url.empty() || info.zip_name.empty()) {
        out_error = "Release package URL is missing";
        return false;
    }
    if (info.sha256_url.empty()) {
        out_error = "SHA256SUMS.txt URL is missing (fail-closed)";
        return false;
    }

    CrackedUrl tmp_check;
    if (!crack_https_url(info.zip_url, tmp_check, out_error)) return false;
    if (!crack_https_url(info.sha256_url, tmp_check, out_error)) return false;

    const std::string safe_zip_name(basename_sv(info.zip_name));
    if (safe_zip_name.empty() || safe_zip_name == "." || safe_zip_name == "..") {
        out_error = "Invalid release package filename";
        return false;
    }

    const std::filesystem::path staging_dir = get_temp_staging_dir();
    if (staging_dir.empty()) {
        out_error = "Unable to resolve TEMP directory";
        return false;
    }

    std::error_code ec;
    std::filesystem::remove_all(staging_dir, ec);
    ec.clear();
    if (!std::filesystem::create_directories(staging_dir, ec) && ec) {
        out_error = "Failed to create update staging directory";
        return false;
    }

    const std::filesystem::path zip_path = staging_dir / I18n::utf8_to_wide(safe_zip_name);
    const std::wstring dl_status = I18n::w("update_downloading");
    report(2, dl_status);

    if (!http_download_to_file(
            info.zip_url, zip_path, cancel_flag,
            [&](uint64_t done_bytes, uint64_t total_bytes) {
                int pct = 20;
                if (total_bytes > 0) {
                    pct = 2 + static_cast<int>((done_bytes * 78ULL) / total_bytes);
                }
                report(std::clamp(pct, 2, 80), dl_status);
            },
            out_error)) {
        log_warn("updater", "ZIP download failed: " + out_error);
        return false;
    }

    if (cancel_flag.load()) {
        out_error = "Cancelled";
        return false;
    }

    // Fail-closed SHA-256 verification
    report(82, I18n::w("update_verifying"));
    std::string sums_text;
    if (!http_get_to_string(info.sha256_url, nullptr, sums_text, out_error, &cancel_flag)) {
        std::filesystem::remove(zip_path, ec);
        log_warn("updater", "SHA256SUMS.txt download failed: " + out_error);
        return false;
    }

    std::string expected_hex;
    if (!parse_sha256_for_file(sums_text, safe_zip_name, expected_hex)) {
        std::filesystem::remove(zip_path, ec);
        out_error = "SHA-256 entry not found for " + safe_zip_name;
        log_error("updater", out_error);
        return false;
    }

    const std::string actual_hex = compute_file_sha256_hex(zip_path);
    if (actual_hex.empty() || !equals_ci(actual_hex, expected_hex)) {
        std::filesystem::remove(zip_path, ec);
        out_error = "SHA-256 verification mismatch";
        log_error("updater", "SHA-256 mismatch: expected=" + expected_hex + " actual=" + actual_hex);
        return false;
    }
    log_info("updater", "SHA-256 verified OK for " + safe_zip_name);

    if (cancel_flag.load()) {
        out_error = "Cancelled";
        return false;
    }

    // Extract ZIP via PowerShell Expand-Archive
    report(90, I18n::w("update_installing"));
    const std::filesystem::path extracted_dir = staging_dir / L"extracted";
    std::filesystem::create_directories(extracted_dir, ec);
    if (!extract_zip_powershell(zip_path, extracted_dir, cancel_flag, out_error)) {
        log_error("updater", out_error);
        return false;
    }

    const std::filesystem::path new_exe = find_extracted_exe(extracted_dir);
    if (new_exe.empty()) {
        out_error = "Extracted archive does not contain a valid MercyKPS.exe";
        log_error("updater", out_error);
        return false;
    }

    // Write detached UTF-8 replacement script
    const std::filesystem::path dst_exe = app_dir / L"MercyKPS.exe";
    const std::filesystem::path bak_exe = app_dir / L"MercyKPS.exe.bak";
    const std::filesystem::path script_path = staging_dir / L"apply_update.cmd";
    const DWORD pid = GetCurrentProcessId();

    std::string script;
    script += "@echo off\r\n";
    script += "chcp 65001 >nul\r\n";
    script += "set \"PID=" + std::to_string(pid) + "\"\r\n";
    script += "set \"SRC=" + I18n::wide_to_utf8(new_exe.wstring()) + "\"\r\n";
    script += "set \"DST=" + I18n::wide_to_utf8(dst_exe.wstring()) + "\"\r\n";
    script += "set \"BAK=" + I18n::wide_to_utf8(bak_exe.wstring()) + "\"\r\n";
    script += "set \"STAGING=" + I18n::wide_to_utf8(staging_dir.wstring()) + "\"\r\n";
    script += "set /a TRIES=0\r\n";
    script += ":wait_loop\r\n";
    script += "tasklist /FI \"PID eq %PID%\" 2>nul | find \"%PID%\" >nul\r\n";
    script += "if not errorlevel 1 (\r\n";
    script += "  set /a TRIES+=1\r\n";
    script += "  if %TRIES% GEQ 60 goto do_copy\r\n";
    script += "  timeout /t 1 /nobreak >nul\r\n";
    script += "  goto wait_loop\r\n";
    script += ")\r\n";
    script += ":do_copy\r\n";
    script += "if exist \"%BAK%\" del /f /q \"%BAK%\" >nul 2>&1\r\n";
    script += "if exist \"%DST%\" move /y \"%DST%\" \"%BAK%\" >nul 2>&1\r\n";
    script += "copy /y \"%SRC%\" \"%DST%\" >nul 2>&1\r\n";
    script += "if errorlevel 1 (\r\n";
    script += "  if exist \"%BAK%\" move /y \"%BAK%\" \"%DST%\" >nul 2>&1\r\n";
    script += "  exit /b 1\r\n";
    script += ")\r\n";
    script += "start \"\" \"%DST%\"\r\n";
    script += "timeout /t 2 /nobreak >nul\r\n";
    script += "rmdir /s /q \"%STAGING%\" >nul 2>&1\r\n";
    script += "exit /b 0\r\n";

    {
        std::ofstream sf(script_path, std::ios::binary | std::ios::trunc);
        if (!sf.is_open()) {
            out_error = "Failed to write update helper script";
            log_error("updater", out_error);
            return false;
        }
        sf.write(script.data(), static_cast<std::streamsize>(script.size()));
        sf.flush();
        if (!sf.good()) {
            out_error = "Failed to flush update helper script";
            log_error("updater", out_error);
            return false;
        }
    }

    std::wstring cmd_line = L"cmd.exe /c \"" + script_path.wstring() + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd_line.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW | DETACHED_PROCESS, nullptr, nullptr, &si, &pi)) {
        out_error = "Failed to launch update helper (" + std::to_string(GetLastError()) + ")";
        log_error("updater", out_error);
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    report(100, I18n::w("update_installing"));
    log_info("updater", "Update helper launched cleanly; ready for app exit");
    return true;
}

}  // namespace mercy
