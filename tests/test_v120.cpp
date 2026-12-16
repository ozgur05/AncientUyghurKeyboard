// test_v120.cpp — unit tests for all v1.2.0 bug fixes, hardening, and Qocho v1.002 parity.
#include "TestFramework.hpp"
#include "../src/Json.hpp"
#include "../src/core/Ascii.hpp"
#include "../src/core/Composer.hpp"
#include "../src/core/KeyCaps.hpp"
#include "../src/core/KeyboardLayoutManager.hpp"
#include "../src/core/LayoutDocument.hpp"
#include "../src/core/LayoutParser.hpp"
#include "../src/core/LayoutRegistry.hpp"
#include "../src/core/LayoutValidator.hpp"
#include "../src/core/PathUtf8.hpp"
#include "../src/core/Unicode.hpp"
#include "../src/core/UnicodeNames.hpp"
#include "../src/core/VirtualKeys.hpp"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace core;

namespace {

std::string findRepoFile(const char* rel)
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

KeyInput mkInput(unsigned vk, bool shift = false, bool altgr = false, bool caps = false)
{
    KeyInput k;
    k.vk    = vk;
    k.shift = shift;
    k.altgr = altgr;
    k.caps  = caps;
    return k;
}

} // namespace

TEST(V120_JsonUtf8BomAndRfc8259Numbers)
{
    // UTF-8 BOM (EF BB BF) from Windows Notepad / PowerShell 5.1 must parse cleanly.
    std::string withBom = "\xEF\xBB\xBF{ \"meta\": { \"version\": 7 }, \"keys\": { \"A\": \"U+10F70\" } }";
    auto r = LayoutParser::parseString(withBom);
    CHECK(r.ok());
    if (r.layout)
        CHECK_EQ(r.layout->meta().version, 7);

    // Leading zeros in numbers (RFC 8259 violation) must fail cleanly.
    bool threwLeadingZero = false;
    try { (void)json::parse("{\"v\": 01}"); } catch (const json::ParseError&) { threwLeadingZero = true; }
    CHECK(threwLeadingZero);

    // Unescaped ASCII control byte inside a JSON string must fail cleanly.
    bool threwCtrl = false;
    try { (void)json::parse(std::string("{\"s\": \"a\x01z\"}")); } catch (const json::ParseError&) { threwCtrl = true; }
    CHECK(threwCtrl);
}

TEST(V120_LocaleIndependentVirtualKeysAndOem102)
{
    // ASCII 'i' / 'I' case folding must never break regardless of C locale.
    CHECK_EQ(vk::fromName("i").value_or(0),            unsigned(vk::KeyI));
    CHECK_EQ(vk::fromName("I").value_or(0),            unsigned(vk::KeyI));
    CHECK_EQ(vk::fromName("semicolon").value_or(0),    unsigned(vk::OEM_1));
    CHECK_EQ(vk::fromName("oem_minus").value_or(0),    unsigned(vk::OEM_Minus));
    CHECK_EQ(vk::fromName("oem_102").value_or(0),      unsigned(vk::OEM_102));
    CHECK_EQ(vk::fromName("iso_backslash").value_or(0),unsigned(vk::OEM_102));
    CHECK_EQ(vk::fromName("NUMPAD_MULTIPLY").value_or(0), unsigned(vk::Multiply));

    // Out-of-range numeric VKs (0, 0xFF, 0x100) must be rejected.
    CHECK_FALSE(vk::fromName("0x00").has_value());
    CHECK_FALSE(vk::fromName("0xFF").has_value());
    CHECK_FALSE(vk::fromName("0x100").has_value());

    // Round-trip canonical toName -> fromName.
    for (unsigned code : { unsigned(vk::KeyI), unsigned(vk::OEM_102),
                           unsigned(vk::Multiply), unsigned(vk::Divide) }) {
        CHECK_EQ(vk::fromName(vk::toName(code)).value_or(0), code);
    }
}

