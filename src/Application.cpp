#include "Application.h"
#include "Logger.h"
#include "resource.h"
#include "BuildInfo.hpp"
#include "core/Stopwatch.hpp"

#include <shellapi.h>
#include <cstdint>
#include <filesystem>
#include <string>
#include <cstring>

namespace fs = std::filesystem;

namespace {
constexpr wchar_t kWndClass[]       = L"AncientUyghurKeyboardWnd";
constexpr wchar_t kRunRegPath[]     = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunRegValue[]    = L"AncientUyghurKeyboard";
constexpr UINT    kTrayCallback     = WM_APP + 1;
constexpr UINT    kHotkeyToggleMsg  = WM_APP + 2;
constexpr UINT    kTrayUID          = 1;
constexpr UINT    kReloadTimer      = 1;
constexpr UINT    kReloadMs         = 1000;

// Context-menu command IDs.
constexpr UINT    kCmdToggle        = 100;
constexpr UINT    kCmdExit          = 101;
constexpr UINT    kCmdDesigner      = 102;
constexpr UINT    kCmdOpenLayouts   = 103;
constexpr UINT    kCmdInstallFonts  = 104;
constexpr UINT    kCmdStartup       = 105;
constexpr UINT    kCmdAbout         = 106;
constexpr UINT    kCmdLayoutBase    = 1000; // layout items occupy [base, base+N)

HICON LoadAppIcon(HINSTANCE hInst, int cx = 0, int cy = 0)
{
    if (cx > 0 && cy > 0) {
        HICON sized = static_cast<HICON>(LoadImageW(
            hInst, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON, cx, cy, LR_DEFAULTCOLOR));
        if (sized) return sized;
    }
    HICON ico = LoadIconW(hInst, MAKEINTRESOURCEW(IDI_APPICON));
    return ico ? ico : LoadIconW(nullptr, IDI_APPLICATION);
}

// Create a 32-bit ARGB tray icon from our base icon with a crisp status badge
// (emerald green dot when ON; dimmed desaturated base + slate dot when OFF).
HICON CreateBadgedTrayIcon(HINSTANCE hInst, bool enabled)
{
    const int cx = GetSystemMetrics(SM_CXSMICON) > 0 ? GetSystemMetrics(SM_CXSMICON) : 16;
    const int cy = GetSystemMetrics(SM_CYSMICON) > 0 ? GetSystemMetrics(SM_CYSMICON) : 16;

    BITMAPV5HEADER bi{};
    bi.bV5Size        = sizeof(bi);
    bi.bV5Width       = cx;
    bi.bV5Height      = -cy; // top-down
    bi.bV5Planes      = 1;
    bi.bV5BitCount    = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask     = 0x00FF0000;
    bi.bV5GreenMask   = 0x0000FF00;
    bi.bV5BlueMask    = 0x000000FF;
    bi.bV5AlphaMask   = 0xFF000000;

    void* bits = nullptr;
    HDC screenDc = GetDC(nullptr);
    HDC memDc = CreateCompatibleDC(screenDc);
    HBITMAP colorBmp = CreateDIBSection(screenDc, reinterpret_cast<BITMAPINFO*>(&bi),
                                        DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screenDc);
    if (!colorBmp || !bits || !memDc) {
        if (colorBmp) DeleteObject(colorBmp);
        if (memDc) DeleteDC(memDc);
        return nullptr;
    }

    std::memset(bits, 0, static_cast<size_t>(cx * cy * 4));
    HGDIOBJ oldBmp = SelectObject(memDc, colorBmp);

    HICON ownedBase = static_cast<HICON>(LoadImageW(
        hInst, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON, cx, cy, LR_DEFAULTCOLOR));
    HICON base = ownedBase ? ownedBase : LoadAppIcon(hInst);
    DrawIconEx(memDc, 0, 0, base, cx, cy, 0, nullptr, DI_NORMAL);
    if (ownedBase) DestroyIcon(ownedBase);

    auto* px = static_cast<uint32_t*>(bits);
    if (!enabled) {
        // Dim and desaturate when disabled so OFF is unmistakable at a glance.
        for (int i = 0; i < cx * cy; ++i) {
            uint32_t p = px[i];
            uint32_t a = (p >> 24) & 0xFF;
            if (a == 0) continue;
            uint32_t r = (p >> 16) & 0xFF;
            uint32_t g = (p >> 8)  & 0xFF;
            uint32_t b =  p        & 0xFF;
            uint32_t gray = (r * 77 + g * 150 + b * 29) >> 8;
            r = (gray * 3 + r) / 5;
            g = (gray * 3 + g) / 5;
            b = (gray * 3 + b) / 5;
            px[i] = (a << 24) | ((r * 3 / 4) << 16) | ((g * 3 / 4) << 8) | (b * 3 / 4);
        }
    }

    // Paint an antialiased status dot in the bottom-right corner.
    const float dotR = cx * 0.22f;
    const float ringR = dotR + (cx >= 24 ? 1.3f : 1.0f);
    const float dcx = cx - ringR - 0.5f;
    const float dcy = cy - ringR - 0.5f;
    const uint32_t dotRCol = enabled ? 36  : 145;
    const uint32_t dotGCol = enabled ? 214 : 152;
    const uint32_t dotBCol = enabled ? 112 : 165;

    for (int y = 0; y < cy; ++y) {
        for (int x = 0; x < cx; ++x) {
            float dx = (x + 0.5f) - dcx;
            float dy = (y + 0.5f) - dcy;
            float distSq = dx * dx + dy * dy;
            if (distSq <= dotR * dotR) {
                px[y * cx + x] = (0xFFu << 24) | (dotRCol << 16) | (dotGCol << 8) | dotBCol;
            } else if (distSq <= ringR * ringR) {
                px[y * cx + x] = (0xFFu << 24) | (16u << 16) | (24u << 8) | 38u;
            }
        }
    }

    SelectObject(memDc, oldBmp);
    DeleteDC(memDc);

    HBITMAP maskBmp = CreateBitmap(cx, cy, 1, 1, nullptr);
    ICONINFO ii{};
    ii.fIcon    = TRUE;
    ii.hbmMask  = maskBmp;
    ii.hbmColor = colorBmp;
    HICON outIcon = CreateIconIndirect(&ii);

    DeleteObject(maskBmp);
    DeleteObject(colorBmp);
    return outIcon;
}

bool FileWriteTime(const std::wstring& path, FILETIME& out)
{
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad))
        return false;
    out = fad.ftLastWriteTime;
    return true;
}
} // namespace

