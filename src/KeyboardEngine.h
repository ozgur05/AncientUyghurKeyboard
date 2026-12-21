// KeyboardEngine.h — global low-level keyboard hook driving the Composer.
//
// Installs a WH_KEYBOARD_LL hook (plus an out-of-context WinEvent focus hook).
// Each physical key-down is translated into a KeyInput (with hardware-tracked
// Shift / AltGr / Caps state) and handed to the Composer, which returns an
// EmitOp describing Backspaces + codepoints to inject via SendInput.
#pragma once

#include <windows.h>
#include "Config.h"
#include "win/WinPaths.h"
#include "core/Composer.hpp"
#include "core/KeyboardLayout.hpp"

class KeyboardEngine {
public:
    KeyboardEngine();
    ~KeyboardEngine();

    bool Install();
    void Uninstall();

    // Point the composer at a layout (nullptr disables mapping). The layout
    // must outlive the engine (Application owns it). Also resets composition.
    void SetLayout(const core::KeyboardLayout* layout);

    void Enable(bool on);
    bool Enabled() const { return m_enabled; }

    void SetToggleHotkey(const HotkeySpec& hk) { m_toggleHotkey = hk; }
    void SetNotifyWindow(HWND hwnd, UINT toggleMsg) {
        m_notifyHwnd = hwnd;
        m_toggleMsg  = toggleMsg;
    }
    void SetSharedState(const win::SharedInputState* shared) { m_sharedState = shared; }

    void ResetComposition() { m_composer.reset(); }

    KeyboardEngine(const KeyboardEngine&) = delete;
    KeyboardEngine& operator=(const KeyboardEngine&) = delete;

private:
    static LRESULT CALLBACK HookProc(int code, WPARAM wParam, LPARAM lParam);
    static void CALLBACK WinEventProc(HWINEVENTHOOK hWinEventHook, DWORD event,
                                      HWND hwnd, LONG idObject, LONG idChild,
                                      DWORD idEventThread, DWORD dwmsEventTime);

    void UpdatePhysicalModifier(DWORD vkCode, bool isDown);
    void ResyncModifiersFromOS();
    bool IsPhysicallyDown(int vk) const;
    void CheckFocusChanged();
    bool ShouldBypassForWindow(HWND fg, DWORD* outFgThreadId) const;

    bool HandleKeyDown(const KBDLLHOOKSTRUCT& info);
    bool HandleKeyUp(const KBDLLHOOKSTRUCT& info);
    bool SendEdits(const core::EmitOp& op, const KBDLLHOOKSTRUCT* trailingKey = nullptr);

    static KeyboardEngine* s_instance;

    HHOOK          m_hook        = nullptr;
    HWINEVENTHOOK  m_fgEventHook = nullptr;
    HWINEVENTHOOK  m_fcEventHook = nullptr;
    bool           m_enabled     = true;
    bool           m_injecting   = false;   // re-entrancy guard for injected input
    bool           m_diag        = false;   // hook timing diagnostics (env AUK_DIAG)

    // True hardware modifier states (immune to our own synthetic SendInput keyups).
    bool m_physLShift = false;
    bool m_physRShift = false;
    bool m_physLCtrl  = false;
    bool m_physRCtrl  = false;
    bool m_physLAlt   = false;
    bool m_physRAlt   = false;
    bool m_physLWin   = false;
    bool m_physRWin   = false;

    // Tracks keys whose WM_KEYDOWN was swallowed so matching WM_KEYUP is also swallowed.
    bool m_suppressedVk[256] = {};
    bool m_toggleHeld = false;

    // Last observed foreground & focus HWNDs so caret/window switches reset m_composer.
    HWND m_lastForeground = nullptr;
    HWND m_lastFocus      = nullptr;

    HotkeySpec                   m_toggleHotkey = {};
    HWND                         m_notifyHwnd   = nullptr;
    UINT                         m_toggleMsg    = 0;
    const win::SharedInputState* m_sharedState  = nullptr;

    core::Composer m_composer;
};
