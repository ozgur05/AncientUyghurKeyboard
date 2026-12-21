// Config.h — persisted user settings (simple key=value file, no dependencies).
#pragma once

#include <map>
#include <string>
#include "Logger.h"

struct HotkeySpec {
    unsigned vk    = 'U';
    bool     ctrl  = true;
    bool     shift = true;
    bool     alt   = false;
    bool     enabled = true;

    static HotkeySpec Parse(const std::string& text);
    std::string       ToString() const;
    std::wstring      DisplayWide() const;
};

class Config {
public:
    // Load from disk (creating defaults if the file is missing).
    void Load(bool readOnly = false);
    // Persist current values to disk (preserving any unrecognized keys).
    void Save() const;

    bool         Enabled()   const { return m_enabled; }
    void         SetEnabled(bool e) { m_enabled = e; }

    const std::wstring& LayoutName() const { return m_layoutName; }
    void         SetLayoutName(const std::wstring& n) { m_layoutName = n; }
    LogLevel     GetLogLevel() const { return m_logLevel; }

    const HotkeySpec& ToggleHotkey() const { return m_toggleHotkey; }
    void              SetToggleHotkey(const HotkeySpec& hk) { m_toggleHotkey = hk; }

    // The writable data root (config.ini, app.log, layouts\). Resolved at
    // startup by InstallerHelper (portable dir or %APPDATA%). Defaults to
    // %APPDATA%\AncientUyghurKeyboard so Config is usable without the installer.
    void         SetDataRoot(const std::wstring& dir) { m_dataRoot = dir; }
    std::wstring DataRoot() const;

    // Absolute paths derived from the executable / %APPDATA% locations.
    static std::wstring AppDataDir();      // %APPDATA%\AncientUyghurKeyboard
    static std::wstring ExeDir();          // folder containing the .exe
    std::wstring        ConfigPath() const;
    std::wstring        LogPath()    const;
    std::wstring        LayoutsDir() const; // DataRoot()\layouts
    std::wstring        LayoutPath() const; // DataRoot()\layouts\<name>.json

private:
    bool         m_readOnly     = false;
    bool         m_enabled      = true;
    std::wstring m_layoutName   = L"old_uyghur";
    LogLevel     m_logLevel     = LogLevel::Info;
    HotkeySpec   m_toggleHotkey = {};
    std::wstring m_dataRoot;   // empty => AppDataDir()

    // Unrecognized key=value entries loaded from config.ini, preserved on Save().
    std::map<std::string, std::string> m_extra;
};