Application::~Application()
{
    DestroyTrayIcons();
    if (m_sharedState) {
        UnmapViewOfFile(m_sharedState);
        m_sharedState = nullptr;
    }
}

int Application::Run(HINSTANCE hInstance)
{
    m_hInstance = hInstance;
    core::Stopwatch startupSw;   // measure cold-start time for diagnostics

    // Single-instance guard. The name is shared with the installer's AppMutex so
    // Setup can detect a running copy and offer to close it during upgrades.
    m_instanceMutex.reset(CreateMutexW(nullptr, FALSE, L"AncientUyghurKeyboard_SingleInstance"));
    if (m_instanceMutex.valid() && GetLastError() == ERROR_ALREADY_EXISTS) {
        MessageBoxW(nullptr, L"Ancient Uyghur Keyboard is already running in the system tray.",
                    L"Ancient Uyghur Keyboard", MB_ICONINFORMATION | MB_OK);
        return 0;   // ScopedHandle releases the mutex handle automatically
    }

    // Resolve data root, classify launch (first-install / upgrade / …), run
    // auto-migration, and stamp the version marker. Pre-Init migration messages
    // are buffered by Logger and flushed once Logger::Init() opens app.log.
    m_install = InstallerHelper::Startup();
    m_config.SetDataRoot(m_install.dataRoot);

    m_config.Load();
    Logger::Instance().Init(m_config.LogPath(), m_config.GetLogLevel());
    Logger::Instance().Info(L"=== AncientUyghurKeyboard starting ===");
    Logger::Instance().Info(L"Build: " + win::Utf8ToWide(buildinfo::full()));

    InitSharedState();

    if (!InitInstance()) {
        Logger::Instance().Error(L"InitInstance failed");
        return 1;
    }

    // Emit install/upgrade notifications AFTER InitInstance() has added the
    // tray icon (m_nid.cbSize != 0), otherwise Notify() silently drops them.
    ReportInstallStatus();

    // Layouts: scan the directory, activate the configured (or first) layout,
    // and wire the engine. If none load, the app still runs (keys pass through).
    InitLayouts();
    m_engine.SetToggleHotkey(m_config.ToggleHotkey());
    m_engine.SetNotifyWindow(m_hwnd, kHotkeyToggleMsg);
    m_engine.SetSharedState(m_sharedState);
    m_engine.Enable(m_config.Enabled());
    UpdateTrayIconAndTip();

    if (!m_engine.Install()) {
        MessageBoxW(nullptr, L"Failed to install keyboard hook.",
                    L"Ancient Uyghur Keyboard", MB_ICONERROR);
        Shutdown();
        return 2;
    }

    {
        wchar_t buf[64];
        swprintf_s(buf, L"Startup completed in %.1f ms", startupSw.millis());
        Logger::Instance().Info(buf);
    }

    MSG msg;
    BOOL ret;
    while ((ret = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    Shutdown();
    Logger::Instance().Info(L"=== AncientUyghurKeyboard stopped ===");
    return (ret == -1) ? 1 : static_cast<int>(msg.wParam);
}

void Application::InitSharedState()
{
    HANDLE hMap = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                     0, sizeof(win::SharedInputState), win::kSharedStateName);
    if (!hMap)
        return;
    const bool alreadyExisted = (GetLastError() == ERROR_ALREADY_EXISTS);
    m_sharedMap.reset(hMap);
    m_sharedState = static_cast<win::SharedInputState*>(
        MapViewOfFile(hMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(win::SharedInputState)));
    if (m_sharedState && !alreadyExisted) {
        m_sharedState->tsfActiveCount     = 0;
        m_sharedState->tsfFocusedThreadId = 0;
    }
}

bool Application::InitInstance()
{
    m_msgTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    WNDCLASSEXW wc = {};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = &Application::WndProc;
    wc.hInstance     = m_hInstance;
    wc.lpszClassName = kWndClass;
    wc.hIcon         = LoadAppIcon(m_hInstance);
    if (!RegisterClassExW(&wc))
        return false;

    // Hidden top-level WS_POPUP window (NOT HWND_MESSAGE!) so broadcast messages
    // such as Explorer's "TaskbarCreated" and WM_QUERYENDSESSION/WM_ENDSESSION
    // are delivered reliably.
    m_hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, kWndClass, L"AncientUyghurKeyboard",
                             WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                             m_hInstance, this);
    if (!m_hwnd)
        return false;

    BuildTrayIcons();
    AddTrayIcon();
    SetTimer(m_hwnd, kReloadTimer, kReloadMs, nullptr);
    return true;
}

