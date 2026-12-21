# Ancient Uyghur Keyboard

A tiny, **100% offline** Windows tray application that lets you type in the
**Old Uyghur** script (Unicode block `U+10F70–U+10FAF`) in any application.

- Native Win32, **modern C++20**, **Win32 API only**
- **No** Python / Java / .NET / runtime installer — a single self-contained `.exe`
- Static CRT → **no VC++ redistributable** required
- UTF‑16 internally, full supplementary-plane (surrogate-pair) support
- Fast startup, small executable
- Runs in the system tray with distinct **ON / OFF** status icons; toggle with a
  double-click or **`Ctrl+Shift+U`** (configurable in `config.ini`)
- **JSON layout** with Shift/AltGr levels, dead keys, compose sequences,
  ligatures, and Caps-Lock policy — **hot-reloads** on save in both the hook
  app and the TSF IME
- Bundled **Qocho Old Uyghur Regular v1.002** (109 glyphs, calibrated `145 u`
  word spacing, full OpenType joining + GPOS mark anchors) and corrected **Noto Serif Old Uyghur**
- Bundled canonical **normalization** (combining-mark ordering + composition)
- Portable core with an automated test suite (runs in CI with MSVC `/W4 /WX` and
  GCC ASan/UBSan on every push)
- Branded **graphical Layout Designer** (renders Old Uyghur out of the box with
  no system font install required) and a native **TSF IME** backend

> **Version 1.2.2.** See the [changelog](CHANGELOG.md) and the
> [1.2.2 release notes](docs/RELEASE_NOTES_1.2.2.md).

## Documentation

| Doc | What's in it |
|---|---|
| [Architecture](docs/ARCHITECTURE.md) | Layered design, the core engine, the three frontends |
| [API Reference](docs/API_REFERENCE.md) | Public `core` classes and usage |
| [Developer Guide](docs/DEVELOPER_GUIDE.md) | Build, test, debug, package |
| [CI & Push](docs/CI_AND_PUSH.md) | Remote setup, CI pipeline, releases |
| [Roadmap](docs/ROADMAP.md) | What's next |
| [Release Notes 1.2.2](docs/RELEASE_NOTES_1.2.2.md) | Keyboard input, layout recovery, Designer and upgrade fixes |
| [Release Notes 1.2.1](docs/RELEASE_NOTES_1.2.1.md) | v1.2.1 patch release: bundled Qocho v1.002 calibrated word spacing |
| [Release Notes 1.2.0](docs/RELEASE_NOTES_1.2.0.md) | v1.2.0 overhaul highlights, Qocho v1.001, TSF & Designer fixes |
| [Contributing](CONTRIBUTING.md) · [Code of Conduct](CODE_OF_CONDUCT.md) · [Security](SECURITY.md) · [Support](SUPPORT.md) | Project policies |

---

## Input backends

The project has **two** ways to get Old Uyghur text into applications, both
driven by the same tested `core::Composer`:

1. **Keyboard hook (default, no install).** The app installs a global
   `WH_KEYBOARD_LL` hook; a mapped key is swallowed and the character injected
   via `SendInput`/`KEYEVENTF_UNICODE`. Nothing to register — just run the EXE.
   This is the automatic fallback and the path the whole test suite exercises.
2. **TSF text service (optional native IME).** `AncientUyghurTsf.dll` is a
   Text Services Framework input processor — a proper Windows IME you pick from
   the language bar. It integrates natively with modern apps (editing directly
   in the target document instead of synthesizing keystrokes). Being a COM
   server, it must be *registered* (see below), so it is opt-in.

### How the hook backend works

The app installs a global low-level keyboard hook (`WH_KEYBOARD_LL`). When
enabled, a mapped key is swallowed and the corresponding Old Uyghur character is
injected via `SendInput` with `KEYEVENTF_UNICODE`. This avoids COM/IME/KLC
registration entirely, so there is nothing to "install" — just run the EXE.

### Enabling the TSF IME

`AncientUyghurTsf.dll` is an in-process COM server implementing the standard TSF
text-service set (`ITfTextInputProcessor`, `ITfThreadMgrEventSink`,
`ITfKeyEventSink`, `ITfCompositionSink`) with a class factory and self-
registration. It self-registers the COM class, a language profile, and the
keyboard category. Register it (elevated) with:

