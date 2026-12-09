#include "KeyEditDialog.h"
#include "Modal.h"
#include "UnicodePicker.h"
#include "../core/Unicode.hpp"
#include "../core/VirtualKeys.hpp"
#include "../core/Ascii.hpp"

#include <string>
#include <vector>
#include <sstream>

using core::KeyAction;
using core::KeyDef;
using core::ActionKind;
using core::Level;

namespace {

constexpr int kLevels = 4;
const wchar_t* kLevelLabels[kLevels] = { L"Base", L"Shift", L"AltGr", L"Shift+AltGr" };

// Control id scheme: 3000 + level*10 + field (0=combo,1=edit,2=pick).
int idFor(int level, int field) { return 3000 + level * 10 + field; }

std::wstring toW(const std::string& s)
{
    std::u32string u32 = core::unicode::utf8ToUtf32(s);
    std::u16string u16 = core::unicode::utf32ToUtf16(u32);
    return std::wstring(reinterpret_cast<const wchar_t*>(u16.c_str()), u16.size());
}
std::string toUtf8(const std::wstring& w)
{
    std::u16string u16(w.begin(), w.end());
    return core::unicode::utf32ToUtf8(core::unicode::utf16ToUtf32(u16));
}

std::wstring cpToken(char32_t cp)
{
    wchar_t b[16];
    swprintf_s(b, L"U+%04X", static_cast<unsigned>(cp));
    return b;
}
std::wstring tokensOf(const std::u32string& s)
{
    std::wstring out;
    for (size_t i = 0; i < s.size(); ++i) { if (i) out += L' '; out += cpToken(s[i]); }
    return out;
}

// Parse an Emit field:
// - Explicit codepoint tokens ("U+10F70", "u+0640", "0x200C") are parsed as hex
//   Unicode scalar values; malformed or non-scalar tokens report a clear error.
// - Any other token ("0", "/", "?", "𐽰") is treated as literal Unicode text so
//   typing digits or characters directly never corrupts "0" into U+0000 NUL!
bool parseEmitField(const std::wstring& text, std::u32string& out, std::wstring& errOut)
{
    out.clear();
    std::wstringstream ss(text);
    std::wstring tok;
    while (ss >> tok) {
        const bool isHexToken =
            (tok.size() >= 2 && (tok[0] == L'U' || tok[0] == L'u') && tok[1] == L'+') ||
            (tok.size() >= 2 && tok[0] == L'0' && (tok[1] == L'x' || tok[1] == L'X'));
        if (isHexToken) {
            std::wstring hex = tok.substr(2);
            if (hex.empty()) {
                errOut = L"Incomplete codepoint token: " + tok;
                return false;
            }
            for (wchar_t wc : hex) {
                if (wc > 0x7F || !core::ascii::isHexDigit(static_cast<char>(wc))) {
                    errOut = L"Invalid hex digits in codepoint token: " + tok;
                    return false;
                }
            }
            try {
                size_t pos = 0;
                unsigned long v = std::stoul(hex, &pos, 16);
                if (pos != hex.size() || v > 0x10FFFF ||
                    !core::unicode::isValidScalar(static_cast<char32_t>(v))) {
                    errOut = L"Codepoint out of Unicode scalar range (or surrogate): " + tok;
                    return false;
                }
                out += static_cast<char32_t>(v);
            } catch (...) {
                errOut = L"Codepoint out of range: " + tok;
                return false;
            }
        } else {
            // Literal character(s) typed/pasted directly into the field.
            std::u16string u16(tok.begin(), tok.end());
            std::u32string u32 = core::unicode::utf16ToUtf32(u16);
            for (char32_t cp : u32) {
                if (!core::unicode::isValidScalar(cp)) {
                    errOut = L"Invalid Unicode surrogate in literal input.";
                    return false;
                }
                out += cp;
            }
        }
    }
    return true;
}

struct EditState {
    bool      done = false;
    bool      accepted = false;
    unsigned  vk = 0;
    HWND      combo[kLevels] = {};
    HWND      edit[kLevels]  = {};
    HWND      pick[kLevels]  = {};
    HINSTANCE hInst = nullptr;
    KeyDef    result;
};

void syncRowEnableState(EditState* st, int level)
{
    int type = static_cast<int>(SendMessageW(st->combo[level], CB_GETCURSEL, 0, 0));
    // 0=(none), 1=Emit, 2=Dead key, 3=Compose
    EnableWindow(st->edit[level], (type == 1 || type == 2) ? TRUE : FALSE);
    EnableWindow(st->pick[level], (type == 1) ? TRUE : FALSE);
}

bool applyResult(HWND dlg, EditState* st)
{
    KeyDef def;
    def.cased = core::vk::isLetter(st->vk);
    for (int i = 0; i < kLevels; ++i) {
        int type = static_cast<int>(SendMessageW(st->combo[i], CB_GETCURSEL, 0, 0));
        wchar_t buf[512] = {0};
        GetWindowTextW(st->edit[i], buf, 511);
        KeyAction a;
        switch (type) {
            case 1: {
                std::wstring err;
                if (!parseEmitField(buf, a.output, err)) {
                    std::wstring msg = std::wstring(kLevelLabels[i]) + L" level:\n" + err;
                    MessageBoxW(dlg, msg.c_str(), L"Invalid Key Mapping", MB_ICONWARNING | MB_OK);
                    SetFocus(st->edit[i]);
                    return false;
                }
                a.kind = a.output.empty() ? ActionKind::None : ActionKind::Emit;
                break;
            }
            case 2: {
                std::string dkId = core::ascii::trim(toUtf8(buf));
                if (dkId.empty()) {
                    std::wstring msg = std::wstring(kLevelLabels[i]) +
                        L" level: Dead key requires a non-empty dead-key identifier (e.g. dots_above).";
                    MessageBoxW(dlg, msg.c_str(), L"Invalid Dead Key", MB_ICONWARNING | MB_OK);
                    SetFocus(st->edit[i]);
                    return false;
                }
                a.kind = ActionKind::DeadKey;
                a.deadKey = dkId;
                break;
            }
            case 3:
                a.kind = ActionKind::Compose;
                break;
            default:
                a.kind = ActionKind::None;
                break;
        }
        if (a.kind == ActionKind::Emit && def.cased)
            a.cased = true;
        def.levels[i] = a;
    }
    st->result = def;
    return true;
}

LRESULT CALLBACK EditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    auto* st = reinterpret_cast<EditState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_COMMAND: {
            const int id = LOWORD(wp);
            if (st && id >= 3000 && id < 3000 + kLevels * 10) {
                int level = (id - 3000) / 10;
                int field = (id - 3000) % 10;
                if (field == 0 && HIWORD(wp) == CBN_SELCHANGE) {
                    syncRowEnableState(st, level);
                    return 0;
                }
                if (field == 2 && HIWORD(wp) == BN_CLICKED) { // Pick...
                    if (auto cp = PickUnicode(hwnd, st->hInst)) {
                        wchar_t buf[512] = {0};
                        GetWindowTextW(st->edit[level], buf, 511);
                        std::wstring cur = buf;
                        if (!cur.empty() && cur.back() != L' ') cur += L' ';
                        cur += cpToken(*cp);
                        SetWindowTextW(st->edit[level], cur.c_str());
                        SendMessageW(st->combo[level], CB_SETCURSEL, 1, 0); // Emit
                        syncRowEnableState(st, level);
                    }
                    return 0;
                }
            }
            if (id == IDOK && st) {
                if (applyResult(hwnd, st)) {
                    st->accepted = true;
                    st->done = true;
                }
                return 0;
            }
            if (id == IDCANCEL && st) { st->done = true; return 0; }
            break;
        }
        case WM_CLOSE:
            if (st) st->done = true;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

bool EditKey(HWND owner, HINSTANCE hInst, unsigned vk, KeyDef& def)
{
    static bool registered = false;
    const wchar_t* kClass = L"AUKKeyEditDialog";
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc   = EditProc;
        wc.hInstance     = hInst;
        wc.lpszClassName = kClass;
        wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        RegisterClassExW(&wc);
        registered = true;
    }

