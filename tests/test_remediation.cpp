// test_remediation.cpp — regression tests for all confirmed adversarial-audit fixes.
#include "TestFramework.hpp"
#include "../src/Json.hpp"
#include "../src/core/Composer.hpp"
#include "../src/core/LayoutDocument.hpp"
#include "../src/core/LayoutParser.hpp"
#include "../src/core/LayoutRegistry.hpp"
#include "../src/core/LayoutValidator.hpp"
#include "../src/core/KeyboardLayoutManager.hpp"
#include "../src/core/PathUtf8.hpp"
#include "../src/core/Unicode.hpp"
#include "../src/core/VirtualKeys.hpp"

#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;
using namespace core;

namespace {

// Simulates a TSF host UTF-16 document buffer applying EmitOp::backspacesUtf16
// and EmitOp::insert, asserting no lone surrogates ever exist in the buffer.
void applyTsfUtf16Edit(std::u16string& doc, const EmitOp& op)
{
    if (op.backspacesUtf16 > 0) {
        size_t del = static_cast<size_t>(op.backspacesUtf16);
        if (del > doc.size()) del = doc.size();
        doc.erase(doc.size() - del);
    }
    if (!op.insert.empty()) {
        doc += unicode::utf32ToUtf16(op.insert);
    }
}

bool hasNoLoneSurrogates(const std::u16string& u16)
{
    for (size_t i = 0; i < u16.size(); ++i) {
        char32_t u = u16[i];
        if (unicode::isHighSurrogate(u)) {
            if (i + 1 >= u16.size() || !unicode::isLowSurrogate(u16[i + 1]))
                return false;
            ++i;
        } else if (unicode::isLowSurrogate(u)) {
            return false;
        }
    }
    return true;
}

KeyInput mkKey(unsigned vk, bool shift = false, bool altgr = false)
{
    KeyInput k;
    k.vk = vk;
    k.shift = shift;
    k.altgr = altgr;
    return k;
}

// Resolve a repository-relative layout path whether tests run from the repo
// root (CTest / direct GCC build), build/, or build/Release/.
std::string bundledLayoutPath(const char* rel)
{
    static constexpr const char* kPrefixes[] = { "", "../", "../../" };
    for (const char* prefix : kPrefixes) {
        std::string candidate = std::string(prefix) + rel;
        std::error_code ec;
        if (fs::exists(pathFromUtf8(candidate), ec))
            return candidate;
    }
    return rel;
}

} // namespace

// ---- 2A. UTF-16 Surrogate-Pair Deletion & Resulting UTF-16 Sequence ---------

TEST(Remediation_Utf16SurrogateReorderNoOrphan)
{
    auto r = LayoutParser::parseFile(bundledLayoutPath("layouts/old_uyghur.json"));
    CHECK(r.ok());
    if (!r.ok()) return;

    Composer c;
    c.setLayout(&*r.layout);
    std::u16string tsfDoc;

    // Type Aleph (U+10F70), then DOT ABOVE (U+10F82, ccc=230), then DOT BELOW (U+10F83, ccc=220).
    EmitOp op1 = c.process(mkKey(vk::KeyA));
    applyTsfUtf16Edit(tsfDoc, op1);
    CHECK(hasNoLoneSurrogates(tsfDoc));

    EmitOp op2 = c.process(mkKey(vk::OEM_4)); // U+10F82 (ccc=230)
    applyTsfUtf16Edit(tsfDoc, op2);
    CHECK(hasNoLoneSurrogates(tsfDoc));

    EmitOp op3 = c.process(mkKey(vk::OEM_6)); // U+10F83 (ccc=220) -> reorders before U+10F82
    CHECK_EQ(op3.backspaces, 1);              // 1 Unicode codepoint
    CHECK_EQ(op3.backspacesUtf16, 2);         // 2 UTF-16 code units (surrogate pair!)
    applyTsfUtf16Edit(tsfDoc, op3);

    CHECK(hasNoLoneSurrogates(tsfDoc));
    std::u32string expected = { 0x10F70, 0x10F83, 0x10F82 };
    CHECK(tsfDoc == unicode::utf32ToUtf16(expected));
}