```powershell
regsvr32 AncientUyghurTsf.dll        # install; regsvr32 /u to remove
```

then select **Ancient Uyghur (TSF)** from the Windows language/IME switcher. It
reads the same `%APPDATA%\AncientUyghurKeyboard\layouts` as the hook backend, so
layouts authored in the designer work in both. The hook keyboard remains
available as the automatic fallback and is unchanged by this feature.

```
key + modifiers ─▶ Composer (dead keys · compose · ligatures · NFC) ─▶ UTF-16 ─▶ SendInput
                      ▲
              KeyboardLayout ◀ Parser ◀ Validator ◀ Registry ◀ Manager ◀ layouts/*.json
```

### Architecture

The mapping logic lives in a **Win32-free core** (`src/core/`) so it can be
unit-tested on any platform; a thin Windows layer does the hooking and I/O.

| Module            | Responsibility                                             |
|-------------------|------------------------------------------------------------|
| `Application`     | Tray icon, layout-switch menu, message loop, hot-reload    |
| `KeyboardEngine`  | Low-level hook; modifier/Caps detection; `SendInput`       |
| `core::Composer`  | Dead keys, compose sequences, ligatures, NFC reconciliation|
| `core::KeyboardLayout` | Parsed layout: levels, dead keys, compose, ligatures  |
| `core::LayoutParser`   | JSON → layout (structural parsing)                    |
| `core::LayoutValidator`| Semantic checks: dead-key refs, dupes, compose ambiguity |
| `core::LayoutRegistry` | Discover `*.json` layouts in a directory              |
| `core::KeyboardLayoutManager` | Active layout + runtime switching + reload     |
| `core::Normalizer`     | Bundled canonical ordering + composition (NFC)        |
| `core::Unicode` / `core::vk` | UTF conversions; key-name ↔ VK resolution       |
| `Config` / `Logger` | Settings + logging under `%APPDATA%\AncientUyghurKeyboard` |

```
Application ─owns─▶ KeyboardLayoutManager ─owns─▶ LayoutRegistry ─▶ Parser + Validator
     │                        │  (active KeyboardLayout*, change callback)
     ├─ SetLayout ────────────┘────────────────▶ KeyboardEngine ─owns─▶ Composer
     └─ hot reload / tray menu ▶ switchTo(id) / refresh()
```

Switch layouts at runtime from the tray (right-click ▶ **Layout**). Add a
`.json` file to the `layouts\` folder and it appears in the menu automatically.

> **Normalization & ligature caveat.** Because a hook-based keyboard cannot read
> the target app's text buffer, cross-keystroke normalization/ligatures are
> reconciled by emitting Backspaces against a locally-tracked window. This is
> best-effort and editor-dependent. Full Unicode NFC needs the whole UCD; the
> bundled table covers Old Uyghur marks + common Latin and is extensible.

---

## Performance, reliability & security

**Performance**

- Compose sequences share a prefix tree. Lookup time scales with the length of
  the input buffer. Index space grows linearly with the total sequence length.
- UTF-16 generation and the composer's reconciliation buffer **`reserve()`**
  up front to avoid reallocation churn.
- VK→codepoint lookup is an `unordered_map` (O(1)); layouts are parsed once and
  cached per active layout; the registry lists metadata without keeping every
  file resident.
- A **benchmark** target (`auk_bench`) times UTF-16 conversion, compose lookup,
  and layout parsing — build with `-DAUK_BUILD_BENCH=ON` (default) and run it.

**Reliability**

- A malformed layout file is reported and **skipped**; the manager falls back to
  the first valid layout, or to pass-through typing if none load.
- A hot-reload that fails to parse **keeps the previous layout** and notifies.
- `config.ini` parsing tolerates junk lines; a missing config yields defaults.
- Win32 handles use **RAII** wrappers (`ScopedHandle`, `ScopedMenu`) so the
  single-instance mutex and tray menus can't leak; the registry scan is fully
  exception-safe.

**Security and input validation**

- All JSON is validated; codepoints must be **valid Unicode scalar values** —
  out-of-range values and **lone surrogates** are rejected by both the parser
  and the validator, so malformed UTF-16 can never be injected.
- Layout ids are constrained to plain file stems (no path separators), so a
  layout name can't escape the layouts directory.
- Integer parsing is range-checked; text handling is `std::string`/`vector`
  based (no manual buffer arithmetic).

**Diagnostics.** Startup time is logged on every launch. Set the environment
variable **`AUK_DIAG=1`** to log per-keystroke hook timing (trace level) for
latency investigation.

---

## Build

### Requirements
- Windows 10 or 11
- Visual Studio 2022 (MSVC toolset) or Build Tools — **or** MinGW-w64 (GCC 13+)
- CMake ≥ 3.20

Set `-DAUK_WERROR=ON` to treat compiler warnings as errors. On Windows,
CTest also checks settings, layout upgrades and the TSF DLL's COM lifetime.
These tests do not register the IME.

The single source of truth for the version is the top-level **`VERSION`**
file (read by CMake, `AppVersion.hpp`, the installer, and CI).

### Commands
```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure   # run unit tests
```

The executable is produced at `build\Release\AncientUyghurKeyboard.exe` with a
`layouts\` folder copied alongside it.

The portable core (`src/core/`) and its tests build on any platform, so you can
run the test suite without Windows:
```bash
cmake -S . -B build && cmake --build build && ctest --test-dir build
```

### Building the installer & portable ZIP

Stage the payload, then build the two packages (matches what CI does):
```powershell
# 1. Stage payload
mkdir dist
copy build\Release\AncientUyghurKeyboard.exe dist\
copy build\Release\AncientUyghurDesigner.exe dist\
copy build\Release\AncientUyghurTsf.dll dist\
xcopy /E /I layouts dist\layouts
xcopy /E /I fonts dist\fonts
copy LICENSE dist\LICENSE ; copy README.md dist\README.md