TEST(V120_IsoKeyCapsUniqueVksAndFlushWidth)
{
    for (BoardType bt : { BoardType::ANSI, BoardType::ISO }) {
        const auto& caps = KeyCaps::caps(bt);
        std::set<unsigned> seenVks;
        double rowWidths[5] = {};
        for (const auto& c : caps) {
            if (c.editable) {
                CHECK(c.vk != 0);
                // Every editable keycap on a board must map to a distinct VK!
                CHECK(seenVks.insert(c.vk).second);
            }
            int row = static_cast<int>(c.y + 0.001);
            if (row >= 0 && row < 5) {
                if (c.x + c.w > rowWidths[row])
                    rowWidths[row] = c.x + c.w;
            }
        }
        // Every row 0..4 aligns flush at 15.0 key units.
        for (int r = 0; r < 5; ++r)
            CHECK(std::fabs(rowWidths[r] - 15.0) < 1e-6);

        if (bt == BoardType::ISO)
            CHECK(seenVks.find(vk::OEM_102) != seenVks.end());
    }
}

TEST(V120_UnmappedAltGrPassesThroughAndAltGrSpaceEmitsNbsp)
{
    auto r = LayoutParser::parseFile(findRepoFile("layouts/old_uyghur.json"));
    CHECK(r.ok());
    if (!r.ok()) return;

    Composer c;
    c.setLayout(&*r.layout);

    // Key 'A' has Base=U+10F70 and NO AltGr mapping -> Ctrl+Alt+A / AltGr+A must pass through!
    EmitOp unmappedAltGr = c.process(mkInput(vk::KeyA, false, true));
    CHECK_FALSE(unmappedAltGr.suppress);
    CHECK(unmappedAltGr.empty());

    // Key 'T' has explicit AltGr=U+0640 -> AltGr+T emits Tatweel (even with CapsLock on).
    EmitOp mappedAltGr = c.process(mkInput(vk::KeyT, false, true, true));
    CHECK(mappedAltGr.suppress);
    CHECK(mappedAltGr.insert == std::u32string{ 0x0640 });

    // Plain Space passes through untouched; AltGr+Space emits U+00A0 (No-Break Space).
    EmitOp plainSpace = c.process(mkInput(vk::Space, false, false));
    CHECK_FALSE(plainSpace.suppress);
    CHECK(plainSpace.empty());

    EmitOp nbsp = c.process(mkInput(vk::Space, false, true));
    CHECK(nbsp.suppress);
    CHECK(nbsp.insert == std::u32string{ 0x00A0 });
}

TEST(V120_TsfExpectedDeleteProtectsAgainstMouseClickDesync)
{
    auto r = LayoutParser::parseFile(findRepoFile("layouts/old_uyghur.json"));
    CHECK(r.ok());
    if (!r.ok()) return;

    Composer c;
    c.setLayout(&*r.layout);

    // User types Aleph (U+10F70) + Dot Above (U+10F82, ccc=230).
    c.process(mkInput(vk::KeyA));
    c.process(mkInput(vk::OEM_4));

    // User clicks mouse after English "Hello" in TSF document, then presses ']' (U+10F83, ccc=220).
    std::u16string hostDoc = u"Hello";
    EmitOp op = c.process(mkInput(vk::OEM_6));
    CHECK_EQ(op.backspacesUtf16, 2);
    CHECK(op.expectedDelete == std::u32string{ 0x10F82 });
    CHECK(op.rawCommit == std::u32string{ 0x10F83 });

    // Simulate CEditSession::DoEditSession context check:
    std::u16string exp16 = unicode::utf32ToUtf16(op.expectedDelete);
    bool matches = (hostDoc.size() >= exp16.size() &&
                    hostDoc.compare(hostDoc.size() - exp16.size(), exp16.size(), exp16) == 0);
    CHECK_FALSE(matches);
    if (!matches) {
        // Host text "Hello" is preserved untouched; rawCommit is inserted and window resynced!
        hostDoc += unicode::utf32ToUtf16(op.rawCommit);
        c.resyncWindow(op.rawCommit);
    }
    CHECK(hostDoc == std::u16string(u"Hello\U00010F83"));
    CHECK(c.window() == std::u32string{ 0x10F83 });
}

