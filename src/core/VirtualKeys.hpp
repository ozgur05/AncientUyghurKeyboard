// VirtualKeys.hpp — portable virtual-key names <-> codes.
//
// The numeric values match the Win32 VK_* codes exactly (the values delivered
// by KBDLLHOOKSTRUCT::vkCode), but this header intentionally does NOT include
// <windows.h>, so the layout core and its tests stay platform-independent.
//
// Layout JSON files address keys by name ("A", "Space", "OEM_1", "OEM_102",
// "0xBA"), which we resolve to codes here using locale-independent ASCII rules.
#pragma once

#include "Ascii.hpp"

#include <string>
#include <cstdint>
#include <cstdio>
#include <optional>

namespace core::vk {

// Codes identical to the Win32 VK_* set we care about.
enum : unsigned {
    Back      = 0x08, // Backspace
    Tab       = 0x09,
    Enter     = 0x0D,
    Shift     = 0x10,
    Control   = 0x11,
    Menu      = 0x12, // Alt
    Capital   = 0x14, // Caps Lock
    Escape    = 0x1B,
    Space     = 0x20,

    Key0 = 0x30, Key1, Key2, Key3, Key4, Key5, Key6, Key7, Key8, Key9,
    KeyA = 0x41, KeyB, KeyC, KeyD, KeyE, KeyF, KeyG, KeyH, KeyI, KeyJ,
    KeyK, KeyL, KeyM, KeyN, KeyO, KeyP, KeyQ, KeyR, KeyS, KeyT,
    KeyU, KeyV, KeyW, KeyX, KeyY, KeyZ,

    LWin = 0x5B, RWin = 0x5C,

    Numpad0 = 0x60, Numpad1, Numpad2, Numpad3, Numpad4,
    Numpad5, Numpad6, Numpad7, Numpad8, Numpad9,
    Multiply = 0x6A, Add = 0x6B, Separator = 0x6C,
    Subtract = 0x6D, Decimal = 0x6E, Divide = 0x6F,