# 2. Installer (needs Inno Setup 6: `choco install innosetup`)
iscc "/DAppVersion=$(Get-Content VERSION)" "/DSourceDir=..\dist" installer\AncientUyghurKeyboard.iss
#    -> installer\Output\AncientUyghurKeyboard_Setup.exe

# 3. Portable ZIP (payload + portable.ini)
copy installer\portable.ini dist\portable.ini
Compress-Archive dist\* AncientUyghurKeyboard_Portable.zip
```

---

## Usage

1. Run `AncientUyghurKeyboard.exe`. A tray icon appears.
2. Typing is **enabled** by default. Double-click the tray icon (or use the
   right-click menu) to toggle on/off.
3. Right-click ▶ **Exit** to quit.

Settings persist to `%APPDATA%\AncientUyghurKeyboard\config.ini`.
Logs are written to `%APPDATA%\AncientUyghurKeyboard\app.log`.

---

## Installation & deployment

Two ways to run it — both 100% offline, no Python/.NET/Java or runtime.

### Installer (recommended)

Run **`AncientUyghurKeyboard_Setup.exe`**. Choose a per-user installation
without admin rights or an elevated installation for all users. Setup detects
previous versions and upgrades them in place. You can add a Desktop shortcut
and enable **Run at Sign-in**. The tray menu controls the same sign-in setting.

The installed app keeps settings and layouts under
`%APPDATA%\AncientUyghurKeyboard`. Uninstalling the app leaves these files in place.

### Portable version

Download the **portable ZIP** and extract it anywhere (USB stick, network
share, a folder you control). Because it contains a `portable.ini` marker, the
app keeps `config.ini`, `app.log`, the version marker, and `layouts\` **next to
the executable** instead of `%APPDATA%`. Delete `portable.ini` to switch it back
to per-user mode.

### Upgrading

Run the newer installer. On launch, the installed app updates the settings
format when needed and copies missing bundled layouts into your layouts folder.
If a bundled file has a higher `meta.version` than a valid user file with the
same name, the app backs up the user file as `.json.bak` before replacing it.
It skips unreadable or invalid user layouts and stops the replacement if the
backup fails. To keep a custom variant, give it a separate filename and ID.

For a portable upgrade, extract to a new folder and copy your settings and
custom layouts across. Extracting over an existing copy can overwrite its
layouts. When an older app detects a newer installation, it leaves the version
marker and settings file unchanged.

### Uninstalling

Use **Settings ▶ Apps** or the Start-Menu *Uninstall* entry. To also remove your
settings, delete `%APPDATA%\AncientUyghurKeyboard` afterwards (for the portable
version, just delete the folder).

### Silent install / uninstall

The installer is standard Inno Setup, so unattended deployment works out of the
box:

```powershell
# Silent per-machine install (elevated), with a Desktop icon:
AncientUyghurKeyboard_Setup.exe /VERYSILENT /ALLUSERS /TASKS="desktopicon" /NORESTART

