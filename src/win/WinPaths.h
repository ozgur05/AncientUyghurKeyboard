// WinPaths.h — shared Win32 UTF-8/UTF-16, long-path, data-root, and font helpers.
//
// Centralizes path resolution across the tray app, Layout Designer, and TSF DLL
// so all three frontends honor portable.ini, handle paths > MAX_PATH, support
// non-ASCII user profiles, and load bundled Old Uyghur fonts privately.
#pragma once

#include <windows.h>
#include <shlobj.h>
#include <filesystem>
#include <string>
#include <vector>

namespace win {

// Shared window property / IPC names for cross-frontend coordination.
inline constexpr wchar_t kSharedStateName[] = L"Local\\AncientUyghurKeyboard_SharedState_v1";

struct SharedInputState {
    volatile LONG tsfActiveCount;
    volatile LONG tsfFocusedThreadId;
};

inline std::string WideToUtf8(const std::wstring& w)
{
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()),
                                nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()),
                        s.data(), n, nullptr, nullptr);
    return s;
}

inline std::wstring Utf8ToWide(const std::string& s)
{
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()),
                                nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()),
                        w.data(), n);
    return w;
}

// Long-path-safe directory of `hMod` (nullptr => current .exe).
inline std::wstring ModulePath(HMODULE hMod = nullptr)
{
    std::wstring buf(MAX_PATH, L'\0');
    while (true) {
        DWORD len = GetModuleFileNameW(hMod, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0)
            return {};
        if (len < buf.size() - 1) {
            buf.resize(len);
            return buf;
        }
        if (buf.size() >= 32768) {
            buf.resize(len);
            return buf;
        }
        buf.resize(buf.size() * 2, L'\0');
    }
}

inline std::wstring ModuleDir(HMODULE hMod = nullptr)
{
    std::wstring path = ModulePath(hMod);
    size_t slash = path.find_last_of(L"\\/");
    return (slash == std::wstring::npos) ? L"." : path.substr(0, slash);
}

// Per-user %APPDATA%\AncientUyghurKeyboard directory (with safe fallback).
inline std::wstring RoamingAppDataDir(bool ensureExists = false)
{
    wchar_t* raw = nullptr;
    std::wstring base;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &raw)) && raw) {
        base = raw;
        CoTaskMemFree(raw);
    }
    if (base.empty()) {
        const DWORD size = GetEnvironmentVariableW(L"APPDATA", nullptr, 0);
        if (size) {
            std::wstring value(size, L'\0');
            const DWORD len = GetEnvironmentVariableW(L"APPDATA", value.data(), size);
            if (len && len < size) base.assign(value, 0, len);
        }
    }
    if (base.empty())
        base = ModuleDir(nullptr);

    std::wstring dir = base + L"\\AncientUyghurKeyboard";
    if (ensureExists) {
        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(dir), ec);
    }
    return dir;
}

inline bool IsPortableForModule(HMODULE hMod = nullptr)
{
    std::error_code ec;
    return std::filesystem::exists(std::filesystem::path(ModuleDir(hMod)) / L"portable.ini", ec);
}

inline std::wstring ResolveDataRoot(HMODULE hMod = nullptr, bool* outPortable = nullptr)
{
    const bool portable = IsPortableForModule(hMod);
    if (outPortable) *outPortable = portable;
    return portable ? ModuleDir(hMod) : RoamingAppDataDir(false);
}

// Load all bundled *.ttf / *.otf fonts under <ModuleDir>\fonts into this process
// privately (FR_PRIVATE: requires no admin rights and leaves system fonts untouched).
inline std::vector<std::wstring> LoadPrivateBundledFonts(HMODULE hMod = nullptr)
{
    std::vector<std::wstring> loaded;
    std::error_code ec;
    std::filesystem::path fontsDir = std::filesystem::path(ModuleDir(hMod)) / L"fonts";
    if (!std::filesystem::is_directory(fontsDir, ec))
        return loaded;

    for (std::filesystem::directory_iterator it(fontsDir, ec), end; !ec && it != end;
         it.increment(ec)) {
        const auto& entry = *it;
        std::error_code fec;
        if (!entry.is_regular_file(fec) || fec) continue;
        std::wstring ext = entry.path().extension().wstring();
        for (wchar_t& ch : ext) {
            if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
        }
        if (ext == L".ttf" || ext == L".otf") {
            std::wstring full = entry.path().wstring();
            if (AddFontResourceExW(full.c_str(), FR_PRIVATE, nullptr) > 0)
                loaded.push_back(std::move(full));
        }
    }
    return loaded;
}

inline void UnloadPrivateBundledFonts(const std::vector<std::wstring>& loaded)
{
    for (const auto& f : loaded)
        RemoveFontResourceExW(f.c_str(), FR_PRIVATE, nullptr);
}

} // namespace win