void Application::BuildTrayIcons()
{
    DestroyTrayIcons();
    m_iconOn  = CreateBadgedTrayIcon(m_hInstance, true);
    m_iconOff = CreateBadgedTrayIcon(m_hInstance, false);
}

void Application::DestroyTrayIcons()
{
    if (m_iconOn)  { DestroyIcon(m_iconOn);  m_iconOn  = nullptr; }
    if (m_iconOff) { DestroyIcon(m_iconOff); m_iconOff = nullptr; }
}

HICON Application::ActiveTrayIcon() const
{
    HICON custom = m_engine.Enabled() ? m_iconOn : m_iconOff;
    return custom ? custom : LoadAppIcon(m_hInstance);
}

bool Application::InitLayouts()
{
    // Re-point the engine whenever the active layout changes.
    m_manager.setOnChange([this](const core::KeyboardLayout* l) {
        m_engine.SetLayout(l);
    });

    const std::string dir       = win::WideToUtf8(m_config.LayoutsDir());
    const std::string preferred = win::WideToUtf8(m_config.LayoutName());

    FileWriteTime(m_config.LayoutsDir(), m_layoutsDirWriteTime);

    std::string err;
    if (!m_manager.initialize(dir, preferred, &err)) {
        Logger::Instance().Error(L"Layout init failed: " + win::Utf8ToWide(err));
        for (const auto& e : m_manager.lastErrors())
            Logger::Instance().Error(L"layout: " + win::Utf8ToWide(e));
        Notify(L"Layout error", L"No usable layout; see log. Typing passes through.", true);
        return false;
    }

    for (const auto& w : m_manager.lastWarnings())
        Logger::Instance().Warn(L"layout: " + win::Utf8ToWide(w));

    UpdateWatchState();
    UpdateTrayIconAndTip();
    Logger::Instance().Info(L"Active layout: " + win::Utf8ToWide(m_manager.currentId()));
    return true;
}