TEST(V120_DeadKeyEscapeCancelsAndEnterReconcilesNfc)
{
    auto r = LayoutParser::parseFile(findRepoFile("layouts/old_uyghur.json"));
    CHECK(r.ok());
    if (!r.ok()) return;

    Composer c;
    c.setLayout(&*r.layout);

    // DeadKey + Escape cancels pending dead key without flushing or closing dialogs.
    c.process(mkInput(vk::OEM_3));
    CHECK(c.deadPending());
    EmitOp esc = c.process(mkInput(vk::Escape));
    CHECK(esc.suppress);
    CHECK(esc.empty());
    CHECK_FALSE(c.deadPending());

    // Aleph + Dot Above (U+10F82, ccc=230) + Shift+Backtick (dots_below, U+10F85, ccc=220) + Enter:
    // Enter flush must run NFC reconciliation so U+10F85 reorders before U+10F82!
    c.reset();
    c.process(mkInput(vk::KeyA));
    c.process(mkInput(vk::OEM_4));            // U+10F82 (230)
    c.process(mkInput(vk::OEM_3, true));      // dead key dots_below (standalone U+10F85, 220)
    EmitOp ent = c.process(mkInput(vk::Enter));
    CHECK_FALSE(ent.suppress);                // Enter still passes through
    CHECK_EQ(ent.backspaces, 1);              // deletes U+10F82 to reorder
    CHECK(ent.insert == (std::u32string{ 0x10F85, 0x10F82 }));
    CHECK_EQ(c.window().size(), size_t(0));
}

TEST(V120_LayoutDocumentPasteKeyRecomputesCased)
{
    LayoutDocument doc;
    doc.newLayout("paste_test", "Paste Test");

    KeyAction act;
    act.kind = ActionKind::Emit;
    act.output = { 0x10F88 };
    doc.setKeyAction(vk::OEM_1, Level::Base, act);
    CHECK_FALSE(doc.layout().key(vk::OEM_1)->cased);

    // Copy non-letter OEM_1 and paste onto letter KeyB -> KeyB must become cased=true.
    CHECK(doc.copyKey(vk::OEM_1));
    CHECK(doc.pasteKey(vk::KeyB));
    const KeyDef* bDef = doc.layout().key(vk::KeyB);
    CHECK(bDef != nullptr);
    if (bDef) {
        CHECK(bDef->cased);
        CHECK(bDef->levels[0].cased);
    }

    // Copy letter KeyB and paste onto non-letter OEM_4 -> OEM_4 must become cased=false.
    CHECK(doc.copyKey(vk::KeyB));
    CHECK(doc.pasteKey(vk::OEM_4));
    const KeyDef* oemDef = doc.layout().key(vk::OEM_4);
    CHECK(oemDef != nullptr);
    if (oemDef) {
        CHECK_FALSE(oemDef->cased);
        CHECK_FALSE(oemDef->levels[0].cased);
    }
}

TEST(V120_RegistryDisambiguatesDuplicateMetaIdAndUppercaseExtension)
{
    fs::path dir = fs::temp_directory_path() / "auk_reg_dup_v120";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);

    const char* sameBody = R"({
        "meta": { "id": "old_uyghur", "name": "Old Uyghur" },
        "keys": { "A": "U+10F70" }
    })";
    std::ofstream(dir / "old_uyghur.json", std::ios::binary) << sameBody;
    std::ofstream(dir / "MY_CUSTOM.JSON",  std::ios::binary) << sameBody;

    LayoutRegistry reg;
    CHECK_EQ(reg.scan(pathToUtf8(dir)), size_t(2));
    CHECK_EQ(reg.layouts().size(), size_t(2));
    if (reg.layouts().size() == 2) {
        CHECK(reg.layouts()[0].id != reg.layouts()[1].id);
        CHECK(reg.layouts()[0].name != reg.layouts()[1].name);
        CHECK(reg.load(reg.layouts()[0].id).ok());
        CHECK(reg.load(reg.layouts()[1].id).ok());
    }
    fs::remove_all(dir, ec);
}

