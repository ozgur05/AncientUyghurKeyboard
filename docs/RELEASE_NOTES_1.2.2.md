# Ancient Uyghur Keyboard 1.2.2

This patch fixes keyboard input, layout recovery and editing on Windows. Both bundled layouts and fonts are unchanged from 1.2.1.

## What changed

- Holding the toggle shortcut now switches the keyboard once per press. Dead keys handle digit triggers and unmapped AltGr+Space correctly.
- The optional TSF input method checks the text at the caret before replacing a previous character. If the text differs, it inserts the new character on its own.
- The keyboard keeps the last working layout during an incomplete save and reloads it after repair. Renaming, copying or removing layouts now updates the available choices reliably.
- Layout Designer respects the caret, selection, paste and undo in the live preview. Long mappings survive editing, and undoing back to the saved version clears the unsaved indicator.
- Layout upgrades and Designer saves require a successful backup before replacing an existing layout. Running an older version leaves newer settings intact.
- Setup and the tray menu share the **Run at Sign-in** setting.
- Large compose tables use less memory. The MinGW-w64 build now links both apps and the TSF DLL without extra MinGW runtime DLLs.

## Upgrading

For a normal installation, close the running keyboard and run **AncientUyghurKeyboard_Setup.exe**. For a portable upgrade, extract **AncientUyghurKeyboard_Portable.zip** into a new folder, then copy your settings and custom layouts across.

**Custom layouts** now reject malformed UTF-8, conflicting actions and invalid version numbers. If present, `meta.version` must be an integer from 0 to 1,000,000. In a dead key's compose table, `"1"` matches the digit. Use `"U+0001"` for the control character.

## Downloads

| File | Use |
| --- | --- |
| `AncientUyghurKeyboard_Setup.exe` | Windows x64 installer with optional Qocho font installation |
| `AncientUyghurKeyboard_Portable.zip` | Run from a writable folder and keep settings there |
| `AncientUyghurKeyboard-Windows.zip` | Windows binaries with per-user settings |
| `AncientUyghurKeyboard_Source.zip` | Source code for this release |
| `SHA256SUMS.txt` | SHA-256 checksums for the installer and all three ZIP files |

[Full changes since 1.2.1](https://github.com/ozgur05/AncientUyghurKeyboard/compare/v1.2.1...v1.2.2)
