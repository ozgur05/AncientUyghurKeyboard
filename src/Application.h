// Application.h — top-level app: tray icon, menu, message loop, lifecycle.
#pragma once

#include <windows.h>
#include <string>
#include <vector>
#include "Config.h"
#include "KeyboardEngine.h"
#include "InstallerHelper.h"
#include "win/ScopedResources.h"
#include "win/WinPaths.h"
#include "core/KeyboardLayoutManager.hpp"

class Application {
public:
    Application()  = default;
    ~Application();

    // Full run: init subsystems, pump messages, clean up. Returns exit code.
    int Run(HINSTANCE hInstance);

    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

private:
    bool InitInstance();
    void InitSharedState();
    void Shutdown();
    void ReportInstallStatus();   // log + toast first-install / upgrade

    // Layout management.
    bool InitLayouts();                       // scan + activate + wire engine
    void SwitchLayout(const std::string& id); // runtime switch
    void UpdateWatchState();                   // track active file + layouts dir
    bool RescanLayoutsIfDirChanged(bool force = false);
    void CheckLayoutReload();                  // poll dir & active file; reload on change

    // Tray & icon helpers.
    void BuildTrayIcons();
    void DestroyTrayIcons();
    HICON ActiveTrayIcon() const;
    void AddTrayIcon();
    void RemoveTrayIcon();
    void UpdateTrayIconAndTip();
    void ShowContextMenu();
    void Notify(const wchar_t* title, const wchar_t* text, bool error);

    // Actions.
    void ToggleEnabled();
    void LaunchDesigner();
    void OpenLayoutsFolder();
    void InstallBundledFonts();
    void ShowAboutDialog();
    bool IsRunAtStartupEnabled() const;
    void SetRunAtStartup(bool enable);

    // Hidden top-level window that receives tray, broadcast, session, and timer messages.
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT HandleMessage(HWND, UINT, WPARAM, LPARAM);

    HINSTANCE              m_hInstance          = nullptr;
    HWND                   m_hwnd               = nullptr;
    UINT                   m_msgTaskbarCreated  = 0;
    ScopedHandle           m_instanceMutex;      // single-instance / installer AppMutex
    ScopedHandle           m_sharedMap;          // IPC mapping for TSF coexistence
    win::SharedInputState* m_sharedState        = nullptr;
    NOTIFYICONDATAW        m_nid                = {};
    HICON                  m_iconOn             = nullptr;
    HICON                  m_iconOff            = nullptr;

    Config                      m_config;
    core::KeyboardLayoutManager m_manager;   // owns layouts + active pointer
    KeyboardEngine              m_engine;
    InstallerHelper::Result     m_install;   // resolved data root + launch kind

    // Menu id -> layout id, rebuilt each time the context menu is shown.
    std::vector<std::string> m_menuLayoutIds;

    // Hot-reload watch of the active layout file and layouts directory.
    std::wstring m_watchPath;
    FILETIME     m_watchWriteTime      = {};
    FILETIME     m_layoutsDirWriteTime = {};
};