    // OEM keys on US / ISO layouts:
    OEM_1      = 0xBA, // ;:
    OEM_Plus   = 0xBB, // =+
    OEM_Comma  = 0xBC, // ,<
    OEM_Minus  = 0xBD, // -_
    OEM_Period = 0xBE, // .>
    OEM_2      = 0xBF, // /?
    OEM_3      = 0xC0, // `~
    OEM_4      = 0xDB, // [{
    OEM_5      = 0xDC, // backslash | (or #~ on ISO)
    OEM_6      = 0xDD, // ]}
    OEM_7      = 0xDE, // '"
    OEM_8      = 0xDF, // miscellaneous OEM
    OEM_102    = 0xE2, // ISO 102nd key (<>| next to Left Shift)
};

// Generic and side-specific Shift, Ctrl and Alt codes, plus both Windows keys and Caps.
inline bool isModifier(unsigned code)
{
    return code == Shift || code == Control || code == Menu || code == Capital ||
           code == LWin || code == RWin || (code >= 0xA0 && code <= 0xA5);
}

// Parse "0x1B" / "27" numeric spellings. Returns nullopt on failure or out-of-range VK.
inline std::optional<unsigned> parseNumeric(const std::string& s)
{
    if (s.empty() || s[0] == '+' || s[0] == '-') return std::nullopt;
    try {
        size_t idx = 0;
        unsigned long v = 0;
        if (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
            for (size_t i = 2; i < s.size(); ++i)
                if (!ascii::isHexDigit(s[i])) return std::nullopt;
            v = std::stoul(s.substr(2), &idx, 16);
            idx += 2;
        } else {
            for (char c : s)
                if (!ascii::isDigit(c)) return std::nullopt;
            v = std::stoul(s, &idx, 10);
        }
        if (idx != s.size() || v < 0x01 || v > 0xFE) return std::nullopt;
        return static_cast<unsigned>(v);
    } catch (...) {
        return std::nullopt;
    }
}

// Resolve a key name from a layout file to a VK code.
// Accepts: single chars A-Z / 0-9, friendly names, "OEM_1"-style, and numerics.
inline std::optional<unsigned> fromName(const std::string& raw)
{
    if (raw.empty()) return std::nullopt;

    // Locale-independent ASCII uppercase copy (safe in tr_TR and all locales).
    const std::string s = ascii::upper(raw);

    // Single character letter/digit.
    if (s.size() == 1) {
        char c = s[0];
        if (c >= 'A' && c <= 'Z') return static_cast<unsigned>(KeyA + (c - 'A'));
        if (c >= '0' && c <= '9') return static_cast<unsigned>(Key0 + (c - '0'));
    }

    // Friendly names.
    if (s == "SPACE")                       return Space;
    if (s == "ENTER" || s == "RETURN")      return Enter;
    if (s == "TAB")                         return Tab;
    if (s == "BACKSPACE" || s == "BACK")    return Back;
    if (s == "ESC" || s == "ESCAPE")        return Escape;
    if (s == "CAPSLOCK" || s == "CAPITAL")  return Capital;

    // OEM_n style.
    if (s == "OEM_1")      return OEM_1;
    if (s == "OEM_2")      return OEM_2;
    if (s == "OEM_3")      return OEM_3;
    if (s == "OEM_4")      return OEM_4;
    if (s == "OEM_5")      return OEM_5;
    if (s == "OEM_6")      return OEM_6;
    if (s == "OEM_7")      return OEM_7;
    if (s == "OEM_8")      return OEM_8;
    if (s == "OEM_102")    return OEM_102;
    if (s == "OEM_PLUS")   return OEM_Plus;
    if (s == "OEM_MINUS")  return OEM_Minus;
    if (s == "OEM_COMMA")  return OEM_Comma;
    if (s == "OEM_PERIOD") return OEM_Period;

    // Named punctuation aliases (nicer to read in JSON).
    if (s == "SEMICOLON")                  return OEM_1;
    if (s == "SLASH")                      return OEM_2;
    if (s == "BACKTICK" || s == "GRAVE")   return OEM_3;
    if (s == "LBRACKET")                   return OEM_4;
    if (s == "BACKSLASH")                  return OEM_5;
    if (s == "RBRACKET")                   return OEM_6;
    if (s == "QUOTE" || s == "APOSTROPHE") return OEM_7;
    if (s == "ISO_BACKSLASH")              return OEM_102;
    if (s == "EQUALS" || s == "PLUS")      return OEM_Plus;
    if (s == "MINUS" || s == "DASH")       return OEM_Minus;
    if (s == "COMMA")                      return OEM_Comma;
    if (s == "PERIOD" || s == "DOT")       return OEM_Period;

    // Numpad digits & operators.
    if (s.rfind("NUMPAD", 0) == 0 && s.size() == 7 && s[6] >= '0' && s[6] <= '9')
        return static_cast<unsigned>(Numpad0 + (s[6] - '0'));
    if (s == "MULTIPLY" || s == "NUMPAD_MULTIPLY")   return Multiply;
    if (s == "ADD" || s == "NUMPAD_ADD")             return Add;
    if (s == "SEPARATOR" || s == "NUMPAD_SEPARATOR") return Separator;
    if (s == "SUBTRACT" || s == "NUMPAD_SUBTRACT")   return Subtract;
    if (s == "DECIMAL" || s == "NUMPAD_DECIMAL")     return Decimal;
    if (s == "DIVIDE" || s == "NUMPAD_DIVIDE")       return Divide;

    // Numeric fallback ("0xBA", "186").
    return parseNumeric(raw);
}

// Is this VK an ASCII letter key (A-Z)? Used for Caps Lock logic.
inline bool isLetter(unsigned vk) { return vk >= KeyA && vk <= KeyZ; }

// Canonical name for a VK code, suitable for writing back into a layout file.
// Letters/digits return their single character; known keys return the same
// spelling fromName() accepts; anything else returns "0xNN". fromName(toName(v))
// == v for every value this project maps.
inline std::string toName(unsigned vk)
{
    if (vk >= KeyA && vk <= KeyZ) return std::string(1, static_cast<char>('A' + (vk - KeyA)));
    if (vk >= Key0 && vk <= Key9) return std::string(1, static_cast<char>('0' + (vk - Key0)));
    switch (vk) {
        case Space:      return "Space";
        case Enter:      return "Enter";
        case Tab:        return "Tab";
        case Back:       return "Backspace";
        case Escape:     return "Escape";
        case Capital:    return "CapsLock";
        case OEM_1:      return "OEM_1";
        case OEM_2:      return "OEM_2";
        case OEM_3:      return "OEM_3";
        case OEM_4:      return "OEM_4";
        case OEM_5:      return "OEM_5";
        case OEM_6:      return "OEM_6";
        case OEM_7:      return "OEM_7";
        case OEM_8:      return "OEM_8";
        case OEM_102:    return "OEM_102";
        case OEM_Plus:   return "OEM_PLUS";
        case OEM_Minus:  return "OEM_MINUS";
        case OEM_Comma:  return "OEM_COMMA";
        case OEM_Period: return "OEM_PERIOD";
        case Multiply:   return "NUMPAD_MULTIPLY";
        case Add:        return "NUMPAD_ADD";
        case Separator:  return "NUMPAD_SEPARATOR";
        case Subtract:   return "NUMPAD_SUBTRACT";
        case Decimal:    return "NUMPAD_DECIMAL";
        case Divide:     return "NUMPAD_DIVIDE";
        default: break;
    }
    if (vk >= Numpad0 && vk <= Numpad9)
        return std::string("NUMPAD") + static_cast<char>('0' + (vk - Numpad0));
    // Fallback: hex numeric, which fromName() also accepts.
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%02X", vk);
    return std::string(buf);
}

} // namespace core::vk
