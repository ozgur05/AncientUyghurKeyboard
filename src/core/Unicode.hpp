// Unicode.hpp — portable, header-only UTF-8 / UTF-16 / UTF-32 conversions.
//
// Win32-free so the mapping core and its unit tests build on any platform.
// All functions are total: invalid input is replaced with U+FFFD rather than
// throwing, which matches how a keyboard must behave (never crash on a key).
#pragma once

#include <string>
#include <cstdint>

namespace core::unicode {

constexpr char32_t kReplacement = 0xFFFD;

inline bool isSurrogate(char32_t cp)     { return cp >= 0xD800 && cp <= 0xDFFF; }
inline bool isHighSurrogate(char32_t cp) { return cp >= 0xD800 && cp <= 0xDBFF; }
inline bool isLowSurrogate(char32_t cp)  { return cp >= 0xDC00 && cp <= 0xDFFF; }
inline bool isValidScalar(char32_t cp)   { return cp <= 0x10FFFF && !isSurrogate(cp); }

// --- UTF-32 codepoint -> UTF-16 code units (1 or 2). Returns unit count. -----
inline int toUtf16(char32_t cp, char16_t out[2])
{
    if (!isValidScalar(cp)) cp = kReplacement;
    if (cp <= 0xFFFF) {
        out[0] = static_cast<char16_t>(cp);
        return 1;
    }
    cp -= 0x10000;
    out[0] = static_cast<char16_t>(0xD800 + (cp >> 10));
    out[1] = static_cast<char16_t>(0xDC00 + (cp & 0x3FF));
    return 2;
}

// --- Append one codepoint to a UTF-8 string. --------------------------------
inline void appendUtf8(std::string& s, char32_t cp)
{
    if (!isValidScalar(cp)) cp = kReplacement;
    if (cp <= 0x7F) {
        s += static_cast<char>(cp);
    } else if (cp <= 0x7FF) {
        s += static_cast<char>(0xC0 | (cp >> 6));
        s += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp <= 0xFFFF) {
        s += static_cast<char>(0xE0 | (cp >> 12));
        s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        s += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        s += static_cast<char>(0xF0 | (cp >> 18));
        s += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        s += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

// --- Append one codepoint to a UTF-16 string. -------------------------------
inline void appendUtf16(std::u16string& s, char32_t cp)
{
    char16_t units[2];
    int n = toUtf16(cp, units);
    for (int i = 0; i < n; ++i) s += units[i];
}

// Consume one scalar or one malformed prefix. Leave the first unrelated
// byte for the next call, including when a truncated sequence ends in ASCII.
inline bool readUtf8(const std::string& s, size_t& i, char32_t& cp)
{
    if (i >= s.size()) return false;
    const auto c = static_cast<unsigned char>(s[i++]);
    if (c < 0x80) {
        cp = c;
        return true;
    }
    unsigned extra;
    char32_t minimum;
    if ((c >> 5) == 0x6) {
        cp = c & 0x1F;
        extra = 1;
        minimum = 0x80;
    } else if ((c >> 4) == 0xE) {
        cp = c & 0x0F;
        extra = 2;
        minimum = 0x800;
    } else if ((c >> 3) == 0x1E) {
        cp = c & 0x07;
        extra = 3;
        minimum = 0x10000;
    } else {
        return false;
    }
    for (unsigned k = 0; k < extra; ++k) {
        if (i == s.size()) return false;
        const auto next = static_cast<unsigned char>(s[i]);
        if ((next >> 6) != 0x2) return false;
        cp = (cp << 6) | (next & 0x3F);
        ++i;
    }
    return cp >= minimum && isValidScalar(cp);
}

inline std::u32string utf8ToUtf32(const std::string& s)
{
    std::u32string out;
    out.reserve(s.size());
    size_t i = 0;
    while (i < s.size()) {
        char32_t cp = 0;
        out += readUtf8(s, i, cp) ? cp : kReplacement;
    }
    return out;
}

// --- Encode codepoints to UTF-8. --------------------------------------------
inline std::string utf32ToUtf8(const std::u32string& s)
{
    std::string out;
    out.reserve(s.size());          // grows for multi-byte codepoints
    for (char32_t cp : s) appendUtf8(out, cp);
    return out;
}

// --- UTF-16 <-> UTF-32. ------------------------------------------------------
inline std::u32string utf16ToUtf32(const std::u16string& s)
{
    std::u32string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        char32_t u = s[i];
        if (isHighSurrogate(u) && i + 1 < s.size() && isLowSurrogate(s[i + 1])) {
            char32_t lo = s[++i];
            out += 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
        } else if (isSurrogate(u)) {
            out += kReplacement;
        } else {
            out += u;
        }
    }
    return out;
}

inline std::u16string utf32ToUtf16(const std::u32string& s)
{
    std::u16string out;
    out.reserve(s.size() + 4);      // +slack for occasional surrogate pairs
    for (char32_t cp : s) appendUtf16(out, cp);
    return out;
}

// Number of UTF-16 code units a codepoint occupies (1 or 2). Useful for
// computing UTF-16 range lengths (e.g. TSF ITfRange::ShiftStart).
inline int utf16Length(char32_t cp) { return (isValidScalar(cp) && cp > 0xFFFF) ? 2 : 1; }

// Total UTF-16 code units occupied by a UTF-32 string.
inline int utf16Length(const std::u32string& s)
{
    int total = 0;
    for (char32_t cp : s) total += utf16Length(cp);
    return total;
}

} // namespace core::unicode
