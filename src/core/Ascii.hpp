// Ascii.hpp — locale-independent ASCII character classification & case helpers.
//
// Standard <cctype> functions (std::toupper, std::tolower, std::isspace, etc.)
// depend on the active C locale (LC_CTYPE). Inside an in-process COM server
// such as AncientUyghurTsf.dll, the host application may set a Turkish/Azeri
// locale where toupper('i') != 'I', breaking ASCII key-name and token lookups.
// These pure functions operate strictly on ASCII bytes (0x00..0x7F).
#pragma once

#include <string>
#include <string_view>

namespace core::ascii {

constexpr bool isSpace(char c) noexcept
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v';
}

constexpr bool isDigit(char c) noexcept
{
    return c >= '0' && c <= '9';
}

constexpr bool isHexDigit(char c) noexcept
{
    return (c >= '0' && c <= '9') ||
           (c >= 'a' && c <= 'f') ||
           (c >= 'A' && c <= 'F');
}

constexpr char toUpper(char c) noexcept
{
    return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;
}

constexpr char toLower(char c) noexcept
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

inline std::string upper(std::string_view s)
{
    std::string out;
    out.reserve(s.size());
    for (char c : s) out += toUpper(c);
    return out;
}

inline std::string lower(std::string_view s)
{
    std::string out;
    out.reserve(s.size());
    for (char c : s) out += toLower(c);
    return out;
}

inline std::string trim(std::string_view s)
{
    size_t a = 0;
    while (a < s.size() && isSpace(s[a])) ++a;
    if (a == s.size()) return {};
    size_t b = s.size() - 1;
    while (b > a && isSpace(s[b])) --b;
    return std::string(s.substr(a, b - a + 1));
}

inline bool iequals(std::string_view a, std::string_view b) noexcept
{
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (toUpper(a[i]) != toUpper(b[i]))
            return false;
    }
    return true;
}

} // namespace core::ascii
