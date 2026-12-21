#include "Config.h"
#include "win/WinPaths.h"
#include "core/Ascii.hpp"
#include "core/VirtualKeys.hpp"

#include <windows.h>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <utility>

HotkeySpec HotkeySpec::Parse(const std::string& raw)
{
    std::string t = core::ascii::trim(raw);
    if (t.empty())
        return HotkeySpec{}; // default Ctrl+Shift+U

    if (core::ascii::iequals(t, "none") || core::ascii::iequals(t, "off") || t == "0") {
        HotkeySpec off;
        off.enabled = false;
        off.vk = 0;
        off.ctrl = off.shift = off.alt = false;
        return off;
    }

    HotkeySpec spec;
    spec.ctrl = spec.shift = spec.alt = false;
    spec.vk = 0;
    spec.enabled = false;

    size_t start = 0;
    while (start <= t.size()) {
        size_t plus = t.find('+', start);
        std::string part = core::ascii::trim(
            plus == std::string::npos ? t.substr(start) : t.substr(start, plus - start));
        if (part.empty()) return HotkeySpec{};
        if (core::ascii::iequals(part, "Ctrl") || core::ascii::iequals(part, "Control")) {
            spec.ctrl = true;
        } else if (core::ascii::iequals(part, "Shift")) {
            spec.shift = true;
        } else if (core::ascii::iequals(part, "Alt")) {
            spec.alt = true;
        } else if (auto vk = core::vk::fromName(part)) {
            if (spec.vk || core::vk::isModifier(*vk)) return HotkeySpec{};
            spec.vk = *vk;
        } else {
            return HotkeySpec{};
        }
        if (plus == std::string::npos) break;
        start = plus + 1;
    }

    // Require at least one modifier + a non-modifier key so plain typing isn't hijacked.
    if (spec.vk != 0 && (spec.ctrl || spec.alt)) {
        spec.enabled = true;
        return spec;
    }
    return HotkeySpec{}; // malformed -> safe default Ctrl+Shift+U
}

std::string HotkeySpec::ToString() const
{
    if (!enabled || vk == 0)
        return "none";
    std::string out;
    if (ctrl)  out += "Ctrl+";
    if (alt)   out += "Alt+";
    if (shift) out += "Shift+";
    out += core::vk::toName(vk);
    return out;
}

std::wstring HotkeySpec::DisplayWide() const
{
    if (!enabled || vk == 0)
        return {};
    return win::Utf8ToWide(ToString());
}

std::wstring Config::AppDataDir()
{
    return win::RoamingAppDataDir(true);
}

std::wstring Config::ExeDir()
{
    return win::ModuleDir(nullptr);
}

std::wstring Config::DataRoot() const { return m_dataRoot.empty() ? AppDataDir() : m_dataRoot; }
std::wstring Config::ConfigPath() const { return DataRoot() + L"\\config.ini"; }
std::wstring Config::LogPath()    const { return DataRoot() + L"\\app.log"; }
std::wstring Config::LayoutsDir() const { return DataRoot() + L"\\layouts"; }
std::wstring Config::LayoutPath() const { return LayoutsDir() + L"\\" + m_layoutName + L".json"; }

void Config::Load(bool readOnly)
{
    Config defaults;
    defaults.m_dataRoot = m_dataRoot;
    *this = std::move(defaults);
    m_readOnly = readOnly;

    std::ifstream in(std::filesystem::path(ConfigPath()), std::ios::binary);
    if (!in.is_open()) {
        std::error_code ec;
        if (std::filesystem::exists(std::filesystem::path(ConfigPath()), ec) || ec)
            m_readOnly = true; // never overwrite existing settings we couldn't read
        else
            Save();
        return;
    }

    std::string line;
    bool firstLine = true;
    while (std::getline(in, line)) {
        if (firstLine) {
            firstLine = false;
            if (line.size() >= 3 &&
                static_cast<unsigned char>(line[0]) == 0xEF &&
                static_cast<unsigned char>(line[1]) == 0xBB &&
                static_cast<unsigned char>(line[2]) == 0xBF) {
                line.erase(0, 3);
            }
        }
        std::string s = core::ascii::trim(line);
        if (s.empty() || s[0] == '#' || s[0] == ';' || s[0] == '[') continue;
        auto eq = s.find('=');
        if (eq == std::string::npos) continue;
        std::string key = core::ascii::trim(s.substr(0, eq));
        std::string val = core::ascii::trim(s.substr(eq + 1));
        if (key.empty()) continue;

        if (key == "enabled") {
            if (val == "1" || core::ascii::iequals(val, "true")) m_enabled = true;
            if (val == "0" || core::ascii::iequals(val, "false")) m_enabled = false;
        } else if (key == "layout") {
            if (!val.empty())
                m_layoutName = win::Utf8ToWide(val);
        } else if (key == "log_level") {
            if      (core::ascii::iequals(val, "trace")) m_logLevel = LogLevel::Trace;
            else if (core::ascii::iequals(val, "info"))  m_logLevel = LogLevel::Info;
            else if (core::ascii::iequals(val, "warn"))  m_logLevel = LogLevel::Warn;
            else if (core::ascii::iequals(val, "error")) m_logLevel = LogLevel::Error;
            else if (core::ascii::iequals(val, "off"))   m_logLevel = LogLevel::Off;
        } else if (key == "toggle_hotkey") {
            m_toggleHotkey = HotkeySpec::Parse(val);
        } else {
            // Preserve unknown / future-version / migrated keys verbatim.
            m_extra[key] = val;
        }
    }
    if (in.bad()) m_readOnly = true;
}

void Config::Save() const
{
    if (m_readOnly) return;
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(DataRoot()), ec);

    const std::wstring dst = ConfigPath();
    const std::wstring tmp = dst + L".tmp";

    const char* lvl = "info";
    switch (m_logLevel) {
        case LogLevel::Trace: lvl = "trace"; break;
        case LogLevel::Info:  lvl = "info";  break;
        case LogLevel::Warn:  lvl = "warn";  break;
        case LogLevel::Error: lvl = "error"; break;
        case LogLevel::Off:   lvl = "off";   break;
    }

    {
        std::ofstream out(std::filesystem::path(tmp), std::ios::binary | std::ios::trunc);
        if (!out.is_open()) return;

        out << "# AncientUyghurKeyboard configuration\n";
        out << "enabled="       << (m_enabled ? "1" : "0") << "\n";
        out << "layout="        << win::WideToUtf8(m_layoutName) << "\n";
        out << "log_level="     << lvl << "\n";
        out << "toggle_hotkey=" << m_toggleHotkey.ToString() << "\n";
        for (const auto& [k, v] : m_extra)
            out << k << "=" << v << "\n";
        out.close();
        if (!out.good()) {
            DeleteFileW(tmp.c_str());
            return;
        }
    }

    // Atomically replace config.ini so a crash mid-write cannot corrupt it.
    if (!MoveFileExW(tmp.c_str(), dst.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
    }
}