    EditState st;
    st.vk = vk;
    st.hInst = hInst;

    wchar_t title[80];
    swprintf_s(title, L"Edit Key: %hs", core::vk::toName(vk).c_str());

    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, kClass, title,
        WS_POPUPWINDOW | WS_CAPTION, 0, 0,
        575, 290, owner, nullptr, hInst, nullptr);
    if (!dlg) return false;
    SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&st));

    auto mk = [&](const wchar_t* cls, const wchar_t* text, DWORD style,
                  int x, int y, int w, int h, int id) {
        return CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h,
            dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hInst, nullptr);
    };

    mk(L"STATIC", L"Enter U+XXXX tokens (e.g. U+10F70) or literal characters, or click Pick…:",
       0, 12, 10, 530, 18, -1);

    for (int i = 0; i < kLevels; ++i) {
        int y = 36 + i * 44;
        mk(L"STATIC", kLevelLabels[i], 0, 12, y + 4, 82, 20, -1);
        HWND cb = mk(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
                     98, y, 112, 200, idFor(i, 0));
        for (const wchar_t* opt : { L"(none)", L"Emit", L"Dead key", L"Compose" })
            SendMessageW(cb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(opt));
        HWND ed = mk(L"EDIT", L"", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL,
                     218, y, 232, 24, idFor(i, 1));
        HWND pk = mk(L"BUTTON", L"Pick…", WS_TABSTOP, 458, y, 90, 24, idFor(i, 2));
        st.combo[i] = cb;
        st.edit[i]  = ed;
        st.pick[i]  = pk;

        const KeyAction& a = def.levels[i];
        int sel = 0;
        std::wstring val;
        switch (a.kind) {
            case ActionKind::Emit:    sel = 1; val = tokensOf(a.output); break;
            case ActionKind::DeadKey: sel = 2; val = toW(a.deadKey);     break;
            case ActionKind::Compose: sel = 3; break;
            default: sel = 0; break;
        }
        SendMessageW(cb, CB_SETCURSEL, sel, 0);
        SetWindowTextW(ed, val.c_str());
        syncRowEnableState(&st, i);
    }

    mk(L"BUTTON", L"OK",     BS_DEFPUSHBUTTON | WS_TABSTOP, 360, 218, 90, 28, IDOK);
    mk(L"BUTTON", L"Cancel", WS_TABSTOP,                    458, 218, 90, 28, IDCANCEL);

    RunModal(owner, dlg, st.done);
    if (st.accepted) { def = st.result; return true; }
    return false;
}
