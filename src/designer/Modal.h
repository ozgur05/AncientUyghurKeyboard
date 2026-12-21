// Modal.h — run a child popup window as a modal dialog (no .rc templates).
//
// Centers the dialog over its owner, applies the standard Segoe UI GUI font to
// child controls, disables the owner, pumps messages (with IsDialogMessage for
// Tab/Enter/Esc navigation) until `done` becomes true, and preserves WM_QUIT.
#pragma once

#include <windows.h>
#include <string>

inline std::wstring ControlText(HWND control)
{
    const int length = GetWindowTextLengthW(control);
    std::wstring value(static_cast<size_t>(length) + 1, L'\0');
    const int copied = GetWindowTextW(control, value.data(), length + 1);
    value.resize(static_cast<size_t>(copied));
    return value;
}

inline void CenterModalOverOwner(HWND owner, HWND dlg)
{
    RECT rcDlg{};
    GetWindowRect(dlg, &rcDlg);
    const int w = rcDlg.right - rcDlg.left;
    const int h = rcDlg.bottom - rcDlg.top;

    RECT rcBase{};
    if (owner && IsWindowVisible(owner) && !IsIconic(owner)) {
        GetWindowRect(owner, &rcBase);
    } else {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &rcBase, 0);
    }

    int x = rcBase.left + ((rcBase.right - rcBase.left) - w) / 2;
    int y = rcBase.top  + ((rcBase.bottom - rcBase.top) - h) / 2;

    RECT rcWork{};
    HMONITOR mon = MonitorFromWindow(owner ? owner : dlg, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (mon && GetMonitorInfoW(mon, &mi))
        rcWork = mi.rcWork;
    else
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &rcWork, 0);

    if (x + w > rcWork.right)  x = rcWork.right - w;
    if (y + h > rcWork.bottom) y = rcWork.bottom - h;
    if (x < rcWork.left)       x = rcWork.left;
    if (y < rcWork.top)        y = rcWork.top;

    SetWindowPos(dlg, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

inline void ApplyDialogGuiFont(HWND dlg, HFONT font)
{
    if (!font) return;
    EnumChildWindows(dlg, [](HWND child, LPARAM lp) -> BOOL {
        // Leave custom large preview boxes alone if they already received a custom font.
        if (GetDlgCtrlID(child) != 1003)
            SendMessageW(child, WM_SETFONT, static_cast<WPARAM>(lp), TRUE);
        return TRUE;
    }, reinterpret_cast<LPARAM>(font));
}

inline void RunModal(HWND owner, HWND dlg, const bool& done)
{
    HFONT guiFont = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    ApplyDialogGuiFont(dlg, guiFont);
    CenterModalOverOwner(owner, dlg);

    if (owner) EnableWindow(owner, FALSE);
    ShowWindow(dlg, SW_SHOW);
    SetForegroundWindow(dlg);

    MSG msg{};
    bool sawQuit = false;
    int quitCode = 0;

    while (!done) {
        BOOL gm = GetMessageW(&msg, nullptr, 0, 0);
        if (gm == -1)
            break;
        if (gm == 0) {
            sawQuit = true;
            quitCode = static_cast<int>(msg.wParam);
            break;
        }
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (owner) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
    if (IsWindow(dlg))
        DestroyWindow(dlg);
    if (guiFont)
        DeleteObject(guiFont);
    if (sawQuit)
        PostQuitMessage(quitCode);
}
