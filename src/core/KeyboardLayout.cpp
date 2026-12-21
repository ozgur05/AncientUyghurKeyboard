#include "KeyboardLayout.hpp"
#include "VirtualKeys.hpp"

#include <algorithm>

namespace core {

const KeyAction* KeyboardLayout::resolve(unsigned vk, bool shiftDown,
                                         bool altGrDown, bool capsOn) const
{
    const KeyDef* def = key(vk);
    if (!def) return nullptr;

    // Determine effective Shift after applying Caps Lock policy.
    bool effectiveShift = shiftDown;
    const bool isCased = def->cased && vk::isLetter(vk);

    if (isCased && capsOn) {
        switch (m_capsMode) {
            case CapsMode::Ignore:                              break;
            case CapsMode::ShiftLetters: effectiveShift = true; break;
            case CapsMode::Invert:       effectiveShift = !shiftDown; break;
        }
    }

    // Pick the level. AltGr takes precedence over Shift selection axis.
    Level lvl;
    if (altGrDown)      lvl = effectiveShift ? Level::ShiftAltGr : Level::AltGr;
    else                lvl = effectiveShift ? Level::Shift      : Level::Base;

    const KeyAction* action = &def->levels[static_cast<size_t>(lvl)];

    // Graceful fallback for undefined levels:
    //   Shift+AltGr -> AltGr (so ShiftLetters Caps Lock does not break AltGr keys),
    //                  then nullptr (never Base, so Ctrl+Alt+Shift shortcuts pass through).
    //   AltGr       -> nullptr (never Base, so Ctrl+Alt+<key> app shortcuts and
    //                  OS-level AltGr symbols like @ and € pass straight through).
    //   Shift       -> Base ONLY for cased (letter) keys, so Shift+letter still
    //                  types the letter in caseless scripts while Shift+digit /
    //                  Shift+punct fall through to the OS symbol.
    if (action->kind == ActionKind::None) {
        if (lvl == Level::ShiftAltGr) {
            action = &def->levels[static_cast<size_t>(Level::AltGr)];
        } else if (lvl == Level::Shift && isCased) {
            action = &def->levels[static_cast<size_t>(Level::Base)];
        }
    }

    return action->kind == ActionKind::None ? nullptr : action;
}

std::optional<Ligature> KeyboardLayout::matchLigature(const std::u32string& recent) const
{
    // m_ligatures is sorted longest-first; return the first suffix match.
    for (const auto& lig : m_ligatures) {
        if (lig.sequence.empty()) continue;
        if (recent.size() < lig.sequence.size()) continue;
        if (recent.compare(recent.size() - lig.sequence.size(),
                           lig.sequence.size(), lig.sequence) == 0)
            return lig;
    }
    return std::nullopt;
}

void KeyboardLayout::addLigature(const Ligature& lig)
{
    // Maintain longest-first ordering and preserve input order for ties.
    const auto pos = std::upper_bound(m_ligatures.begin(), m_ligatures.end(), lig.sequence.size(),
                                      [](size_t length, const Ligature& candidate) {
                                          return length > candidate.sequence.size();
                                      });
    m_ligatures.insert(pos, lig);
}

void KeyboardLayout::addCompose(const ComposeSequence& c)
{
    m_compose.push_back(c);
    if (m_compose.back().keys.empty()) return;

    // Store each shared prefix once. Copying whole prefix strings here would
    // take quadratic memory for a single long user-defined compose sequence.
    if (m_composeIndex.empty()) m_composeIndex.emplace_back();
    size_t node = 0;
    for (char32_t cp : m_compose.back().keys) {
        const auto [it, added] = m_composeIndex[node].children.emplace(cp, m_composeIndex.size());
        node = it->second;
        if (added) m_composeIndex.emplace_back();
    }
    m_composeIndex[node].sequence = m_compose.size() - 1; // last definition wins
}

ComposeMatch KeyboardLayout::composeLookup(const std::u32string& buffer,
                                           std::u32string& out) const
{
    if (m_composeIndex.empty()) return ComposeMatch::None;
    size_t node = 0;
    for (char32_t cp : buffer) {
        const auto& children = m_composeIndex[node].children;
        const auto it = children.find(cp);
        if (it == children.end()) return ComposeMatch::None;
        node = it->second;
    }
    if (auto index = m_composeIndex[node].sequence) {
        out = m_compose[*index].output;
        return ComposeMatch::Exact;
    }
    return ComposeMatch::Prefix;
}

} // namespace core
