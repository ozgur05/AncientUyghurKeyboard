# Release Notes — v1.2.1

**Ancient Uyghur Keyboard 1.2.1** is a patch release that updates the bundled **Qocho Old Uyghur Regular** typeface from `v1.001` to **`v1.002`** to correct excessive inter-word spacing while keeping all keyboard functionality completely unchanged.

## Summary of Changes

### 1. Updated Bundled Font: `Qocho Old Uyghur Regular v1.002`
- Updated bundled `fonts/QochoOldUyghur-Regular.ttf` from `v1.001` to **[`QochoOldUyghur-Regular v1.002`](https://github.com/ozgur05/QochoOldUyghur-regular/releases/tag/v1.002)** (`SHA-256: ab004593f93dc41a275c18cfa09d2c29e97edd1f502abee708eee12c54fac232`).
- **Corrected excessive inter-word spacing:** Calibrated the advance widths of `U+0020` (`SPACE`) and `U+00A0` (`NO-BREAK SPACE`) from `200` font units (`0.200 em`) to **`145` font units (`0.145 em`, `-27.5%`)**, aligning inter-word spacing proportions with F. W. K. Müller's classical *Uigurica [I]* (1908) typesetting relative to the script's above-baseline letter height and `85 u` baseline ribbon.
- **100% glyph & OpenType shaping preservation:** All `109` glyph outlines, Bézier control points, non-space advance widths, horizontal side bearings (including `peuyg.fina`, `kaphuyg.fina_leshuyg.fina`, and `peuyg.fina_leshuyg.fina`), `cmap`, and OpenType layout tables (`GSUB`, `GPOS`, `GDEF`) are byte-for-byte identical to `v1.001`.
- **Clean font upgrade in `AncientUyghurKeyboard_Setup.exe`:** Updated the Inno Setup font installation task so upgrading over a previous `v1.2.0` install replaces `{autofonts}\QochoOldUyghur-Regular.ttf` with `v1.002`.

### 2. Unchanged Keyboard Behavior & Layout Compatibility
- **No changes** to keyboard mappings (`old_uyghur.json`, `old_uyghur_qwerty.json`), shortcuts (`Ctrl+Shift+U`, `AltGr`), dead-key/compose composition logic (`core::Composer`), NFC normalization, global `WH_KEYBOARD_LL` hook behavior, native `AncientUyghurTsf.dll` TSF IME behavior, or Layout Designer functionality.
- Added automated SFNT metric regression test (`V120_BundledQochoV1002SpaceMetricsAndProtectedGlyphs`, bringing the portable test suite to **125 tests**).

## Distribution Packages

| File | Description |
| :--- | :--- |
| `AncientUyghurKeyboard_Setup.exe` | Windows Setup installer (per-user or all-users, optional automatic `Qocho Old Uyghur Regular v1.002` font installation) |
| `AncientUyghurKeyboard_Portable.zip` | Zero-install portable package (stores settings beside `AncientUyghurKeyboard.exe` via `portable.ini`) |
| `AncientUyghurKeyboard-Windows.zip` | Standard Windows binary bundle (`AncientUyghurKeyboard.exe`, `AncientUyghurDesigner.exe`, `AncientUyghurTsf.dll`, `layouts/`, `fonts/`) |
| `AncientUyghurKeyboard_Source.zip` | Complete C++20 / Win32 source archive at tag `v1.2.1` |
| `SHA256SUMS.txt` | SHA-256 checksums for all published archives |