TEST(Remediation_Utf16MultipleMarksAndBackspace)
{
    auto r = LayoutParser::parseFile(bundledLayoutPath("layouts/old_uyghur.json"));
    CHECK(r.ok());
    if (!r.ok()) return;

    Composer c;
    c.setLayout(&*r.layout);
    std::u16string tsfDoc;

    // U+10F70 + U+10F84 (ccc=230) + U+10F82 (ccc=230) + U+10F85 (ccc=220)
    // Canonical order moves U+10F85 before both 230-class marks -> 2 codepoints (4 UTF-16 units) deleted.
    applyTsfUtf16Edit(tsfDoc, c.process(mkKey(vk::KeyA)));
    applyTsfUtf16Edit(tsfDoc, c.process(mkKey(vk::OEM_4, true)));  // U+10F84 (230)
    applyTsfUtf16Edit(tsfDoc, c.process(mkKey(vk::OEM_4, false))); // U+10F82 (230)
    EmitOp op4 = c.process(mkKey(vk::OEM_6, true));               // U+10F85 (220)
    CHECK_EQ(op4.backspaces, 2);
    CHECK_EQ(op4.backspacesUtf16, 4);
    applyTsfUtf16Edit(tsfDoc, op4);

    CHECK(hasNoLoneSurrogates(tsfDoc));
    std::u32string expected = { 0x10F70, 0x10F85, 0x10F84, 0x10F82 };
    CHECK(tsfDoc == unicode::utf32ToUtf16(expected));

    // Now press Backspace after normalization: host deletes last codepoint (2 UTF-16 units)
    EmitOp bs = c.process(mkKey(vk::Back));
    CHECK_FALSE(bs.suppress);
    CHECK_EQ(c.window().size(), size_t(3));
}

TEST(Remediation_Utf16LigatureReplacementAndBackspace)
{
    const char* j = R"({
        "behavior": { "normalize": true },
        "keys": {
            "L": { "base": "U+10F78" },
            "A": { "base": "U+10F70" }
        },
        "ligatures": [
            { "sequence": ["U+10F78", "U+10F70"], "result": ["U+10FAA"] }
        ]
    })";
    auto r = LayoutParser::parseString(j);
    CHECK(r.ok());

    Composer c;
    c.setLayout(&*r.layout);
    std::u16string tsfDoc;

    applyTsfUtf16Edit(tsfDoc, c.process(mkKey(vk::KeyL)));
    EmitOp ligOp = c.process(mkKey(vk::KeyA));
    CHECK_EQ(ligOp.backspaces, 1);
    CHECK_EQ(ligOp.backspacesUtf16, 2);
    applyTsfUtf16Edit(tsfDoc, ligOp);

    CHECK(hasNoLoneSurrogates(tsfDoc));
    CHECK(tsfDoc == unicode::utf32ToUtf16(std::u32string{ 0x10FAA }));

    // Backspace after ligature replacement pops the single replacement codepoint.
    EmitOp bs = c.process(mkKey(vk::Back));
    CHECK_FALSE(bs.suppress);
    CHECK_EQ(c.window().size(), size_t(0));
}

// ---- 2B. TSF Key-Event Synchronization & Dead-Key Flush ---------------------

TEST(Remediation_PassThroughKeysSyncComposerWindow)
{
    const char* j = R"({
        "behavior": { "normalize": true },
        "keys": {
            "L": { "base": "U+10F78" },
            "A": { "base": "U+10F70" }
        },
        "ligatures": [
            { "sequence": ["U+10F78", "U+10F70"], "result": ["U+10FAA"] }
        ]
    })";
    auto r = LayoutParser::parseString(j);
    CHECK(r.ok());

    Composer c;
    c.setLayout(&*r.layout);

    // Backspace pass-through removes last emitted char from window.
    c.process(mkKey(vk::KeyL));
    CHECK_EQ(c.window().size(), size_t(1));
    c.notifyPassThroughKey(vk::Back);
    CHECK_EQ(c.window().size(), size_t(0));

    // Space / Enter / Tab / Arrow / Home / End / Delete clear the window.
    for (unsigned boundaryVk : std::initializer_list<unsigned>{ vk::Space, vk::Enter, vk::Tab, 0x25u, 0x24u, 0x23u, 0x2Eu }) {
        c.reset();
        c.process(mkKey(vk::KeyL));
        CHECK_EQ(c.window().size(), size_t(1));
        c.notifyPassThroughKey(boundaryVk);
        CHECK_EQ(c.window().size(), size_t(0));
        // Subsequent 'A' must NOT trigger L+A ligature across boundary.
        EmitOp op = c.process(mkKey(vk::KeyA));
        CHECK_EQ(op.backspaces, 0);
        CHECK_EQ(op.backspacesUtf16, 0);
    }
}