TEST(V120_UnicodeNamesShapingCharsAndShortWordSearch)
{
    CHECK_EQ(UnicodeNames::name(0x00A0), std::string("NO-BREAK SPACE"));
    CHECK_EQ(UnicodeNames::name(0x0640), std::string("ARABIC TATWEEL"));
    CHECK_EQ(UnicodeNames::name(0x200C), std::string("ZERO WIDTH NON-JOINER"));
    CHECK_EQ(UnicodeNames::name(0x200D), std::string("ZERO WIDTH JOINER"));
    CHECK_EQ(UnicodeNames::name(0x25CC), std::string("DOTTED CIRCLE"));
    CHECK_EQ(UnicodeNames::name(0x10AF2), std::string("MANICHAEAN PUNCTUATION DOUBLE DOT WITHIN DOT"));

    // Short alphabetic queries ("a", "b", "be") must find named characters like ALEPH & BETH
    // instead of returning only U+000A / U+000B / U+00BE!
    auto beth = UnicodeNames::search("be");
    bool foundBeth = false;
    for (const auto& ch : beth)
        if (ch.cp == 0x10F71) { foundBeth = true; break; }
    CHECK(foundBeth);

    CHECK(!UnicodeNames::search("tatweel").empty());
    CHECK(!UnicodeNames::search("joiner").empty());
    CHECK(!UnicodeNames::search("dotted circle").empty());
    CHECK(!UnicodeNames::search("manichaean").empty());
}

TEST(V120_QochoV1001Full32CodepointAndLigatureParity)
{
    const char32_t requiredCps[] = {
        // All 26 Old Uyghur codepoints (U+10F70..U+10F89)
        0x10F70, 0x10F71, 0x10F72, 0x10F73, 0x10F74, 0x10F75, 0x10F76, 0x10F77,
        0x10F78, 0x10F79, 0x10F7A, 0x10F7B, 0x10F7C, 0x10F7D, 0x10F7E, 0x10F7F,
        0x10F80, 0x10F81, 0x10F82, 0x10F83, 0x10F84, 0x10F85, 0x10F86, 0x10F87,
        0x10F88, 0x10F89,
        // All 6 auxiliary & shaping codepoints in QochoOldUyghur-Regular v1.002
        0x10AF2, 0x0640, 0x200C, 0x200D, 0x25CC, 0x00A0
    };

    for (const char* rel : { "layouts/old_uyghur.json", "layouts/old_uyghur_qwerty.json" }) {
        auto pr = LayoutParser::parseFile(findRepoFile(rel));
        CHECK(pr.ok());
        if (!pr.ok()) continue;

        auto vr = LayoutValidator::validate(*pr.layout);
        CHECK(vr.ok());

        std::set<char32_t> reachable;
        for (const auto& [vk, def] : pr.layout->keys()) {
            (void)vk;
            for (const auto& lvl : def.levels) {
                if (lvl.kind == ActionKind::Emit) {
                    for (char32_t cp : lvl.output)
                        reachable.insert(cp);
                }
            }
        }
        for (const auto& cs : pr.layout->composeSequences()) {
            for (char32_t cp : cs.output)
                reachable.insert(cp);
        }

        for (char32_t req : requiredCps)
            CHECK(reachable.find(req) != reachable.end());
    }
}

