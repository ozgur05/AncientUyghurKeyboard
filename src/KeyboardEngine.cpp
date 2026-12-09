#include "KeyboardEngine.h"
#include "Logger.h"
#include "core/Unicode.hpp"
#include "core/VirtualKeys.hpp"
#include "core/Stopwatch.hpp"

#include <vector>
#include <cstdlib>
#include <cstring>
#include <cwchar>

KeyboardEngine* KeyboardEngine::s_instance = nullptr;

KeyboardEngine::KeyboardEngine()
{
    s_instance = this;
    // Opt-in per-keystroke hook timing: set AUK_DIAG=1 in the environment.
    size_t len = 0;
    char val[8] = { 0 };
    if (getenv_s(&len, val, sizeof(val), "AUK_DIAG") == 0 && len > 0 && val[0] == '1')
        m_diag = true;
}

KeyboardEngine::~KeyboardEngine()
{
    Uninstall();
    if (s_instance == this)
        s_instance = nullptr;
}

void KeyboardEngine::SetLayout(const core::KeyboardLayout* layout)
{
    m_composer.setLayout(layout);
}

void KeyboardEngine::Enable(bool on)
{
    m_enabled = on;
    if (!on) {
        m_composer.reset();
        std::memset(m_suppressedVk, 0, sizeof(m_suppressedVk));
    }
}

bool KeyboardEngine::Install()
{
    if (m_hook)
        return true;

    ResyncModifiersFromOS();
    std::memset(m_suppressedVk, 0, sizeof(m_suppressedVk));

    m_hook = SetWindowsHookExW(WH_KEYBOARD_LL, &KeyboardEngine::HookProc,
                               GetModuleHandleW(nullptr), 0);
    if (!m_hook) {
        Logger::Instance().Error(L"SetWindowsHookExW failed");
        return false;
    }

    // Zero-overhead out-of-context focus watchers so switching windows or UI
    // controls immediately resets any pending dead-key / NFC window.
    m_fgEventHook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
                                    nullptr, &KeyboardEngine::WinEventProc, 0, 0,
                                    WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    m_fcEventHook = SetWinEventHook(EVENT_OBJECT_FOCUS, EVENT_OBJECT_FOCUS,
                                    nullptr, &KeyboardEngine::WinEventProc, 0, 0,
                                    WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);

    Logger::Instance().Info(L"Keyboard hook installed");
    return true;
}

void KeyboardEngine::Uninstall()
{
    if (m_fcEventHook) {
        UnhookWinEvent(m_fcEventHook);
        m_fcEventHook = nullptr;
    }
    if (m_fgEventHook) {
        UnhookWinEvent(m_fgEventHook);
        m_fgEventHook = nullptr;
    }
    if (m_hook) {
        UnhookWindowsHookEx(m_hook);
        m_hook = nullptr;
        Logger::Instance().Info(L"Keyboard hook removed");
    }
    std::memset(m_suppressedVk, 0, sizeof(m_suppressedVk));
}

void CALLBACK KeyboardEngine::WinEventProc(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD)
{
    if (s_instance)
        s_instance->ResetComposition();
}

void KeyboardEngine::UpdatePhysicalModifier(DWORD vkCode, bool isDown)
{
    switch (vkCode) {
        case VK_LSHIFT:   m_physLShift = isDown; break;
        case VK_RSHIFT:   m_physRShift = isDown; break;
        case VK_SHIFT:    m_physLShift = isDown; if (!isDown) m_physRShift = false; break;
        case VK_LCONTROL: m_physLCtrl  = isDown; break;
        case VK_RCONTROL: m_physRCtrl  = isDown; break;
        case VK_CONTROL:  m_physLCtrl  = isDown; if (!isDown) m_physRCtrl  = false; break;
        case VK_LMENU:    m_physLAlt   = isDown; break;
        case VK_RMENU:    m_physRAlt   = isDown; break;
        case VK_MENU:     m_physLAlt   = isDown; if (!isDown) m_physRAlt   = false; break;
        case VK_LWIN:     m_physLWin   = isDown; break;
        case VK_RWIN:     m_physRWin   = isDown; break;
        default: break;
    }
}