# Silent per-user install (no admin):
AncientUyghurKeyboard_Setup.exe /VERYSILENT /CURRENTUSER

# Silent uninstall:
"%ProgramFiles%\AncientUyghurKeyboard\unins000.exe" /VERYSILENT
```

`/SILENT` shows a progress bar; `/VERYSILENT` shows nothing. Exit code 0 = success.

---

## Adding / editing layouts

Choose **Open Layouts Folder** in the tray menu to find the active JSON files.
The installed app uses `%APPDATA%\AncientUyghurKeyboard\layouts`. A portable
copy uses the `layouts` folder beside the executable. Both input backends check
for changes to filenames, file sizes and modification times. If a save is
incomplete, the previous layout stays active. Select a layout again in the tray
to force a reload if your editor preserves both file size and timestamp.

Use `"U+XXXX"`, `"0xXXXX"`, a decimal number or literal text for key output.
In a dead key's compose table, `"1"` matches the digit. Use `"U+0001"` for
the control character.

```jsonc
{
  "meta": {
    "id": "old_uyghur",                 // stable identifier (defaults to filename stem)
    "name": "Old Uyghur (Phonetic)",    // display name (tray menu)
    "language": "oui",                  // BCP-47 / ISO 639-3 language tag
    "description": "Phonetic layout…",  // free text
    "author": "KutadguBilim",           // author credit
    "version": 4                        // integer layout version
  },
  "behavior": { "caps_mode": "ignore", "normalize": true },
  "keys": {
    "A": { "base": "U+10F70" },
    "S": { "base": "U+10F7B", "shift": "U+10F7F" },        // Shift level
    "OEM_2": { "base": "/", "altgr": { "compose": true } }, // AltGr starts a compose seq
    "OEM_4": { "base": "U+10F82", "shift": "U+10F84" },
    "OEM_3": { "base": { "dead": "dots_above" } }           // dead key
  },
  "dead_keys": {
    "dots_above": {
      "standalone": "U+10F84",
      "compose": { "U+10F70": ["U+10F70", "U+10F84"] }
    }
  },
  "ligatures": [ { "sequence": ["U+10F78","U+10F70"], "result": ["U+10F78","U+10F70"] } ],
  "compose_sequences": [ { "keys": ["U+10F70","U+10F76"], "output": ["U+10F70","U+10F84"] } ]
}
```

The `meta` object supports `id`, `name`, `language`, `description`, `author` and
`version`. The version must be an integer from 0 to 1,000,000.

**Per key** (`keys`): the four modifier levels `base`, `shift`, `altgr`,
`shift_altgr`; each level is an output (literal string, `"U+XXXX"`/`"0xXXXX"`
codepoint token, or an array of codepoints) **or** an action object
`{ "dead": "<id>" }` / `{ "compose": true }`. Letter keys are governed by
`behavior.caps_mode` (`ignore` | `shift_letters` | `invert`).

**Validation.** Layouts are parsed then semantically validated: duplicate key
mappings and dangling dead-key references are **errors** (the layout is
rejected); duplicate glyphs, unknown key names, and ambiguous compose sequences
are **warnings** (logged, layout still loads). Invalid layouts appear greyed-out
in the tray menu.

Set `layout=<id>` in `config.ini` or select a layout in the tray menu. The ID
comes from `meta.id` or the filename stem. The two bundled layouts are
`old_uyghur.json` (phonetic) and `old_uyghur_qwerty.json` (positional).

---

## Layout Designer (graphical editor)

A separate GUI editor, **`AncientUyghurDesigner.exe`**, ships beside the app.
Open it from the tray menu (**Layout Designer…**) or run it directly. It edits
the same JSON layout files, so anything you create loads straight into the
keyboard.

**Window:** a visual **ANSI/ISO keyboard canvas** (switch via *View*), a **layer
selector** (Base / Shift / AltGr / Shift+AltGr), a **live-typing preview** (type
into it to see the active layout compose real output), and a **validation
panel** listing errors/warnings as you edit. Undo/redo, copy/paste of a whole
key's mappings, and recent files are on the *Edit* and *File* menus.

### Creating a new layout

1. **File ▸ New**, then **Layout ▸ Metadata…** to set the identifier, name,
   language, author, version, and description.
2. Click a key on the canvas (or double-click to edit it). In the **Edit Key**
   dialog set each modifier level to *Emit* (type/pick code points), *Dead key*
   (name a dead-key class), or *Compose*. Use **Pick…** to search Unicode by
   **name** or **code point** (SMP fully supported) and insert it.
3. Watch the **validation panel** — duplicate mappings, dangling dead keys,
   non-scalar code points, and ambiguous compose sequences are flagged live.
4. **File ▸ Save As…** into the layouts folder (the dialog defaults there). The
   running keyboard hot-reloads it automatically; pick it from the tray
   **Layout** submenu to switch.

### Editing / importing / exporting

- **Edit an existing layout:** **File ▸ Open…** (or **Import…**) a `.json`,
  change it, **Save**. A `.bak` copy of the previous file is written first.
- **Export:** **File ▸ Export…** writes the current layout to any path without
  changing the working file.
- **Duplicate:** **Layout ▸ Duplicate…** clones the current mappings under a new
  id/name so you can save it as a variant.

### Best practices

- Give every layout a unique, lowercase `id` (it becomes the file stem and the
  tray label). Keep `id` free of spaces and path separators.
- Bump `version` when you change a published layout.
- Prefer **code points** (`U+10F70`) over literal characters for clarity, and
  keep the validation panel clean before saving — errors mean the file will be
  rejected on load.
- Save into `%APPDATA%\AncientUyghurKeyboard\layouts` so the keyboard picks the
  layout up without a restart.

---

## Continuous integration

`.github/workflows/build.yml` runs on `windows-latest` + MSVC in three jobs:

- **build** — a Debug + Release matrix; each configuration is compiled and the
  full `ctest` suite is run (any failing test fails the job).
- **quality** — cppcheck static analysis (advisory). `.clang-format` and
  `.clang-tidy` are included for local linting/formatting.
- **package** — builds Release, then produces the complete release set: the
  **installer** (Inno Setup), **portable ZIP**, **source archive**, Release
  **PDB** symbols, generated **ReleaseNotes.md**, and **SHA256SUMS.txt**;
  optionally **code-signs** the binaries (Authenticode, if the signing secret is
  configured); and runs `scripts/verify-release.ps1` as a gate.

Each build embeds provenance (version + git short hash + CI build number, via
`BuildInfo.hpp`) that the app logs at startup. Pushing a version tag (e.g.
`v0.4.0`) publishes a **GitHub Release** with the installer, portable/source
ZIPs, and checksums attached.

See [`docs/CI_AND_PUSH.md`](docs/CI_AND_PUSH.md) for creating the remote,
pushing, tagging a release, configuring optional code signing, and what to watch
on the first CI run.

---

## Bundled Old Uyghur Fonts

Two ready-to-use OpenType Old Uyghur fonts are bundled in `fonts/`:

- **`fonts/QochoOldUyghur-Regular.ttf` (`v1.002`, recommended)** — Complete 109-glyph OpenType typeface covering `U+10F70–U+10FAF`, Manichaean Double Dot Within Dot (`U+10AF2`), Tatweel (`U+0640`), Dotted Circle (`U+25CC`), ZWJ (`U+200D`), ZWNJ (`U+200C`), and No-Break Space (`U+00A0`), with calibrated `145 u` (`0.145 em`) word-space metrics (`U+0020`, `U+00A0`), full contextual joining (`init`, `medi`, `fina`, `rclt`), ligatures (`rlig`, `dlig`), and `abvm`/`blwm`/`mark` GPOS mark anchoring. The Setup installer offers to install **Qocho Old Uyghur Regular v1.002** automatically, and the Layout Designer loads it privately out of the box.
- **`fonts/NotoSerifOldUyghur-Regular.ttf`** — Corrected edition of Noto Serif Old Uyghur (uninstall any older system copy before installing to avoid version conflicts).

For the best typing and OpenType shaping experience, **LibreOffice Writer**, **Firefox/Chrome/Edge**, or **XeLaTeX/LuaLaTeX** are recommended.

---

## License

MIT — see `LICENSE`.