void Application::ReportInstallStatus()
{
    using core::LaunchKind;
    const auto& st = m_install.status;
    const std::wstring cur = win::Utf8ToWide(st.current.toString());
    const std::wstring root = m_install.dataRoot + (m_install.portable ? L" (portable)" : L"");
    Logger::Instance().Info(L"Data root: " + root);

    switch (st.kind) {
        case LaunchKind::FirstInstall:
            Logger::Instance().Info(L"First launch, version " + cur);
            Notify(L"Ancient Uyghur Keyboard",
                   L"Installed and ready. Right-click the tray icon or press Ctrl+Shift+U.", false);
            break;
        case LaunchKind::Upgrade: {
            std::wstring prev = st.previous ? win::Utf8ToWide(st.previous->toString()) : L"legacy";
            Logger::Instance().Info(L"Upgraded from " + prev + L" to " + cur);
            Notify(L"Ancient Uyghur Keyboard",
                   (L"Updated to " + cur + L". Your settings were kept.").c_str(), false);
            break;
        }
        case LaunchKind::Downgrade:
            Logger::Instance().Warn(L"Running older version " + cur +
                L" than previously installed; settings left as-is.");
            break;
        case LaunchKind::Reinstall:
            Logger::Instance().Info(L"Reinstall/repair for version " + cur);
            break;
        case LaunchKind::Normal:
            Logger::Instance().Info(L"Version " + cur);
            break;
    }
}

void Application::SwitchLayout(const std::string& id)
{
    if (!m_manager.switchTo(id)) {
        for (const auto& e : m_manager.lastErrors())
            Logger::Instance().Error(L"layout: " + win::Utf8ToWide(e));
        Notify(L"Layout switch failed", win::Utf8ToWide(id).c_str(), true);
        return;
    }
    for (const auto& w : m_manager.lastWarnings())
        Logger::Instance().Warn(L"layout: " + win::Utf8ToWide(w));

    m_config.SetLayoutName(win::Utf8ToWide(id));
    m_config.Save(); // persist immediately so TSF & sign-out see the new choice
    UpdateWatchState();
    UpdateTrayIconAndTip();
    Notify(L"Layout switched", win::Utf8ToWide(id).c_str(), false);
}

void Application::UpdateWatchState()
{
    m_watchPath.clear();
    m_watchWriteTime = FILETIME{};
    const std::string& id = m_manager.currentId();
    for (const auto& info : m_manager.available()) {
        if (info.id == id) {
            m_watchPath = win::Utf8ToWide(info.path);
            FileWriteTime(m_watchPath, m_watchWriteTime);
            break;
        }
    }
}

bool Application::RescanLayoutsIfDirChanged(bool force)
{
    FILETIME dirFt{};
    const bool dirExists = FileWriteTime(m_config.LayoutsDir(), dirFt);
    if (!force && dirExists && CompareFileTime(&dirFt, &m_layoutsDirWriteTime) == 0)
        return false;

    if (dirExists)
        m_layoutsDirWriteTime = dirFt;
    else
        m_layoutsDirWriteTime = FILETIME{};

    const std::string dir = win::WideToUtf8(m_config.LayoutsDir());
    m_manager.rescan(dir);
    return true;
}

void Application::CheckLayoutReload()
{
    // 1. Detect added/deleted/renamed layouts in the layouts directory.
    if (RescanLayoutsIfDirChanged(false)) {
        const std::string curId = m_manager.currentId();
        bool stillPresent = false;
        for (const auto& info : m_manager.available()) {
            if (info.id == curId) { stillPresent = true; break; }
        }
        if (!stillPresent && !curId.empty()) {
            for (const auto& info : m_manager.available()) {
                if (info.valid && m_manager.switchTo(info.id)) {
                    m_config.SetLayoutName(win::Utf8ToWide(info.id));
                    m_config.Save();
                    UpdateWatchState();
                    UpdateTrayIconAndTip();
                    Notify(L"Layout removed",
                           (L"Switched to " + win::Utf8ToWide(info.id)).c_str(), false);
                    return;
                }
            }
        } else {
            UpdateWatchState();
        }
    }

    // 2. Detect in-place edits to the active layout file.
    if (m_watchPath.empty())
        return;
    FILETIME ft{};
    if (!FileWriteTime(m_watchPath, ft))
        return; // file briefly gone (editor rewriting) — retry next tick
    if (CompareFileTime(&ft, &m_watchWriteTime) == 0)
        return;

    m_watchWriteTime = ft; // record now so a bad file doesn't retry every tick
    if (m_manager.reloadCurrent()) {
        for (const auto& w : m_manager.lastWarnings())
            Logger::Instance().Warn(L"layout: " + win::Utf8ToWide(w));
        UpdateTrayIconAndTip();
        Notify(L"Layout reloaded", win::Utf8ToWide(m_manager.currentId()).c_str(), false);
    } else {
        for (const auto& e : m_manager.lastErrors())
            Logger::Instance().Error(L"layout: " + win::Utf8ToWide(e));
        Notify(L"Layout reload failed", L"Kept the previous layout; see log.", true);
    }
}