void KeyboardEngine::ResyncModifiersFromOS()
{
    auto asyncDown = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
    m_physLShift = asyncDown(VK_LSHIFT);
    m_physRShift = asyncDown(VK_RSHIFT);
    m_physLCtrl  = asyncDown(VK_LCONTROL);
    m_physRCtrl  = asyncDown(VK_RCONTROL);
    m_physLAlt   = asyncDown(VK_LMENU);
    m_physRAlt   = asyncDown(VK_RMENU);
    m_physLWin   = asyncDown(VK_LWIN);
    m_physRWin   = asyncDown(VK_RWIN);
}

bool KeyboardEngine::IsPhysicallyDown(int vk) const
{
    switch (vk) {
        case VK_LSHIFT:   return m_physLShift;
        case VK_RSHIFT:   return m_physRShift;
        case VK_SHIFT:    return m_physLShift || m_physRShift;
        case VK_LCONTROL: return m_physLCtrl;
        case VK_RCONTROL: return m_physRCtrl;
        case VK_CONTROL:  return m_physLCtrl || m_physRCtrl;
        case VK_LMENU:    return m_physLAlt;
        case VK_RMENU:    return m_physRAlt;
        case VK_MENU:     return m_physLAlt || m_physRAlt;
        case VK_LWIN:     return m_physLWin;
        case VK_RWIN:     return m_physRWin;
        default:          return (GetAsyncKeyState(vk) & 0x8000) != 0;
    }
}

void KeyboardEngine::CheckFocusChanged()
{
    HWND fg = GetForegroundWindow();
    HWND focus = fg;
    if (fg) {
        DWORD tid = GetWindowThreadProcessId(fg, nullptr);
        GUITHREADINFO gti{};
        gti.cbSize = sizeof(gti);
        if (tid && GetGUIThreadInfo(tid, &gti) && gti.hwndFocus)
            focus = gti.hwndFocus;
    }
    if (fg != m_lastForeground || focus != m_lastFocus) {
        m_lastForeground = fg;
        m_lastFocus      = focus;
        m_composer.reset();
    }
}

bool KeyboardEngine::ShouldBypassForWindow(HWND fg, DWORD* outFgThreadId) const
{
    if (outFgThreadId) *outFgThreadId = 0;
    if (!fg) return false;

    DWORD tid = GetWindowThreadProcessId(fg, nullptr);
    if (outFgThreadId) *outFgThreadId = tid;

    // 1. If our native TSF IME (AncientUyghurTsf.dll) is actively focused on the
    //    foreground thread, yield cleanly so TSF handles the keystroke directly.
    if (m_sharedState && tid != 0 &&
        m_sharedState->tsfActiveCount > 0 &&
        m_sharedState->tsfFocusedThreadId == static_cast<LONG>(tid)) {
        return true;
    }

    // 2. If the foreground root window belongs to AncientUyghurDesigner.exe,
    //    yield so Designer's dialogs receive unhooked ASCII and its Live Preview
    //    runs its own Composer over the draft layout without double-hooking.
    HWND root = GetAncestor(fg, GA_ROOT);
    if (!root) root = fg;
    wchar_t cls[64] = {};
    if (GetClassNameW(root, cls, 63) > 0) {
        if (std::wcscmp(cls, L"AncientUyghurDesignerWnd") == 0 ||
            std::wcscmp(cls, L"AUKKeyEditDialog") == 0 ||
            std::wcscmp(cls, L"AUKUnicodePicker") == 0 ||
            std::wcscmp(cls, L"AUKMetaDialog") == 0) {
            return true;
        }
    }
    return false;
}

