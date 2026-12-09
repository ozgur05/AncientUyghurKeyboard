# Release Notes — v1.2.0

**Ancient Uyghur Keyboard 1.2.0** — Complete reliability, UX, font, TSF IME, and Layout Designer overhaul with bundled **Qocho Old Uyghur Regular v1.001**.

## Highlights

### 1. Hardware-Accurate AltGr, Zero Menu-Bar Focus Steal & Global Toggle Shortcut
- **True physical modifier tracking in `WH_KEYBOARD_LL`:** Previously, `KeyboardEngine::SendEdits()` called `GetAsyncKeyState()` *after* injecting synthetic `KEYEVENTF_KEYUP` events, which cleared `GetAsyncKeyState()` and caused repeated `AltGr` presses while holding Right Alt to drop back to the base layer. `KeyboardEngine` now tracks non-injected hardware modifier transitions (with UAC / Secure-Desktop resynchronization), suppresses matching `WM_KEYUP` events for swallowed keys, and masks restored `Alt` presses with unassigned `VK 0xFF` so releasing Right Alt **never triggers `SC_KEYMENU` menu-bar activation**.
- **Automatic focus-switch composition reset:** Out-of-context `WinEvent` focus hooks and foreground/focus `HWND` checks automatically reset pending dead keys and the NFC reconciliation window whenever focus changes.
- **Unmapped `AltGr` & `Ctrl+Alt` pass-through:** `KeyboardLayout::resolve()` no longer falls back from an unmapped `AltGr` level to `Base`, preserving `Ctrl+Alt+<key>` application shortcuts (such as footnotes and headings in Word/LibreOffice) and OS-level `AltGr` symbols (`@`, `€`).
- **Global toggle shortcut (`Ctrl+Shift+U`):** Toggle Ancient Uyghur typing on/off anywhere without leaving the keyboard (configurable via `toggle_hotkey=` in `config.ini`, or `none` to disable), paired with distinct **emerald ON** and **dimmed OFF** badged tray icons, Explorer-restart (`TaskbarCreated`) recovery, and a **Run at Sign-in** tray toggle.

### 2. Bundled `Qocho Old Uyghur Regular v1.001` & Complete 33-Codepoint Layout Parity
- Ships **`fonts/QochoOldUyghur-Regular.ttf` (`v1.001`)** — 109/109 finalized glyphs with full OpenType contextual joining (`init`, `medi`, `fina`, `rclt`), mandatory/discretionary ligatures (`rlig`, `dlig`), and GPOS mark anchoring (`abvm`, `blwm`, `mark`) alongside `fonts/NotoSerifOldUyghur-Regular.ttf`.
- Inno Setup installer (`AncientUyghurKeyboard_Setup.exe`) now includes a recommended task to install **Qocho Old Uyghur Regular v1.001** automatically (`{autofonts}`, works for both per-user non-admin and elevated installs).
- Added **`AltGr + Space` → `U+00A0` (No-Break Space)** to both `old_uyghur.json` (`v7`) and `old_uyghur_qwerty.json` (`v4`) and enabled `vk::Space` modifier-level lookup in `core::Composer`, completing 100% typable coverage of every printable and shaping codepoint in `QochoOldUyghur-Regular v1.001`.
- Branded multi-resolution 32-bit RGBA application icon (`src/app.ico`) rendered from `QochoOldUyghur-Regular v1.001` vector outlines and embedded across the tray app, Layout Designer, TSF IME Language Bar profile, and Setup installer.

### 3. Native TSF IME (`AncientUyghurTsf.dll`) Hot-Reload & Host Document Protection
- **Config-driven layout & live hot-reload:** Reads `layout=` from `config.ini`, honors `portable.ini`, falls back to bundled `<DllDir>\layouts` when `%APPDATA%` has not been seeded yet, and hot-reloads live when switching layouts or saving in Layout Designer.
- **Mouse-click desynchronization protection:** `core::EmitOp` now records `expectedDelete` and `rawCommit`; `CEditSession::DoEditSession` verifies the preceding UTF-16 text in the target document before deleting anything, guaranteeing host text is never overwritten if the caret was moved with the mouse.
- **Seamless hook coexistence:** Shared IPC state (`Local\AncientUyghurKeyboard_SharedState_v1`) causes `AncientUyghurKeyboard.exe`'s global hook to step aside automatically whenever `Ancient Uyghur (TSF)` owns keyboard focus on the foreground thread.

### 4. Graphical Layout Designer (`AncientUyghurDesigner.exe`) Overhaul
- **Zero-install Old Uyghur rendering:** Privately loads `fonts/QochoOldUyghur-Regular.ttf` via `AddFontResourceExW(..., FR_PRIVATE)` on startup, rendering authentic Old Uyghur glyphs on keycaps, in Live Preview, and in the Unicode Picker even on systems without Old Uyghur fonts installed.
- **Readable shaping badges & anchored combining marks:** Displays `ZWNJ`, `ZWJ`, `NBSP`, `dead`, and `comp` pill badges on keycaps and anchors standalone combining marks (`U+10F82..U+10F85`) onto Dotted Circle (`U+25CC`), with double-buffered flicker-free painting.
- **Fixed `KeyEditDialog` literal input:** Typing `"0"` or `"/"` in an Emit field now emits literal Unicode characters (`U+0030`, `U+002F`) rather than `U+0000` (`NUL`) or silently dropping the mapping.
- **Direct `WM_KEYDOWN` Live Preview & automatic hook bypass:** Live Preview now runs `core::Composer` directly on key-down events (supporting `AltGr`, `AltGr+/` compose sequences, dead keys, ligatures, and NFC reordering), while the tray hook automatically bypasses Designer windows so dialog inputs always type clean ASCII.
- **ISO `VK_OEM_102` geometry & Unicode Picker fixes:** Fixed duplicate `OEM_5` on the ISO board (`VK_OEM_102` next to Left Shift, flush `15.0`-unit rows), expanded `UnicodeNames` with all shaping/Manichaean codepoints, and fixed short alphabetic searches (`"a"`, `"b"`, `"be"`).

### 5. Locale-Independent Core & JSON BOM Support
- Added `core::ascii` (`src/core/Ascii.hpp`) and classic-locale JSON number parsing so Turkish (`tr_TR`) and European (`de_DE`, `fr_FR`) host locales never corrupt `'i'`/`'I'` key-name folding or floating-point numbers.
- `Json.hpp` now accepts leading UTF-8 BOM (`EF BB BF`) from Windows Notepad / PowerShell while enforcing RFC 8259 number and control-character rules.