TEST(Remediation_DeadKeyFlushOnEnterTabUnmapped)
{
    auto r = LayoutParser::parseFile(bundledLayoutPath("layouts/old_uyghur.json"));
    CHECK(r.ok());
    if (!r.ok()) return;

    Composer c;
    c.setLayout(&*r.layout);

    for (unsigned flushVk : std::initializer_list<unsigned>{ vk::Enter, vk::Tab, 0x70u /* F1 */ }) {
        EmitOp d = c.process(mkKey(vk::OEM_3)); // dots_above dead key
        CHECK(d.suppress);
        CHECK(c.deadPending());

        EmitOp fl = c.process(mkKey(flushVk));
        CHECK_FALSE(fl.suppress);
        CHECK_FALSE(fl.empty());
        CHECK(fl.insert == std::u32string{ 0x10F84 });
        CHECK_FALSE(c.deadPending());
        CHECK_EQ(c.window().size(), size_t(0));
    }
}

// ---- 4. Non-ASCII Unicode Filesystem Paths ----------------------------------

TEST(Remediation_NonAsciiUnicodePaths)
{
    const std::string subdirs[] = {
        "auk_test_ئۇيغۇرچە_پارسى",
        "auk_test_古回鹘文",
        "auk_test_Уйгурский",
    };
    const fs::path tmpBase = fs::temp_directory_path();
    for (const auto& sub : subdirs) {
        fs::path dir = tmpBase / pathFromUtf8(sub);
        std::error_code ec;
        fs::remove_all(dir, ec);
        fs::create_directories(dir, ec);

        fs::path file = dir / pathFromUtf8("layout_تېست.json");
        {
            std::ofstream out(file, std::ios::binary);
            out << R"({ "meta": { "id": "u_test", "name": "Unicode Path Test" }, "keys": { "A": "U+10F70" } })";
        }

        const std::string dirUtf8 = pathToUtf8(dir);
        KeyboardLayoutManager mgr;
        CHECK(mgr.initialize(dirUtf8, "u_test", nullptr));
        CHECK(mgr.current() != nullptr);
        CHECK_EQ(mgr.currentId(), std::string("u_test"));
        CHECK(mgr.reloadCurrent());

        fs::remove_all(dir, ec);
    }
}

// ---- 6. JSON Nesting Depth Limit & Duplicate Key Rejection ------------------

TEST(Remediation_JsonNestingDepthBoundary)
{
    // Exactly 64 nested arrays must succeed.
    std::string ok64(64, '[');
    ok64.append(64, ']');
    bool threw64 = false;
    try { (void)json::parse(ok64); } catch (const json::ParseError&) { threw64 = true; }
    CHECK_FALSE(threw64);

    // 65 nested arrays must fail cleanly with ParseError.
    std::string bad65(65, '[');
    bad65.append(65, ']');
    bool threw65 = false;
    try { (void)json::parse(bad65); } catch (const json::ParseError&) { threw65 = true; }
    CHECK(threw65);

    // 65 nested objects must fail cleanly with ParseError.
    std::string obj65;
    for (int i = 0; i < 65; ++i) obj65 += "{\"a\":";
    obj65 += "1";
    for (int i = 0; i < 65; ++i) obj65 += "}";
    bool threwObj = false;
    try { (void)json::parse(obj65); } catch (const json::ParseError&) { threwObj = true; }
    CHECK(threwObj);

    // Extremely deep input (200,000 levels) must fail cleanly without stack overflow.
    std::string huge(200000, '[');
    huge.append(200000, ']');
    auto r = LayoutParser::parseString(huge);
    CHECK_FALSE(r.ok());
}

