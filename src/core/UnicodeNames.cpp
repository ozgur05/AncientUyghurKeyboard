#include "UnicodeNames.hpp"
#include "Unicode.hpp"
#include "Ascii.hpp"

#include <algorithm>
#include <unordered_map>

namespace core {

namespace {

// Parse a codepoint query.
// `explicitPrefix` is set true when the user explicitly wrote "U+XXXX" or "0xXXXX".
// Without an explicit prefix, bare hex is accepted only when it contains at least
// one decimal digit ('0'..'9') or has >= 4 hex digits so short English words /
// prefixes like "a", "b", "be", "c", "fade" do not shadow name searches.
bool asCodepoint(const std::string& q, char32_t& out, bool& explicitPrefix)
{
    explicitPrefix = false;
    std::string t;
    for (char c : q) if (!ascii::isSpace(c)) t += c;
    if (t.empty()) return false;

    std::string hex;
    if (t.size() > 2 && (t[0] == 'U' || t[0] == 'u') && t[1] == '+') {
        hex = t.substr(2);
        explicitPrefix = true;
    } else if (t.size() > 2 && t[0] == '0' && (t[1] == 'x' || t[1] == 'X')) {
        hex = t.substr(2);
        explicitPrefix = true;
    } else {
        hex = t;
    }
    if (hex.empty()) return false;
    bool hasDigit = false;
    for (char c : hex) {
        if (!ascii::isHexDigit(c)) return false;
        if (ascii::isDigit(c)) hasDigit = true;
    }
    if (!explicitPrefix && !hasDigit && hex.size() < 4)
        return false;

    try {
        size_t pos = 0;
        unsigned long v = std::stoul(hex, &pos, 16);
        if (pos != hex.size() || v > 0x10FFFF) return false;
        out = static_cast<char32_t>(v);
        return true;
    } catch (...) {
        return false;
    }
}

// Build the curated table once.
const std::vector<UnicodeChar>& buildTable()
{
    static const std::vector<UnicodeChar> t = [] {
        std::vector<UnicodeChar> v;
        auto add = [&](char32_t cp, const char* n) { v.push_back({ cp, n }); };

        // ASCII printable (U+0020..U+007E) with official Unicode names.
        add(0x0020, "SPACE");             add(0x0021, "EXCLAMATION MARK");
        add(0x0022, "QUOTATION MARK");    add(0x0023, "NUMBER SIGN");
        add(0x0024, "DOLLAR SIGN");       add(0x0025, "PERCENT SIGN");
        add(0x0026, "AMPERSAND");         add(0x0027, "APOSTROPHE");
        add(0x0028, "LEFT PARENTHESIS");  add(0x0029, "RIGHT PARENTHESIS");
        add(0x002A, "ASTERISK");          add(0x002B, "PLUS SIGN");
        add(0x002C, "COMMA");             add(0x002D, "HYPHEN-MINUS");
        add(0x002E, "FULL STOP");         add(0x002F, "SOLIDUS");
        for (char32_t c = 0x0030; c <= 0x0039; ++c)
            v.push_back({ c, "DIGIT " + std::string(1, static_cast<char>('0' + (c - 0x30))) });
        add(0x003A, "COLON");             add(0x003B, "SEMICOLON");
        add(0x003C, "LESS-THAN SIGN");    add(0x003D, "EQUALS SIGN");
        add(0x003E, "GREATER-THAN SIGN"); add(0x003F, "QUESTION MARK");
        add(0x0040, "COMMERCIAL AT");
        for (char32_t c = 0x0041; c <= 0x005A; ++c)
            v.push_back({ c, "LATIN CAPITAL LETTER " + std::string(1, static_cast<char>('A' + (c - 0x41))) });
        add(0x005B, "LEFT SQUARE BRACKET");  add(0x005C, "REVERSE SOLIDUS");
        add(0x005D, "RIGHT SQUARE BRACKET"); add(0x005E, "CIRCUMFLEX ACCENT");
        add(0x005F, "LOW LINE");             add(0x0060, "GRAVE ACCENT");
        for (char32_t c = 0x0061; c <= 0x007A; ++c)
            v.push_back({ c, "LATIN SMALL LETTER " + std::string(1, static_cast<char>('A' + (c - 0x61))) });
        add(0x007B, "LEFT CURLY BRACKET"); add(0x007C, "VERTICAL LINE");
        add(0x007D, "RIGHT CURLY BRACKET"); add(0x007E, "TILDE");

        // Spacing, shaping, and bidi/joiner controls used with Old Uyghur fonts.
        add(0x00A0, "NO-BREAK SPACE");
        add(0x0640, "ARABIC TATWEEL");
        add(0x200C, "ZERO WIDTH NON-JOINER");
        add(0x200D, "ZERO WIDTH JOINER");
        add(0x200E, "LEFT-TO-RIGHT MARK");
        add(0x200F, "RIGHT-TO-LEFT MARK");
        add(0x25CC, "DOTTED CIRCLE");

        // Common combining marks used in composition.
        add(0x0300, "COMBINING GRAVE ACCENT");
        add(0x0301, "COMBINING ACUTE ACCENT");
        add(0x0302, "COMBINING CIRCUMFLEX ACCENT");
        add(0x0303, "COMBINING TILDE");
        add(0x0308, "COMBINING DIAERESIS");
        add(0x0323, "COMBINING DOT BELOW");
        add(0x0327, "COMBINING CEDILLA");

        // Manichaean punctuation used in Old Uyghur manuscripts (incl. U+10AF2).
        add(0x10AF0, "MANICHAEAN PUNCTUATION STAR");
        add(0x10AF1, "MANICHAEAN PUNCTUATION FLEURON");
        add(0x10AF2, "MANICHAEAN PUNCTUATION DOUBLE DOT WITHIN DOT");
        add(0x10AF3, "MANICHAEAN PUNCTUATION DOT WITHIN DOT");
        add(0x10AF4, "MANICHAEAN PUNCTUATION DOT");
        add(0x10AF5, "MANICHAEAN PUNCTUATION TWO DOTS");
        add(0x10AF6, "MANICHAEAN PUNCTUATION LINE FILLER");

        // Old Uyghur block, U+10F70..U+10F89 (18 letters, 4 marks, 4 punct).
        add(0x10F70, "OLD UYGHUR LETTER ALEPH");
        add(0x10F71, "OLD UYGHUR LETTER BETH");
        add(0x10F72, "OLD UYGHUR LETTER GIMEL-HETH");
        add(0x10F73, "OLD UYGHUR LETTER WAW");
        add(0x10F74, "OLD UYGHUR LETTER ZAYIN");
        add(0x10F75, "OLD UYGHUR LETTER FINAL HETH");
        add(0x10F76, "OLD UYGHUR LETTER YODH");
        add(0x10F77, "OLD UYGHUR LETTER KAPH");
        add(0x10F78, "OLD UYGHUR LETTER LAMEDH");
        add(0x10F79, "OLD UYGHUR LETTER MEM");
        add(0x10F7A, "OLD UYGHUR LETTER NUN");
        add(0x10F7B, "OLD UYGHUR LETTER SAMEKH");
        add(0x10F7C, "OLD UYGHUR LETTER PE");
        add(0x10F7D, "OLD UYGHUR LETTER SADHE");
        add(0x10F7E, "OLD UYGHUR LETTER RESH");
        add(0x10F7F, "OLD UYGHUR LETTER SHIN");
        add(0x10F80, "OLD UYGHUR LETTER TAW");
        add(0x10F81, "OLD UYGHUR LETTER LESH");
        add(0x10F82, "OLD UYGHUR COMBINING DOT ABOVE");
        add(0x10F83, "OLD UYGHUR COMBINING DOT BELOW");
        add(0x10F84, "OLD UYGHUR COMBINING TWO DOTS ABOVE");
        add(0x10F85, "OLD UYGHUR COMBINING TWO DOTS BELOW");
        add(0x10F86, "OLD UYGHUR PUNCTUATION BAR");
        add(0x10F87, "OLD UYGHUR PUNCTUATION TWO BARS");
        add(0x10F88, "OLD UYGHUR PUNCTUATION TWO DOTS");
        add(0x10F89, "OLD UYGHUR PUNCTUATION FOUR DOTS");

        std::sort(v.begin(), v.end(),
                  [](const UnicodeChar& a, const UnicodeChar& b) { return a.cp < b.cp; });
        return v;
    }();
    return t;
}

const std::unordered_map<char32_t, size_t>& index()
{
    static const std::unordered_map<char32_t, size_t> idx = [] {
        std::unordered_map<char32_t, size_t> m;
        const auto& t = buildTable();
        for (size_t i = 0; i < t.size(); ++i) m[t[i].cp] = i;
        return m;
    }();
    return idx;
}

} // namespace

const std::vector<UnicodeChar>& UnicodeNames::table() { return buildTable(); }

const UnicodeChar* UnicodeNames::byCodepoint(char32_t cp)
{
    const auto& idx = index();
    auto it = idx.find(cp);
    return it == idx.end() ? nullptr : &buildTable()[it->second];
}

std::string UnicodeNames::name(char32_t cp)
{
    const UnicodeChar* c = byCodepoint(cp);
    return c ? c->name : std::string();
}

std::vector<UnicodeChar> UnicodeNames::search(const std::string& query, size_t limit)
{
    std::vector<UnicodeChar> out;
    if (limit == 0) return out;
    const auto& t = buildTable();

    // Codepoint spelling ("U+10F70", "0x10F70", or >=4-digit/digit-containing hex "10F70").
    char32_t cp = 0;
    bool explicitPrefix = false;
    if (asCodepoint(query, cp, explicitPrefix)) {
        if (const UnicodeChar* c = byCodepoint(cp))
            out.push_back(*c);
        else if (unicode::isValidScalar(cp))
            out.push_back({ cp, "(unnamed codepoint)" });

        // An explicit "U+..." or "0x..." query asks specifically for that codepoint.
        if (explicitPrefix)
            return out;
    }

    // Name substring (locale-independent ASCII case-insensitive).
    const std::string q = ascii::upper(ascii::trim(query));
    if (q.empty()) {
        out.clear();
        for (const auto& c : t) {
            out.push_back(c);
            if (out.size() >= limit) break;
        }
        return out;
    }
    for (const auto& c : t) {
        if (out.size() >= limit) break;
        if (!out.empty() && out[0].cp == c.cp) continue; // avoid duplicate with hex match
        if (c.name.find(q) != std::string::npos)
            out.push_back(c);
    }
    return out;
}

} // namespace core
