# Changelog

All notable changes to this project are documented here. The format is based on
[Keep a Changelog](https://keepachangelog.com/), and the project follows
[Semantic Versioning](https://semver.org/).

## [1.2.2] — 2026-12-21

### Fixed
- Keep the last working layout during incomplete saves. Recover after repairs,
  renames and deletions, and keep copied layouts from taking the original ID.
- Require a successful backup before replacing an existing layout. Preserve
  invalid user layouts during upgrades and settings during downgrades.
- Prevent repeated shortcut toggles and stale composition after failed edits.
  Verify previous text before replacing it in a TSF edit session.
- Respect the live selection, paste and undo in Designer preview. Preserve long
  mappings and track the saved document through undo and redo.
- Reject malformed UTF-8, invalid numeric values and conflicting key actions.
  Preserve literal digit triggers and valid text following a decoding error.
- Store shared compose prefixes once to avoid quadratic memory use.
- Use one sign-in setting for setup and the tray menu. Limit uninstall cleanup
  to the startup entry and TSF registration for the installed copy.
- Fix MinGW-w64 linking, Windows DLL naming and runtime dependencies.

### Added
- Regression tests for layout changes, Unicode, composition and undo history,
  plus Windows tests for upgrades, configuration and COM object lifetimes.

## [1.2.1] — 2026-12-16

### Changed
- **Updated bundled `Qocho Old Uyghur Regular` to `v1.002` (`fonts/QochoOldUyghur-Regular.ttf`)** — calibrates `U+0020` (`SPACE`) and `U+00A0` (`NO-BREAK SPACE`) advance widths from `200` units (`0.200 em`) to `145` units (`0.145 em`) to match classical *Uigurica [I]* (1908) word-spacing proportions while keeping all 109 glyph outlines, non-space glyph metrics, side bearings, and OpenType layout tables byte-for-byte identical to `v1.001`.

## [1.2.0] — 2026-12-09

### Added
- **Bundled `Qocho Old Uyghur Regular v1.001` (`fonts/QochoOldUyghur-Regular.ttf`)** — complete 109-glyph OpenType typeface with `init`/`medi`/`fina`/`rclt`/`rlig`/`dlig`/`salt`/`dist` and full `abvm`/`blwm`/`mark` GPOS mark anchoring, plus an installer checkbox task (`{autofonts}`) and private GDI loading in Layout Designer.
- **`AltGr + Space` → `U+00A0` (No-Break Space)** in both `old_uyghur.json` (`v7`) and `old_uyghur_qwerty.json` (`v4`) for 100% `QochoOldUyghur-Regular v1.001` codepoint coverage.
- **Branded multi-size RGBA icon (`src/app.ico`)** rendered from `QochoOldUyghur-Regular v1.001` vector outlines and embedded in the tray app, Layout Designer, TSF Language Bar profile, and Setup installer, plus badged **emerald ON** / **dimmed OFF** tray icons.
- **Global toggle shortcut (`Ctrl+Shift+U`)** configurable via `toggle_hotkey=` in `config.ini`, plus **Run at Sign-in**, **Open Layouts Folder**, **Preview / Install Qocho Font…**, and **About…** tray menu items.
- **TSF config & live hot-reload + Hook/TSF coexistence** — `AncientUyghurTsf.dll` now reads `config.ini`, honors `portable.ini`, falls back to bundled layouts beside the DLL, hot-reloads on layout switch/save, and coordinates with `AncientUyghurKeyboard.exe` so the global hook yields automatically when TSF owns focus.
- **TSF mouse-click document protection** — `EmitOp::expectedDelete` and `EmitOp::rawCommit` allow `CEditSession::DoEditSession` to verify preceding UTF-16 text before deleting, preventing host text corruption if the caret moved externally.
- **Locale-independent `core::ascii` (`src/core/Ascii.hpp`)**, `VK_OEM_102` (`0xE2`) ISO key support, expanded `UnicodeNames` shaping/Manichaean table, and 10 new v1.2.0 regression test suites (`tests/test_v120.cpp`).

### Fixed
- **Repeated `AltGr` keystrokes & `SC_KEYMENU` menu-bar activation** — `KeyboardEngine` now tracks non-injected hardware modifier state (instead of reading `GetAsyncKeyState()` after synthetic `KEYEVENTF_KEYUP`), suppresses matching `WM_KEYUP` for swallowed keys, and masks restored `Alt` presses with `VK 0xFF`.
- **`Ctrl+Alt+<key>` shortcuts swallowed** — unmapped `AltGr` levels in `KeyboardLayout::resolve()` now return `nullptr` instead of falling back to `Base`.
- **Focus-change composition leakage & Explorer restart tray loss** — added out-of-context `WinEvent` focus hooks, top-level hidden window `TaskbarCreated` recovery, `WM_ENDSESSION` config persistence, pre-`Init` startup log buffering, log rotation, and downgrade version-marker preservation.
- **Layout Designer literal key editing, Live Preview, ISO geometry & Unicode search** — fixed `KeyEditDialog` turning `"0"` into `U+0000` (`NUL`) or dropping `"/"`, rewrote Live Preview on `WM_KEYDOWN`/`WM_SYSKEYDOWN` with automatic global-hook bypass for Designer windows, fixed duplicate `OEM_5` on ISO (`VK_OEM_102`) and ISO Enter alignment, double-buffered the canvas, rendered shaping badges (`ZWNJ`, `ZWJ`, `NBSP`) and `U+25CC`-anchored combining marks, centered modal dialogs without swallowing `WM_QUIT`, and fixed short alphabetic queries (`"a"`, `"b"`, `"be"`) in `UnicodeNames::search()`.
- **UTF-8 BOM & Turkish/European C-locale parsing bugs** — `Json.hpp` now strips leading UTF-8 BOM (`EF BB BF`) and parses numbers in `std::locale::classic()`, while `VirtualKeys.hpp` and `UnicodeNames.cpp` use locale-independent ASCII folding.
- **Duplicate `meta.id` collisions in `LayoutRegistry`** — disambiguates multiple `.json` files sharing the same `meta.id` and matches `.JSON` extensions case-insensitively.

## [1.1.3] — 2026-11-27

### Fixed
- **AltGr key detection** — Right Alt alone now works as AltGr on US English
  (and other layouts without a dedicated AltGr key). Previously, only the
  `Ctrl+RightAlt` combination was recognised, so pressing Right Alt on a
  standard US keyboard did nothing. Both `KeyboardEngine` (hook backend) and
  `TextService` (TSF IME) are fixed with the same logic:
  `altgr = rAlt || (ctrl && lAlt)`.
- **SendInput modifier swallowing** — Applications like LibreOffice Writer
  ignored injected `KEYEVENTF_UNICODE` characters when `Ctrl`/`Alt` modifiers
  were physically held down (they were misinterpreted as shortcut combos). The
  `SendEdits()` method now temporarily releases any held `VK_LCONTROL`,
  `VK_RCONTROL`, `VK_LMENU`, `VK_RMENU` before injecting characters, then
  re-presses them so holding Right Alt and typing repeatedly keeps working.
- **Stale `%APPDATA%` layouts after upgrade** — `AutoMigration::SeedLayouts()`
  previously used `fs::copy_options::skip_existing`, so upgrading from v1.0.0
  left old layout files (without AltGr mappings) in place. The seeder now
  compares `meta.version` from both the bundled and user layout JSON files; when
  the bundled version is strictly greater, the user file is backed up to
  `<id>.json.bak` and replaced with the newer bundled version.

### Added
- `core::Migration::planLayoutUpgrade()` — pure function that returns layout ids
  whose bundled `meta.version` exceeds the user's installed version.
- 3 new unit tests for version-aware layout upgrade planning:
  `Migration_LayoutUpgrade_NewerBundledUpgrades`,
  `Migration_LayoutUpgrade_EqualOrHigherUserPreserved`,
  `Migration_LayoutUpgrade_MissingUserNotUpgraded`.

## [1.1.1] — 2026-11-25

### Fixed
- **Duplicate `"OEM_2"` key** in `old_uyghur_qwerty.json` — JSON parsing silently
  dropped the first `"OEM_2"` entry (`altgr: "U+0640"`), so Tatweel was
  unreachable. Merged into a single entry with `altgr: { "compose": true }`;
  Tatweel is now on `AltGr+\` and via compose (`AltGr+/` → `J`).
- **Misleading comments** in `old_uyghur.json` — corrected references to
  `AltGr+M` and `AltGr+/` for Tatweel/Manichaean to reflect actual compose
  sequences.
- **Compose prefix collision** — Manichaean Double Dot (`U+10AF2`) compose
  changed from single-key `M` (`U+10F79`) to two-key `M M` to avoid ambiguity
  with the `M+L` (Mem+Lesh) ligature compose sequence.

### Added
- **Dotted Circle (`U+25CC`)** on `AltGr+[` and via compose (`AltGr+/` → `;`)
  in both layouts — for typing standalone combining diacritics.
- **Direct `AltGr` mappings** in both layouts: `AltGr+\` → Tatweel (`U+0640`),
  `AltGr+;` → Manichaean Double Dot (`U+10AF2`), `AltGr+[` → Dotted Circle
  (`U+25CC`), `AltGr+T` → Tatweel, `AltGr+M` → Manichaean, `AltGr+J` → ZWJ,
  `AltGr+N` → ZWNJ (phonetic layout only).
- **ZWNJ/ZWJ compose fallbacks** in QWERTY layout: `AltGr+/` → `A` → ZWNJ,
  `AltGr+/` → `Shift+;` → ZWJ.
- Full dead-key coverage for all 18 letters in both `dots_above` and
  `dots_below` dead keys in `old_uyghur_qwerty.json` (was only 6 letters).

### Changed
- Phonetic layout bumped from v5 to v6; QWERTY layout from v2 to v3.
- Both layouts now have **100% parity** with each other and full coverage of
  QochoOldUyghur-Regular v1.000 (31 typable codepoints).

## [1.1.0] — 2026-11-24

### Added
- **Text-shaping controls on AltGr layer**: ZWJ (`AltGr+=`), ZWNJ (`AltGr+-`),
  Arabic Tatweel/kashida (`AltGr+/`), and Manichaean punctuation (U+10AF2) via
  compose sequence — essential for controlling OpenType positional forms
  (`.init`, `.medi`, `.fina`) and ligatures in Old Uyghur fonts.
- **5 ligature compose shortcuts** (via `AltGr+/` then two keys): Kaph+Lesh,
  Kaph+Waw, Mem+Lesh, Pe+Lesh, Pe+Waw — triggers the font's `rlig`/`ccmp`
  ligature glyphs.
- **`dots_below` dead key** on `Shift+backtick` — mirrors the existing
  `dots_above` dead key, adding TWO DOTS BELOW (U+10F85) to any letter.
- **Expanded `dots_above` dead key** to cover all 18 Old Uyghur letters
  (previously only Aleph, Yodh, Nun).
- Quick-access combining marks on `,` (DOT ABOVE) and `.` (TWO DOTS ABOVE).

### Changed
- Phonetic layout (`old_uyghur.json`) bumped from v4 to v5.
- QWERTY layout (`old_uyghur_qwerty.json`) bumped from v1 to v2.
- Both layouts now expose all typable codepoints in QochoOldUyghur-Regular
  v1.000 (26 Old Uyghur + 4 shaping controls + Manichaean punctuation).

### Notes
- The 109 glyphs in QochoOldUyghur-Regular include 50 positional forms and 22
  ligatures that are automatically selected by OpenType shaping (`init`, `medi`,
  `fina`, `rlig`, `ccmp` features) — they do not need separate key mappings.
- For best rendering, use LibreOffice Writer or a browser (Firefox/Chrome) which
  have full HarfBuzz OpenType shaping support for SMP scripts.

## [1.0.0] — 2026-07-09

First stable release. A 100% offline, native Win32/C++20 keyboard and input
method for the **Old Uyghur** script (Unicode `U+10F70–U+10F89`), with a full
layout system, a graphical layout designer, an installer/release pipeline, and
an optional native TSF IME. No Python/.NET/Java or external runtime.

### Added
- **Mapping core** (`src/core/`, Win32-free, unit-tested): `KeyboardLayout`,
  `LayoutParser`, `LayoutValidator`, `LayoutRegistry`, `KeyboardLayoutManager`,
  `Composer` (dead keys, compose sequences, ligatures, NFC reconciliation),
  `Normalizer`, `Unicode`, `VirtualKeys`.
- **Keyboard hook backend**: global `WH_KEYBOARD_LL` + `SendInput`
  (`KEYEVENTF_UNICODE`), system-tray app with enable toggle and live layout
  switching, hot-reload of layout files.
- **JSON layout format**: four modifier levels (Base/Shift/AltGr/Shift+AltGr),
  dead keys, compose sequences, ligatures, Caps-Lock policy, metadata; two
  bundled layouts (`old_uyghur`, `old_uyghur_qwerty`).
- **Installer & packaging**: Inno Setup installer (per-user/per-machine, silent,
  upgrade-safe), portable ZIP, first-run installation detector + auto-migration,
  version marker, single-instance mutex.
- **Performance & hardening**: O(1) compose matching, allocation-light hot path,
  scalar/surrogate input validation, RAII Win32 wrappers, exception-safe scan,
  `Stopwatch` diagnostics + benchmark utility.
- **Release automation**: GitHub Actions (Debug+Release matrix, `ctest`,
  cppcheck, installer, portable ZIP, source archive, PDB, SHA-256 checksums,
  release notes, optional Authenticode signing), build provenance
  (`BuildInfo.hpp`: version + git hash + build number + timestamp).
- **Layout Designer** (`AncientUyghurDesigner.exe`): visual ANSI/ISO keyboard
  editor with per-level key editing, Unicode picker, live preview, validation
  panel, undo/redo, copy/paste, import/export, backup-before-save.
- **TSF IME** (`AncientUyghurTsf.dll`): native Text Services Framework input
  method as a second, optional backend (the hook remains the default fallback).

### Notes
- The keyboard-hook backend and the entire `core` are compiled and test-verified.
- The Layout Designer GUI and the TSF DLL are compile/link-verified; their
  interactive/registered runtime behavior should be validated on target Windows.

[1.2.2]: https://github.com/ozgur05/AncientUyghurKeyboard/releases/tag/v1.2.2
[1.2.1]: https://github.com/ozgur05/AncientUyghurKeyboard/releases/tag/v1.2.1
[1.2.0]: https://github.com/ozgur05/AncientUyghurKeyboard/releases/tag/v1.2.0
[1.1.3]: https://github.com/ozgur05/AncientUyghurKeyboard/releases/tag/v1.1.3
[1.1.1]: https://github.com/ozgur05/AncientUyghurKeyboard/releases/tag/v1.1.1
[1.1.0]: https://github.com/ozgur05/AncientUyghurKeyboard/releases/tag/v1.1.0
[1.0.0]: https://github.com/ozgur05/AncientUyghurKeyboard/releases/tag/v1.0.0