TEST(Remediation_JsonDuplicateObjectKeyRejected)
{
    auto r = LayoutParser::parseString(R"({ "keys": { "A": "U+10F70", "A": "U+10F71" } })");
    CHECK_FALSE(r.ok());
    CHECK(!r.errors.empty());
}

// ---- 9. Strict Overlong UTF-8 & Codepoint Token Validation ------------------

TEST(Remediation_OverlongUtf8Rejected)
{
    // C0 AF, E0 80 AF, F0 80 80 AF are overlong encodings of U+002F ('/').
    // C0 80 is an overlong encoding of U+0000.
    // Every one must decode to U+FFFD, never to U+002F or U+0000.
    const std::string cases[] = {
        std::string("\xC0\xAF", 2),
        std::string("\xE0\x80\xAF", 3),
        std::string("\xF0\x80\x80\xAF", 4),
        std::string("\xC0\x80", 2),
    };
    for (const auto& s : cases) {
        std::u32string u32 = unicode::utf8ToUtf32(s);
        CHECK_EQ(u32.size(), size_t(1));
        CHECK_EQ(u32[0], unicode::kReplacement);
    }
}

TEST(Remediation_StrictCodepointTokensAndNumbers)
{
    // Trailing garbage in hex/decimal codepoint tokens must be rejected.
    CHECK_FALSE(LayoutParser::parseString(R"({ "keys": { "A": "U+10F70garbage" } })").ok());
    CHECK_FALSE(LayoutParser::parseString(R"({ "keys": { "A": "0x10F70xyz" } })").ok());
    CHECK_FALSE(LayoutParser::parseString(R"({ "keys": { "A": ["65abc"] } })").ok());
    CHECK_FALSE(LayoutParser::parseString(R"({ "keys": { "A": "U+-1" } })").ok());

    // Fractional and out-of-range numeric codepoints must be rejected without UB.
    CHECK_FALSE(LayoutParser::parseString(R"({ "keys": { "A": 65.9 } })").ok());
    CHECK_FALSE(LayoutParser::parseString(R"({ "keys": { "A": 1e30 } })").ok());
    CHECK_FALSE(LayoutParser::parseString(R"({ "keys": { "A": -1 } })").ok());
}

// ---- 8. Designer Atomic Undo via LayoutDocument::setKeyDef ------------------

TEST(Remediation_LayoutDocumentAtomicSetKeyDefUndo)
{
    LayoutDocument doc;
    KeyDef def{};
    def.levels[0] = { ActionKind::Emit, { 0x10F70 }, "", true };
    def.levels[1] = { ActionKind::Emit, { 0x10F71 }, "", true };
    def.levels[2] = { ActionKind::Emit, { 0x10F72 }, "", true };
    def.levels[3] = { ActionKind::Emit, { 0x10F73 }, "", true };

    doc.setKeyDef(vk::KeyA, def);
    CHECK(doc.layout().key(vk::KeyA) != nullptr);

    // One undo must revert all four levels at once.
    CHECK(doc.undo());
    CHECK(doc.layout().key(vk::KeyA) == nullptr);
    CHECK_FALSE(doc.canUndo());

    // One redo must restore all four levels at once.
    CHECK(doc.redo());
    const KeyDef* restored = doc.layout().key(vk::KeyA);
    CHECK(restored != nullptr);
    if (restored) {
        CHECK(restored->levels[0].output == std::u32string{ 0x10F70 });
        CHECK(restored->levels[3].output == std::u32string{ 0x10F73 });
    }
}

// ---- 10. Preservation of Bundled Old Uyghur Layouts -------------------------

TEST(Remediation_BundledOldUyghurLayoutsValidAndComplete)
{
    for (const char* path : { "layouts/old_uyghur.json", "layouts/old_uyghur_qwerty.json" }) {
        auto r = LayoutParser::parseFile(bundledLayoutPath(path));
        CHECK(r.ok());
        if (!r.ok()) continue;
        auto vr = LayoutValidator::validate(*r.layout);
        CHECK(vr.ok());
    }
}