void Application::Shutdown()
{
    m_instanceMutex.reset();
    if (m_hwnd)
        KillTimer(m_hwnd, kReloadTimer);
    m_engine.Uninstall();
    RemoveTrayIcon();
    DestroyTrayIcons();
    m_config.SetEnabled(m_engine.Enabled());
    m_config.Save();
    if (m_sharedState) {
        UnmapViewOfFile(m_sharedState);
        m_sharedState = nullptr;
    }
    m_sharedMap.reset();
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
}

void Application::AddTrayIcon()
{
    m_nid = {};
    m_nid.cbSize           = sizeof(m_nid);
    m_nid.hWnd             = m_hwnd;
    m_nid.uID              = kTrayUID;
    m_nid.uFlags           = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    m_nid.uCallbackMessage = kTrayCallback;
    m_nid.hIcon            = ActiveTrayIcon();
    const wchar_t* state = m_engine.Enabled() ? L"ON" : L"OFF";
    std::wstring layout = win::Utf8ToWide(m_manager.currentId());
    if (layout.empty()) layout = L"(none)";
    _snwprintf_s(m_nid.szTip, sizeof(m_nid.szTip) / sizeof(m_nid.szTip[0]), _TRUNCATE,
                 L"Ancient Uyghur Keyboard [%s] — %s", state, layout.c_str());
    Shell_NotifyIconW(NIM_ADD, &m_nid);
}

void Application::RemoveTrayIcon()
{
    if (m_nid.cbSize)
        Shell_NotifyIconW(NIM_DELETE, &m_nid);
    m_nid = {};
}

void Application::UpdateTrayIconAndTip()
{
    const wchar_t* state = m_engine.Enabled() ? L"ON" : L"OFF";
    std::wstring layout = win::Utf8ToWide(m_manager.currentId());
    if (layout.empty()) layout = L"(none)";
    m_nid.hIcon  = ActiveTrayIcon();
    m_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    _snwprintf_s(m_nid.szTip, sizeof(m_nid.szTip) / sizeof(m_nid.szTip[0]), _TRUNCATE,
                 L"Ancient Uyghur Keyboard [%s] — %s", state, layout.c_str());
    if (m_nid.cbSize)
        Shell_NotifyIconW(NIM_MODIFY, &m_nid);
}

void Application::ToggleEnabled()
{
    m_engine.Enable(!m_engine.Enabled());
    m_config.SetEnabled(m_engine.Enabled());
    m_config.Save();
    UpdateTrayIconAndTip();
    Logger::Instance().Info(m_engine.Enabled() ? L"Enabled" : L"Disabled");
}

void Application::LaunchDesigner()
{
    const std::wstring exe = Config::ExeDir() + L"\\AncientUyghurDesigner.exe";
    std::wstring params;
    if (!m_watchPath.empty())
        params = L"\"" + m_watchPath + L"\"";
    HINSTANCE rc = ShellExecuteW(m_hwnd, L"open", exe.c_str(),
                                 params.empty() ? nullptr : params.c_str(),
                                 Config::ExeDir().c_str(), SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(rc) <= 32) {
        Logger::Instance().Error(L"Failed to launch layout designer: " + exe);
        Notify(L"Layout Designer",
               L"Could not start the designer (AncientUyghurDesigner.exe not found).", true);
    }
}

