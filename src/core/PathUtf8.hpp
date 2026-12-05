// PathUtf8.hpp — portable UTF-8 <-> std::filesystem::path conversion.
//
// On Windows, std::filesystem::path(const std::string&) interprets narrow
// strings in the process ANSI code page (ACP), which breaks non-ASCII user
// profile paths (Uyghur, Arabic, Persian, Chinese, Cyrillic, etc.) unless the
// host process opts into a UTF-8 activeCodePage manifest. Constructing paths
// via C++20 std::u8string guarantees UTF-8 -> UTF-16 conversion regardless of
// system locale or host process manifest (including inside the TSF DLL).
#pragma once

#include <filesystem>
#include <string>

namespace core {

inline std::filesystem::path pathFromUtf8(const std::string& utf8)
{
    std::u8string u8(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size());
    return std::filesystem::path(u8);
}

inline std::string pathToUtf8(const std::filesystem::path& p)
{
    std::u8string u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

} // namespace core