LRESULT CALLBACK KeyboardEngine::HookProc(int code, WPARAM wParam, LPARAM lParam)
{
    if (code == HC_ACTION && s_instance) {
        const auto* info = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
        if (info) {
            const bool injected = s_instance->m_injecting || ((info->flags & LLKHF_INJECTED) != 0);
            const bool isUp = (wParam == WM_KEYUP || wParam == WM_SYSKEYUP) ||
                              ((info->flags & LLKHF_UP) != 0);

            if (!injected)
                s_instance->UpdatePhysicalModifier(info->vkCode, !isUp);

            if (!isUp && (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN)) {
                bool consumed;
                if (s_instance->m_diag) {
                    core::Stopwatch sw;
                    consumed = s_instance->HandleKeyDown(*info);
                    const double us = sw.micros();
                    if (us > 500.0) {
                        wchar_t buf[64];
                        swprintf_s(buf, L"Hook handled key in %.1f us", us);
                        Logger::Instance().Trace(buf);
                    }
                } else {
                    consumed = s_instance->HandleKeyDown(*info);
                }
                if (consumed)
                    return 1; // consumed — suppress the original key-down
            } else if (isUp && !injected) {
                if (s_instance->HandleKeyUp(*info))
                    return 1; // suppress matching key-up of a swallowed key-down
            }
        }
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}

bool KeyboardEngine::HandleKeyUp(const KBDLLHOOKSTRUCT& info)
{
    const unsigned vk = info.vkCode & 0xFFu;
    if (m_suppressedVk[vk]) {
        m_suppressedVk[vk] = false;
        return true;
    }
    return false;
}

bool KeyboardEngine::HandleKeyDown(const KBDLLHOOKSTRUCT& info)
{
    // Ignore input we injected ourselves.
    if (m_injecting || (info.flags & LLKHF_INJECTED))
        return false;

    // Never route pure modifier key events to the composer.
    switch (info.vkCode) {
        case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT:
        case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL:
        case VK_MENU: case VK_LMENU: case VK_RMENU:
        case VK_LWIN: case VK_RWIN:
        case VK_CAPITAL:
            return false;
        default:
            break;
    }

    // Reconcile hardware modifier tracker against OS async key state BEFORE
    // SendEdits runs. This clears any modifier that was released on a UAC /
    // Win+L Secure Desktop (where user-desktop hooks do not receive key-ups),
    // while picking up modifiers held before the hook was installed.
    auto syncMod = [](bool& tracked, int vk) {
        const bool osDown = (GetAsyncKeyState(vk) & 0x8000) != 0;
        tracked = osDown;
    };
    syncMod(m_physLShift, VK_LSHIFT);
    syncMod(m_physRShift, VK_RSHIFT);
    syncMod(m_physLCtrl,  VK_LCONTROL);
    syncMod(m_physRCtrl,  VK_RCONTROL);
    syncMod(m_physLAlt,   VK_LMENU);
    syncMod(m_physRAlt,   VK_RMENU);
    syncMod(m_physLWin,   VK_LWIN);
    syncMod(m_physRWin,   VK_RWIN);

    const bool shift = m_physLShift || m_physRShift || ((GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0);
    const bool ctrl  = m_physLCtrl  || m_physRCtrl  || ((GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0);
    const bool lAlt  = m_physLAlt;
    const bool rAlt  = m_physRAlt;
    const bool win   = m_physLWin || m_physRWin;
    const bool caps  = (GetKeyState(VK_CAPITAL) & 1) != 0;

    // Global toggle hotkey (e.g. Ctrl+Shift+U) works even when m_enabled is false!
    if (m_toggleHotkey.enabled && !win && info.vkCode == m_toggleHotkey.vk) {
        const bool altAny = lAlt || rAlt;
        if (ctrl == m_toggleHotkey.ctrl &&
            shift == m_toggleHotkey.shift &&
            altAny == m_toggleHotkey.alt) {
            Enable(!m_enabled);
            m_suppressedVk[info.vkCode & 0xFFu] = true;
            if (m_notifyHwnd && m_toggleMsg != 0)
                PostMessageW(m_notifyHwnd, m_toggleMsg, m_enabled ? 1 : 0, 0);
            return true;
        }
    }

    if (!m_enabled || !m_composer.layout())
        return false;

    CheckFocusChanged();

    DWORD fgTid = 0;
    if (ShouldBypassForWindow(m_lastForeground, &fgTid)) {
        m_composer.reset();
        return false;
    }

    // Treat Right Alt alone (for US QWERTY Windows users) OR Ctrl+LeftAlt as AltGr.
    const bool altgr = rAlt || (ctrl && lAlt);

    // Let genuine shortcuts (Win+_, LeftAlt+_, Ctrl+_) pass straight through.
    if (win) { m_composer.reset(); return false; }
    if (lAlt && !altgr) { m_composer.reset(); return false; }
    if (ctrl && !altgr) { m_composer.reset(); return false; }

    core::KeyInput in;
    in.vk    = info.vkCode;
    in.shift = shift;
    in.altgr = altgr;
    in.caps  = caps;

    core::EmitOp op = m_composer.process(in);
    if (!op.empty()) {
        if (!op.suppress) {
            // Flushing a pending dead key before Enter/Tab/unmapped key:
            // inject the flushed text AND the triggering physical key together
            // in one atomic SendInput batch, then suppress the original key-down
            // (leaving m_suppressedVk false so its physical key-up completes normally).
            SendEdits(op, &info);
            return true;
        }
        SendEdits(op, nullptr);
    }
    if (op.suppress)
        m_suppressedVk[info.vkCode & 0xFFu] = true;
    return op.suppress;
}

void KeyboardEngine::SendEdits(const core::EmitOp& op, const KBDLLHOOKSTRUCT* trailingKey)
{
    std::vector<INPUT> inputs;
    inputs.reserve(static_cast<size_t>(op.backspaces) * 2 + op.insert.size() * 4 + 20);

    // --- Temporarily release held Ctrl/Alt (and Shift during Backspace) so apps
    //     like LibreOffice/Word don't misinterpret injected Unicode or VK_BACK
    //     as Ctrl/Alt/Shift shortcut combos. ---
    struct ModDesc { int vk; DWORD flags; bool isAlt; bool onlyForBackspace; };
    const ModDesc modTable[] = {
        { VK_LCONTROL, 0,                     false, false },
        { VK_RCONTROL, KEYEVENTF_EXTENDEDKEY, false, false },
        { VK_LMENU,    0,                     true,  false },
        { VK_RMENU,    KEYEVENTF_EXTENDEDKEY, true,  false },
        { VK_LSHIFT,   0,                     false, true  },
        { VK_RSHIFT,   KEYEVENTF_EXTENDEDKEY, false, true  },
    };

    std::vector<ModDesc> releasedMods;
    bool altReleased = false;
    for (const auto& mod : modTable) {
        if (mod.onlyForBackspace && op.backspaces <= 0)
            continue;
        if (IsPhysicallyDown(mod.vk)) {
            releasedMods.push_back(mod);
            if (mod.isAlt)
                altReleased = true;
        }
    }

    auto appendAltMenuMask = [](std::vector<INPUT>& vec) {
        // Unassigned VK 0xFF down+up cancels win32k's bare-Alt fMenuKeyDown
        // flag so releasing Alt never fires WM_SYSCOMMAND / SC_KEYMENU.
        INPUT maskDown{}; maskDown.type = INPUT_KEYBOARD; maskDown.ki.wVk = 0xFF;
        INPUT maskUp{};   maskUp.type   = INPUT_KEYBOARD; maskUp.ki.wVk   = 0xFF;
        maskUp.ki.dwFlags = KEYEVENTF_KEYUP;
        vec.push_back(maskDown);
        vec.push_back(maskUp);
    };

    if (altReleased)
        appendAltMenuMask(inputs);

    for (const auto& mod : releasedMods) {
        INPUT up{}; up.type = INPUT_KEYBOARD;
        up.ki.wVk = static_cast<WORD>(mod.vk);
        up.ki.dwFlags = KEYEVENTF_KEYUP | mod.flags;
        inputs.push_back(up);
    }

    // Backspaces first (delete the stale tail during reconciliation).
    for (int i = 0; i < op.backspaces; ++i) {
        INPUT d{}; d.type = INPUT_KEYBOARD; d.ki.wVk = VK_BACK;
        inputs.push_back(d);
        INPUT u{}; u.type = INPUT_KEYBOARD; u.ki.wVk = VK_BACK; u.ki.dwFlags = KEYEVENTF_KEYUP;
        inputs.push_back(u);
    }

    // Insert codepoints as UTF-16 Unicode input.
    std::u16string u16 = core::unicode::utf32ToUtf16(op.insert);
    for (char16_t ch : u16) {
        INPUT d{}; d.type = INPUT_KEYBOARD; d.ki.wScan = ch; d.ki.dwFlags = KEYEVENTF_UNICODE;
        inputs.push_back(d);
        INPUT u{}; u.type = INPUT_KEYBOARD; u.ki.wScan = ch;
        u.ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
        inputs.push_back(u);
    }

    // If a trailing physical key must follow atomically (dead-key flush before
    // Enter/Tab/unmapped key), restore modifiers BEFORE the trailing key so the
    // trailing key executes with the user's live Shift/Ctrl/Alt state.
    if (trailingKey) {
        bool altRestored = false;
        for (const auto& mod : releasedMods) {
            if (IsPhysicallyDown(mod.vk)) {
                INPUT dn{}; dn.type = INPUT_KEYBOARD;
                dn.ki.wVk = static_cast<WORD>(mod.vk);
                dn.ki.dwFlags = mod.flags;
                inputs.push_back(dn);
                if (mod.isAlt) altRestored = true;
            }
        }
        if (altRestored)
            appendAltMenuMask(inputs);

        INPUT tk{};
        tk.type       = INPUT_KEYBOARD;
        tk.ki.wVk     = static_cast<WORD>(trailingKey->vkCode);
        tk.ki.wScan   = static_cast<WORD>(trailingKey->scanCode);
        tk.ki.dwFlags = (trailingKey->flags & LLKHF_EXTENDED) ? KEYEVENTF_EXTENDEDKEY : 0;
        inputs.push_back(tk);

        m_injecting = true;
        SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
        m_injecting = false;
        return;
    }

    if (!inputs.empty()) {
        m_injecting = true;
        SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
        m_injecting = false;
    }

    // --- Re-press ONLY modifiers that are STILL physically held on hardware.
    //     Crucially, check IsPhysicallyDown() (updated exclusively by non-injected
    //     hook events) rather than GetAsyncKeyState(), because our own synthetic
    //     KEYEVENTF_KEYUP above cleared GetAsyncKeyState()! Append the 0xFF menu
    //     mask after any restored Alt so releasing Right Alt later never activates
    //     the application menu bar (SC_KEYMENU). ---
    if (!releasedMods.empty()) {
        std::vector<INPUT> restore;
        restore.reserve(releasedMods.size() + 2);
        bool altRestored = false;
        for (const auto& mod : releasedMods) {
            if (IsPhysicallyDown(mod.vk)) {
                INPUT dn{}; dn.type = INPUT_KEYBOARD;
                dn.ki.wVk = static_cast<WORD>(mod.vk);
                dn.ki.dwFlags = mod.flags;
                restore.push_back(dn);
                if (mod.isAlt) altRestored = true;
            }
        }
        if (altRestored)
            appendAltMenuMask(restore);

        if (!restore.empty()) {
            m_injecting = true;
            SendInput(static_cast<UINT>(restore.size()), restore.data(), sizeof(INPUT));
            m_injecting = false;
        }
    }
}