void Application::OpenLayoutsFolder()
{
    std::error_code ec;
    fs::create_directories(fs::path(m_config.LayoutsDir()), ec);
    ShellExecuteW(m_hwnd, L"open", m_config.LayoutsDir().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void Application::InstallBundledFonts()
{
    const std::wstring fontsDir = Config::ExeDir() + L"\\fonts";
    const std::wstring qocho    = fontsDir + L"\\QochoOldUyghur-Regular.ttf";
    std::error_code ec;
    if (fs::exists(fs::path(qocho), ec)) {
        // Open Windows Font Viewer on QochoOldUyghur-Regular.ttf + open fonts folder.
        ShellExecuteW(m_hwnd, L"open", qocho.c_str(), nullptr, fontsDir.c_str(), SW_SHOWNORMAL);
    } else if (fs::is_directory(fs::path(fontsDir), ec)) {
        ShellExecuteW(m_hwnd, L"open", fontsDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    } else {
        Notify(L"Bundled Fonts", L"The fonts folder was not found beside the executable.", true);
    }
}

bool Application::IsRunAtStartupEnabled() const
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunRegPath, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return false;
    DWORD type = 0, cb = 0;
    LONG r = RegQueryValueExW(key, kRunRegValue, nullptr, &type, nullptr, &cb);
    RegCloseKey(key);
    return (r == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && cb > sizeof(wchar_t));
}

void Application::SetRunAtStartup(bool enable)
{
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunRegPath, 0, nullptr,
                        REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS) {
        Notify(L"Run at Sign-in", L"Could not update Windows startup setting.", true);
        return;
    }
    if (enable) {
        std::wstring quotedExe = L"\"" + win::ModulePath(nullptr) + L"\"";
        RegSetValueExW(key, kRunRegValue, 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(quotedExe.c_str()),
                       static_cast<DWORD>((quotedExe.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(key, kRunRegValue);
    }
    RegCloseKey(key);
}

void Application::ShowAboutDialog()
{
    std::wstring hk = m_config.ToggleHotkey().DisplayWide();
    if (hk.empty()) hk = L"(disabled)";
    std::wstring layout = win::Utf8ToWide(m_manager.currentId());
    if (layout.empty()) layout = L"(none)";

    std::wstring text =
        L"Ancient Uyghur Keyboard v" + win::Utf8ToWide(buildinfo::version()) + L"\n" +
        L"Build: " + win::Utf8ToWide(buildinfo::full()) + L"\n\n" +
        L"Active layout: " + layout + L"\n" +
        L"Toggle shortcut: " + hk + L"\n" +
        L"Data folder: " + m_install.dataRoot + (m_install.portable ? L" (portable)" : L"") + L"\n\n" +
        L"Bundled fonts: Qocho Old Uyghur Regular v1.001 & Noto Serif Old Uyghur.\n"
        L"100% offline native Win32/C++20 keyboard & TSF input method.";

    MessageBoxW(m_hwnd, text.c_str(), L"About Ancient Uyghur Keyboard", MB_ICONINFORMATION | MB_OK);
}

void Application::ShowContextMenu()
{
    RescanLayoutsIfDirChanged(false);

    POINT pt;
    GetCursorPos(&pt);

    ScopedMenu menu;
    if (!menu) return;

    std::wstring toggleLabel = L"Enabled";
    std::wstring hk = m_config.ToggleHotkey().DisplayWide();
    if (!hk.empty())
        toggleLabel += L"\t" + hk;

    AppendMenuW(menu.get(), MF_STRING | (m_engine.Enabled() ? MF_CHECKED : MF_UNCHECKED),
                kCmdToggle, toggleLabel.c_str());

    // Layout submenu: one checkable item per available layout.
    HMENU sub = CreatePopupMenu();
    m_menuLayoutIds.clear();
    const std::string& curId = m_manager.currentId();
    UINT idx = 0;
    for (const auto& info : m_manager.available()) {
        UINT flags = MF_STRING;
        if (info.id == curId) flags |= MF_CHECKED;
        if (!info.valid)      flags |= MF_GRAYED;
        std::wstring label = win::Utf8ToWide(info.name);
        if (!info.valid) label += L" (invalid)";
        AppendMenuW(sub, flags, kCmdLayoutBase + idx, label.c_str());
        m_menuLayoutIds.push_back(info.id);
        ++idx;
    }
    if (idx == 0)
        AppendMenuW(sub, MF_STRING | MF_GRAYED, 0, L"(no layouts found)");
    AppendMenuW(menu.get(), MF_POPUP, reinterpret_cast<UINT_PTR>(sub), L"Layout");

    if (!m_install.portable) {
        AppendMenuW(menu.get(),
                    MF_STRING | (IsRunAtStartupEnabled() ? MF_CHECKED : MF_UNCHECKED),
                    kCmdStartup, L"Run at Sign-in");
    }

    AppendMenuW(menu.get(), MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu.get(), MF_STRING, kCmdDesigner,     L"Layout Designer…");
    AppendMenuW(menu.get(), MF_STRING, kCmdOpenLayouts,  L"Open Layouts Folder");
    AppendMenuW(menu.get(), MF_STRING, kCmdInstallFonts, L"Preview / Install Qocho Font…");
    AppendMenuW(menu.get(), MF_STRING, kCmdAbout,        L"About…");
    AppendMenuW(menu.get(), MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu.get(), MF_STRING, kCmdExit,         L"Exit");

    SetForegroundWindow(m_hwnd);
    TrackPopupMenu(menu.get(), TPM_RIGHTBUTTON, pt.x, pt.y, 0, m_hwnd, nullptr);
    PostMessageW(m_hwnd, WM_NULL, 0, 0);
}

void Application::Notify(const wchar_t* title, const wchar_t* text, bool error)
{
    if (!m_nid.cbSize) return;
    NOTIFYICONDATAW nid = m_nid;
    nid.uFlags      = NIF_INFO;
    nid.dwInfoFlags = error ? NIIF_ERROR : NIIF_INFO;
    wcsncpy_s(nid.szInfoTitle, title ? title : L"", _TRUNCATE);
    wcsncpy_s(nid.szInfo,      text  ? text  : L"", _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

LRESULT CALLBACK Application::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    Application* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<Application*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<Application*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self)
        return self->HandleMessage(hwnd, msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT Application::HandleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (m_msgTaskbarCreated != 0 && msg == m_msgTaskbarCreated) {
        // Explorer restarted: rebuild DPI icons and re-register our tray icon.
        BuildTrayIcons();
        AddTrayIcon();
        return 0;
    }

    switch (msg) {
        case kTrayCallback:
            if (LOWORD(lp) == WM_RBUTTONUP || LOWORD(lp) == WM_CONTEXTMENU)
                ShowContextMenu();
            else if (LOWORD(lp) == WM_LBUTTONDBLCLK)
                ToggleEnabled();
            return 0;

        case kHotkeyToggleMsg:
            m_config.SetEnabled(m_engine.Enabled());
            m_config.Save();
            UpdateTrayIconAndTip();
            Logger::Instance().Info(m_engine.Enabled()
                                    ? L"Enabled via hotkey" : L"Disabled via hotkey");
            return 0;

        case WM_COMMAND: {
            UINT id = LOWORD(wp);
            if (id == kCmdToggle)       { ToggleEnabled(); return 0; }
            if (id == kCmdDesigner)     { LaunchDesigner(); return 0; }
            if (id == kCmdOpenLayouts)  { OpenLayoutsFolder(); return 0; }
            if (id == kCmdInstallFonts) { InstallBundledFonts(); return 0; }
            if (id == kCmdStartup)      { SetRunAtStartup(!IsRunAtStartupEnabled()); return 0; }
            if (id == kCmdAbout)        { ShowAboutDialog(); return 0; }
            if (id == kCmdExit)         { PostMessageW(hwnd, WM_CLOSE, 0, 0); return 0; }
            if (id >= kCmdLayoutBase &&
                id < kCmdLayoutBase + m_menuLayoutIds.size()) {
                SwitchLayout(m_menuLayoutIds[id - kCmdLayoutBase]);
                return 0;
            }
            break;
        }

        case WM_TIMER:
            if (wp == kReloadTimer)
                CheckLayoutReload();
            return 0;

        case WM_DPICHANGED:
            BuildTrayIcons();
            UpdateTrayIconAndTip();
            return 0;

        case WM_QUERYENDSESSION:
            return TRUE;

        case WM_ENDSESSION:
            if (wp) {
                m_config.SetEnabled(m_engine.Enabled());
                m_config.Save();
                RemoveTrayIcon();
            }
            return 0;

        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
