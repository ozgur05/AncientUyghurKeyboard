// Composer.hpp — stateful text composition over a KeyboardLayout.
//
// Turns physical key events into edit operations: how many Backspaces / UTF-16
// code units to delete and which codepoints to insert. It owns the dead-key
// state machine, ligature collapsing, and NFC reconciliation.
//
// RECONCILIATION MODEL (and its honest limits): because a hook-based keyboard
// cannot read the target application's buffer, the Composer keeps its own
// window of recently emitted codepoints. When normalization or a ligature must
// rewrite text that was already emitted, it computes:
//   - backspaces:      number of Unicode code points removed (for VK_BACK)
//   - backspacesUtf16: number of UTF-16 code units removed (for TSF ShiftStart)
//   - expectedDelete:  exact codepoints expected before the caret (so TSF can
//                      verify the host document was not moved by a mouse click
//                      before deleting anything!)
//   - rawCommit:       standalone output to insert if expectedDelete mismatches.
// The window resets on word/focus boundaries and on reset().
#pragma once

#include "KeyboardLayout.hpp"
#include <string>

namespace core {

struct KeyInput {
    unsigned vk    = 0;
    bool     shift = false;
    bool     altgr = false;
    bool     caps  = false;
};

struct EmitOp {
    bool           suppress        = false; // true => swallow the original key event
    int            backspaces      = 0;     // Unicode code points to delete (VK_BACK)
    int            backspacesUtf16 = 0;     // UTF-16 code units to delete (TSF ShiftStart)
    std::u32string insert;                  // codepoints to inject after deletion
    std::u32string expectedDelete;          // exact codepoints expected to be deleted
    std::u32string rawCommit;               // fallback insert when context moved

    bool empty() const { return backspaces == 0 && backspacesUtf16 == 0 && insert.empty(); }
};

class Composer {
public:
    void setLayout(const KeyboardLayout* layout) { m_layout = layout; reset(); }
    const KeyboardLayout* layout() const { return m_layout; }

    // Process one key-down. Returns the edit to apply.
    EmitOp process(const KeyInput& in);

    // Notify the composer that a non-eaten keystroke passed directly to the
    // host application (used by TSF OnTestKeyDown when returning *pfEaten=FALSE
    // so m_recent stays synchronized across Backspace, Space, Enter, Tab,
    // arrows, Home, End, Delete, and other cursor-moving keys).
    void notifyPassThroughKey(unsigned vk);

    // Replace the tracked recent window when an external caret move was
    // detected (e.g. TSF document mismatch on mouse click).
    void resyncWindow(const std::u32string& tail);

    // Clear all composition state (call on focus change / layout reload).
    void reset();

    // Exposed for tests.
    const std::u32string& window() const { return m_recent; }
    bool deadPending() const { return !m_pendingDead.empty(); }
    bool composing() const { return m_composing; }

private:
    EmitOp commit(const std::u32string& produced);
    EmitOp handleCompose(const std::u32string& produced); // in compose mode
    std::u32string applyLigatures(std::u32string text) const;

    static constexpr size_t kWindow = 32;

    const KeyboardLayout* m_layout = nullptr;
    std::u32string        m_recent;       // on-screen tail we believe we emitted
    std::string           m_pendingDead;  // active dead-key id, empty if none
    bool                  m_composing = false; // inside a Compose sequence
    std::u32string        m_composeBuf;   // keys collected since Compose started
};

} // namespace core