TEST(V120_BundledQochoV1002SpaceMetricsAndProtectedGlyphs)
{
    const std::string fontPath = findRepoFile("fonts/QochoOldUyghur-Regular.ttf");
    std::ifstream in(pathFromUtf8(fontPath), std::ios::binary);
    CHECK(in.good());
    if (!in.good()) return;

    const std::vector<std::uint8_t> buf(
        (std::istreambuf_iterator<char>(in)),
        std::istreambuf_iterator<char>());
    CHECK(buf.size() > 1024);
    if (buf.size() <= 1024) return;

    auto u16be = [&](std::size_t off) -> std::uint32_t {
        return (static_cast<std::uint32_t>(buf[off]) << 8) | static_cast<std::uint32_t>(buf[off + 1]);
    };
    auto i16be = [&](std::size_t off) -> int {
        return static_cast<int>(static_cast<std::int16_t>(u16be(off)));
    };
    auto u32be = [&](std::size_t off) -> std::uint32_t {
        return (static_cast<std::uint32_t>(buf[off]) << 24)
             | (static_cast<std::uint32_t>(buf[off + 1]) << 16)
             | (static_cast<std::uint32_t>(buf[off + 2]) << 8)
             | static_cast<std::uint32_t>(buf[off + 3]);
    };

    // TrueType sfnt version 0x00010000
    CHECK_EQ(u32be(0), 0x00010000u);
    const std::uint32_t numTables = u16be(4);
    CHECK(numTables >= 10u);

    auto findTable = [&](const char tag[4], std::uint32_t& outOff, std::uint32_t& outLen) -> bool {
        for (std::uint32_t i = 0; i < numTables; ++i) {
            const std::size_t rec = 12u + static_cast<std::size_t>(i) * 16u;
            if (rec + 16u > buf.size()) return false;
            if (buf[rec] == static_cast<std::uint8_t>(tag[0]) &&
                buf[rec + 1] == static_cast<std::uint8_t>(tag[1]) &&
                buf[rec + 2] == static_cast<std::uint8_t>(tag[2]) &&
                buf[rec + 3] == static_cast<std::uint8_t>(tag[3])) {
                outOff = u32be(rec + 8);
                outLen = u32be(rec + 12);
                return static_cast<std::size_t>(outOff) + static_cast<std::size_t>(outLen) <= buf.size();
            }
        }
        return false;
    };

    std::uint32_t headOff = 0, headLen = 0;
    std::uint32_t hheaOff = 0, hheaLen = 0;
    std::uint32_t maxpOff = 0, maxpLen = 0;
    std::uint32_t hmtxOff = 0, hmtxLen = 0;
    std::uint32_t nameOff = 0, nameLen = 0;
    CHECK(findTable("head", headOff, headLen));
    CHECK(findTable("hhea", hheaOff, hheaLen));
    CHECK(findTable("maxp", maxpOff, maxpLen));
    CHECK(findTable("hmtx", hmtxOff, hmtxLen));
    CHECK(findTable("name", nameOff, nameLen));

    // head: 1000 UPM, fontRevision 1.002 (Fixed 16.16 = 0x00010083)
    CHECK_EQ(u16be(headOff + 18), 1000u);
    const std::uint32_t rev = u32be(headOff + 4);
    CHECK_EQ(rev >> 16, 1u);
    CHECK((rev & 0xFFFFu) >= 130u && (rev & 0xFFFFu) <= 132u);

    // maxp & hhea: 109 glyphs, 109 full horizontal metrics
    CHECK_EQ(u16be(maxpOff + 4), 109u);
    CHECK_EQ(u16be(hheaOff + 34), 109u);
    CHECK(hmtxLen >= 109u * 4u);

    // Approved v1.002 space advances (U+0020 -> gid 92, U+00A0 -> gid 93) == 145
    CHECK_EQ(u16be(hmtxOff + 92u * 4u), 145u);
    CHECK_EQ(i16be(hmtxOff + 92u * 4u + 2u), 0);
    CHECK_EQ(u16be(hmtxOff + 93u * 4u), 145u);
    CHECK_EQ(i16be(hmtxOff + 93u * 4u + 2u), 0);

    // Protected glyphs completely unchanged from v1.001
    CHECK_EQ(u16be(hmtxOff + 70u * 4u), 515u);        // peuyg.fina
    CHECK_EQ(i16be(hmtxOff + 70u * 4u + 2u), 49);
    CHECK_EQ(u16be(hmtxOff + 54u * 4u), 604u);        // kaphuyg.fina_leshuyg.fina
    CHECK_EQ(i16be(hmtxOff + 54u * 4u + 2u), 42);
    CHECK_EQ(u16be(hmtxOff + 83u * 4u), 612u);        // peuyg.fina_leshuyg.fina
    CHECK_EQ(i16be(hmtxOff + 83u * 4u + 2u), 37);

    // name table: verify Mac Roman nameID 5 == "Version 1.002"
    const std::uint32_t nameCount = u16be(nameOff + 2);
    const std::uint32_t strStorage = u16be(nameOff + 4);
    bool foundVersion1002 = false;
    for (std::uint32_t i = 0; i < nameCount; ++i) {
        const std::size_t nr = static_cast<std::size_t>(nameOff) + 6u + static_cast<std::size_t>(i) * 12u;
        const std::uint32_t plat = u16be(nr);
        const std::uint32_t nid  = u16be(nr + 6);
        const std::uint32_t slen = u16be(nr + 8);
        const std::uint32_t soff = u16be(nr + 10);
        if (plat == 1u && nid == 5u) {
            const std::size_t pos = static_cast<std::size_t>(nameOff) + strStorage + soff;
            if (pos + slen <= buf.size()) {
                std::string s(reinterpret_cast<const char*>(&buf[pos]), slen);
                if (s == "Version 1.002")
                    foundVersion1002 = true;
            }
        }
    }
    CHECK(foundVersion1002);
}
