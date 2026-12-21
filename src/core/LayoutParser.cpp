#include "LayoutParser.hpp"
#include "VirtualKeys.hpp"
#include "Unicode.hpp"
#include "PathUtf8.hpp"
#include "Ascii.hpp"

#include <fstream>
#include <sstream>
#include <map>
#include <cmath>

namespace core {

// ---------------------------------------------------------------------------
// Codepoint / output parsing helpers
// ---------------------------------------------------------------------------

std::optional<char32_t> parseCodepointToken(const json::Value& v, std::string& err)
{
    // A codepoint token must resolve to a valid Unicode scalar value: within
    // range AND not a surrogate (U+D800..U+DFFF). Rejecting surrogates here
    // stops a malformed layout from injecting broken UTF-16 later.
    if (v.isNumber()) {
        const double d = v.asNumber(-1.0);
        if (!std::isfinite(d) || d < 0.0 || d > static_cast<double>(0x10FFFF)) {
            err = "codepoint out of range";
            return std::nullopt;
        }
        if (std::floor(d) != d) {
            err = "codepoint must be an integer";
            return std::nullopt;
        }
        const char32_t cp = static_cast<char32_t>(d);
        if (!unicode::isValidScalar(cp)) {
            err = "codepoint is a surrogate (not a scalar value)";
            return std::nullopt;
        }
        return cp;
    }
    if (v.isString()) {
        const std::string& s = v.asString();
        const std::string t = ascii::trim(s);
        if (t.empty()) { err = "empty codepoint token"; return std::nullopt; }
        try {
            std::string digits;
            int base = 10;
            if (t.size() > 2 && (((t[0] == 'U' || t[0] == 'u') && t[1] == '+') ||
                                 (t[0] == '0' && (t[1] == 'x' || t[1] == 'X')))) {
                digits = t.substr(2);
                base = 16;
            } else {
                digits = t;
                base = 10;
            }
            if (digits.empty() || digits[0] == '+' || digits[0] == '-') {
                err = "invalid codepoint token: " + s;
                return std::nullopt;
            }
            for (char c : digits) {
                const bool ok = (base == 16) ? ascii::isHexDigit(c) : ascii::isDigit(c);
                if (!ok) {
                    err = "invalid codepoint token (trailing characters): " + s;
                    return std::nullopt;
                }
            }
            size_t pos = 0;
            unsigned long cp = std::stoul(digits, &pos, base);
            if (pos != digits.size()) {
                err = "invalid codepoint token (trailing characters): " + s;
                return std::nullopt;
            }
            if (cp > 0x10FFFF) { err = "codepoint out of range: " + s; return std::nullopt; }
            if (!unicode::isValidScalar(static_cast<char32_t>(cp))) {
                err = "codepoint is a surrogate (not a scalar value): " + s;
                return std::nullopt;
            }
            return static_cast<char32_t>(cp);
        } catch (...) {
            err = "invalid codepoint token: " + s;
            return std::nullopt;
        }
    }
    err = "codepoint must be a number or string";
    return std::nullopt;
}

std::optional<std::u32string> parseOutput(const json::Value& node, std::string& err)
{
    if (node.isString()) {
        // A bare string is literal text ("0", "-", "x", "abc") EXCEPT when it is
        // a codepoint token ("U+10F70" / "0x10F70"), which resolves to that one
        // codepoint. This lets layouts mix literal ASCII and explicit codepoints.
        const std::string& s = node.asString();
        bool token = (s.size() > 2) &&
                     (((s[0] == 'U' || s[0] == 'u') && s[1] == '+') ||
                      (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')));
        if (token) {
            auto cp = parseCodepointToken(node, err);
            if (!cp) return std::nullopt;
            return std::u32string(1, *cp);
        }
        return unicode::utf8ToUtf32(s);
    }
    if (node.isArray()) {
        std::u32string out;
        for (const auto& e : node.asArray()) {
            auto cp = parseCodepointToken(e, err);
            if (!cp) return std::nullopt;
            out += *cp;
        }
        return out;
    }
    if (node.isNumber()) {
        auto cp = parseCodepointToken(node, err);
        if (!cp) return std::nullopt;
        return std::u32string(1, *cp);
    }
    err = "output must be a string, number, or array of codepoints";
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// Builder
// ---------------------------------------------------------------------------

static const char* kLevelNames[] = { "base", "shift", "altgr", "shift_altgr" };

bool LayoutParser::Builder::parseAction(const json::Value& node,
                                        const std::string& ctx, KeyAction& out)
{
    // A level may be:
    //   "text" | ["U+.."] | number     -> Emit
    //   { "emit": ... }                 -> Emit
    //   { "dead": "acute" }             -> DeadKey
    //   { "compose": true }             -> Compose (start a compose sequence)
    if (node.isString() || node.isArray() || node.isNumber()) {
        std::string err;
        auto cps = parseOutput(node, err);
        if (!cps) { errors.push_back(ctx + ": " + err); return false; }
        out.kind = ActionKind::Emit;
        out.output = *cps;
        return true;
    }
    if (node.isObject()) {
        if (node.contains("dead") + node.contains("compose") + node.contains("emit") > 1) {
            errors.push_back(ctx + ": conflicting actions");
            return false;
        }
        if (node.contains("dead")) {
            const auto& d = node["dead"];
            if (!d.isString() || d.asString().empty()) {
                errors.push_back(ctx + ": 'dead' must be a non-empty string id");
                return false;
            }
            out.kind = ActionKind::DeadKey;
            out.deadKey = d.asString();
            return true;
        }
        if (node.contains("compose")) {
            if (!node["compose"].asBool()) { errors.push_back(ctx + ": 'compose' must be true"); return false; }
            out.kind = ActionKind::Compose;
            return true;
        }
        if (node.contains("emit")) {
            std::string err;
            auto cps = parseOutput(node["emit"], err);
            if (!cps) { errors.push_back(ctx + ": " + err); return false; }
            out.kind = ActionKind::Emit;
            out.output = *cps;
            if (node.contains("cased")) out.cased = node["cased"].asBool();
            return true;
        }
        errors.push_back(ctx + ": object action needs 'emit', 'dead', or 'compose'");
        return false;
    }
    errors.push_back(ctx + ": unsupported action type");
    return false;
}

void LayoutParser::Builder::parseMeta(const json::Value& v)
{
    if (!v.isObject()) {
        errors.push_back("'meta' must be an object");
        return;
    }
    auto& m = layout.meta();
    if (v["id"].isString())          m.id          = v["id"].asString();
    if (v["name"].isString())        m.name        = v["name"].asString();
    if (v["language"].isString())    m.language    = v["language"].asString();
    if (v["description"].isString()) m.description = v["description"].asString();
    if (v["author"].isString())      m.author      = v["author"].asString();
    if (v.contains("version")) {
        const double d = v["version"].asNumber(-1.0);
        if (std::isfinite(d) && d >= 0.0 && d <= 1000000.0 && std::floor(d) == d)
            m.version = static_cast<int>(d);
        else
            errors.push_back("'meta.version' must be an integer from 0 to 1000000");
    }
}

void LayoutParser::Builder::parseBehavior(const json::Value& v)
{
    if (v["caps_mode"].isString()) {
        const std::string& c = v["caps_mode"].asString();
        if      (c == "ignore")        layout.setCapsMode(CapsMode::Ignore);
        else if (c == "shift_letters") layout.setCapsMode(CapsMode::ShiftLetters);
        else if (c == "invert")        layout.setCapsMode(CapsMode::Invert);
        else warnings.push_back("unknown caps_mode '" + c + "', using 'ignore'");
    }
    if (v["normalize"].isBool())
        layout.setNormalize(v["normalize"].asBool());
}

void LayoutParser::Builder::parseDeadKeys(const json::Value& v)
{
    if (v.isNull()) return;
    if (!v.isObject()) { errors.push_back("'dead_keys' must be an object"); return; }

    for (const auto& [id, spec] : v.asObject()) {
        if (id.empty() || !spec.isObject() ||
            (spec.contains("compose") && !spec["compose"].isObject())) {
            errors.push_back("invalid dead-key definition: " + id);
            continue;
        }
        DeadKey dk;
        dk.id = id;
        std::string err;

        if (spec["standalone"].type() != json::Type::Null) {
            auto s = parseOutput(spec["standalone"], err);
            if (!s) { errors.push_back("dead_keys." + id + ".standalone: " + err); continue; }
            dk.standalone = *s;
        }
        const auto& comps = spec["compose"];
        if (!comps.isObject()) {
            warnings.push_back("dead_keys." + id + " has no 'compose' table");
        } else {
            for (const auto& [next, res] : comps.asObject()) {
                // A single literal digit triggers the same digit as a bare
                // output string. Use U+0001 etc. for control characters.
                const auto literal = unicode::utf8ToUtf32(next);
                const auto cp = literal.size() == 1 ? std::optional<char32_t>(literal[0])
                                                    : parseCodepointToken(json::Value(next), err);
                if (!cp) {
                    errors.push_back("dead_keys." + id + " key '" + next + "': " + err);
                    continue;
                }
                if (dk.compositions.contains(*cp)) {
                    errors.push_back("dead_keys." + id + ": duplicate trigger '" + next + "'");
                    continue;
                }
                auto o = parseOutput(res, err);
                if (!o) { errors.push_back("dead_keys." + id + "['" + next + "']: " + err); continue; }
                dk.compositions[*cp] = *o;
            }
        }
        layout.addDeadKey(dk);
    }
}

void LayoutParser::Builder::parseLigatures(const json::Value& v)
{
    if (v.isNull()) return;
    if (!v.isArray()) { errors.push_back("'ligatures' must be an array"); return; }

    for (const auto& e : v.asArray()) {
        std::string err;
        auto seq = parseOutput(e["sequence"], err);
        if (!seq) { errors.push_back("ligature.sequence: " + err); continue; }
        auto res = parseOutput(e["result"], err);
        if (!res) { errors.push_back("ligature.result: " + err); continue; }
        if (seq->empty()) { warnings.push_back("ligature with empty sequence skipped"); continue; }
        layout.addLigature(Ligature{ *seq, *res });
    }
}

void LayoutParser::Builder::parseCompose(const json::Value& v)
{
    if (v.isNull()) return;
    if (!v.isArray()) { errors.push_back("'compose_sequences' must be an array"); return; }

    for (const auto& e : v.asArray()) {
        std::string err;
        auto keys = parseOutput(e["keys"], err);
        if (!keys) { errors.push_back("compose.keys: " + err); continue; }
        auto out = parseOutput(e["output"], err);
        if (!out) { errors.push_back("compose.output: " + err); continue; }
        if (keys->empty()) { warnings.push_back("compose sequence with empty keys skipped"); continue; }
        layout.addCompose(ComposeSequence{ *keys, *out });
    }
}

void LayoutParser::Builder::parseKeys(const json::Value& v)
{
    if (!v.isObject()) { errors.push_back("'keys' must be an object"); return; }

    std::map<unsigned, std::string> vkToName; // catch two names -> same VK

    for (const auto& [name, node] : v.asObject()) {
        auto vk = vk::fromName(name);
        if (!vk) { warnings.push_back("keys: unrecognized key name '" + name + "', skipped"); continue; }

        if (auto it = vkToName.find(*vk); it != vkToName.end()) {
            std::ostringstream o; o << std::hex << *vk;
            errors.push_back("duplicate key mapping: '" + name + "' and '" +
                             it->second + "' both resolve to VK 0x" + o.str());
            continue;
        }
        vkToName[*vk] = name;

        KeyDef def{};
        bool anyCased = false;

        auto handleLevel = [&](Level lvl, const json::Value& lvlNode) {
            if (lvlNode.type() == json::Type::Null) return;
            KeyAction act{};
            std::string ctx = "keys." + name + "." + kLevelNames[static_cast<size_t>(lvl)];
            if (!parseAction(lvlNode, ctx, act)) return;
            if (vk::isLetter(*vk)) { act.cased = true; anyCased = true; }
            def.levels[static_cast<size_t>(lvl)] = std::move(act);
        };

        if (node.contains("base") || node.contains("shift") ||
            node.contains("altgr") || node.contains("shift_altgr")) {
            if (node.contains("dead") || node.contains("compose") || node.contains("emit")) {
                errors.push_back("keys." + name + ": cannot mix levels and a shorthand action");
                continue;
            }
            handleLevel(Level::Base,       node["base"]);
            handleLevel(Level::Shift,      node["shift"]);
            handleLevel(Level::AltGr,      node["altgr"]);
            handleLevel(Level::ShiftAltGr, node["shift_altgr"]);
        } else {
            handleLevel(Level::Base, node);
        }
        bool mapped = false;
        for (const auto& level : def.levels)
            if (level.kind != ActionKind::None) mapped = true;
        if (!mapped) continue;
        def.cased = anyCased;
        layout.setKey(*vk, def);
    }
}

void LayoutParser::Builder::build(const json::Value& root)
{
    if (!root.isObject()) { errors.push_back("top-level JSON must be an object"); return; }

    if (root.contains("meta"))              parseMeta(root["meta"]);
    if (root.contains("behavior"))          parseBehavior(root["behavior"]);
    if (root.contains("dead_keys"))         parseDeadKeys(root["dead_keys"]);
    if (root.contains("ligatures"))         parseLigatures(root["ligatures"]);
    if (root.contains("compose_sequences")) parseCompose(root["compose_sequences"]);

    if (!root.contains("keys"))
        errors.push_back("layout has no 'keys' section");
    else
        parseKeys(root["keys"]);

    if (layout.keys().empty() && errors.empty())
        errors.push_back("layout defines no usable keys");
}

// ---------------------------------------------------------------------------
// Public entry points
// ---------------------------------------------------------------------------

ParseResult LayoutParser::parseString(const std::string& jsonText)
{
    ParseResult result;
    json::Value root;
    try {
        root = json::parse(jsonText);
    } catch (const json::ParseError& e) {
        result.errors.push_back(std::string("JSON syntax: ") + e.what());
        return result;
    } catch (const std::exception& e) {
        result.errors.push_back(std::string("JSON error: ") + e.what());
        return result;
    }

    Builder b;
    b.build(root);
    result.errors   = std::move(b.errors);
    result.warnings = std::move(b.warnings);
    if (result.errors.empty())
        result.layout = std::move(b.layout);
    return result;
}

ParseResult LayoutParser::parseFile(const std::string& path)
{
    ParseResult result;
    std::ifstream in(pathFromUtf8(path), std::ios::binary);
    if (!in.is_open()) {
        result.errors.push_back("cannot open layout file: " + path);
        return result;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return parseString(ss.str());
}

} // namespace core
