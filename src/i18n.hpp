#pragma once

#include <string>

namespace mercy {

class I18n {
public:
    static void set_language(const std::string& lang);
    static const std::string& language();
    static bool is_zh();
    static const std::wstring& w(const char* key);
    static std::wstring utf8_to_wide(const std::string& s);
    static std::string wide_to_utf8(const std::wstring& w);

private:
    static std::string lang_;
};

}  // namespace mercy
