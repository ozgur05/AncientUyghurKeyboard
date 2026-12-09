#include "UnicodePicker.h"
#include "Modal.h"
#include "../core/UnicodeNames.hpp"
#include "../core/Normalizer.hpp"
#include "../core/Unicode.hpp"

#include <vector>
#include <string>

namespace {

constexpr int ID_SEARCH  = 1001;
constexpr int ID_LIST    = 1002;
constexpr int ID_PREVIEW = 1003;
constexpr int ID_OK      = IDOK;      // 1
constexpr int ID_CANCEL  = IDCANCEL;  // 2

struct PickerState {
    bool                    done = false;
    bool                    accepted = false;
    char32_t                result = 0;
    std::vector<char32_t>   items;      // parallels the listbox rows
    HWND                    hSearch = nullptr;
    HWND                    hList = nullptr;
    HWND                    hPreview = nullptr;
    HFONT                   uyghurFont = nullptr;
    HFONT                   latinFont = nullptr;
};

std::wstring toW(const std::u32string& s)
{
    std::u16string u16 = core::unicode::utf32ToUtf16(s);
    return std::wstring(reinterpret_cast<const wchar_t*>(u16.c_str()), u16.size());
}

bool usesOldUyghurFont(char32_t cp)
{
    return (cp >= 0x10F70 && cp <= 0x10FAF) ||
           (cp >= 0x10AF0 && cp <= 0x10AF6) ||
           cp == 0x0640 || cp == 0x25CC;
}

std::wstring previewLabelFor(char32_t cp, bool& useUyghurFont)
{
    useUyghurFont = false;
    switch (cp) {
        case 0x0020: return L"SPACE";
        case 0x00A0: return L"NBSP";
        case 0x200C: return L"ZWNJ";
        case 0x200D: return L"ZWJ";
        case 0x200E: return L"LRM";
        case 0x200F: return L"RLM";
        default: break;
    }
    useUyghurFont = usesOldUyghurFont(cp);
    std::u32string seq;
    if (core::normalizer::combiningClass(cp) != 0)
        seq += char32_t(0x25CC); // anchor combining marks onto Dotted Circle
    seq += cp;
    return toW(seq);
}

void populate(PickerState* st, const std::wstring& query)
{
    std::u16string q16(query.begin(), query.end());
    std::string q = core::unicode::utf32ToUtf8(core::unicode::utf16ToUtf32(q16));

    auto results = core::UnicodeNames::search(q, 500);
    SendMessageW(st->hList, LB_RESETCONTENT, 0, 0);
    st->items.clear();
    wchar_t line[192];
    for (const auto& r : results) {
        swprintf_s(line, L"U+%04X   %hs", static_cast<unsigned>(r.cp), r.name.c_str());
        SendMessageW(st->hList, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(line));
        st->items.push_back(r.cp);
    }
    if (!st->items.empty())
        SendMessageW(st->hList, LB_SETCURSEL, 0, 0);
}

void updatePreview(PickerState* st)
{
    int sel = static_cast<int>(SendMessageW(st->hList, LB_GETCURSEL, 0, 0));
    if (sel < 0 || sel >= static_cast<int>(st->items.size())) {
        SetWindowTextW(st->hPreview, L"");
        return;
    }
    bool uyFont = false;
    std::wstring disp = previewLabelFor(st->items[sel], uyFont);
    HFONT f = (uyFont && st->uyghurFont) ? st->uyghurFont : st->latinFont;
    if (f) SendMessageW(st->hPreview, WM_SETFONT, reinterpret_cast<WPARAM>(f), FALSE);
    SetWindowTextW(st->hPreview, disp.c_str());
    InvalidateRect(st->hPreview, nullptr, TRUE);
}

LRESULT CALLBACK PickerProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    auto* st = reinterpret_cast<PickerState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_COMMAND: {
            const int id = LOWORD(wp);
            if (id == ID_SEARCH && HIWORD(wp) == EN_CHANGE && st) {
                wchar_t buf[128] = {0};
                GetWindowTextW(st->hSearch, buf, 127);
                populate(st, buf);
                updatePreview(st);
                return 0;
            }
            if (id == ID_LIST && HIWORD(wp) == LBN_SELCHANGE && st) { updatePreview(st); return 0; }
            if (id == ID_OK || (id == ID_LIST && HIWORD(wp) == LBN_DBLCLK)) {
                if (st) {
                    int sel = static_cast<int>(SendMessageW(st->hList, LB_GETCURSEL, 0, 0));
                    if (sel >= 0 && sel < static_cast<int>(st->items.size())) {
                        st->result = st->items[sel];
                        st->accepted = true;
                        st->done = true;
                    }
                }
                return 0;
            }
            if (id == ID_CANCEL && st) { st->done = true; return 0; }
            break;
        }
        case WM_CLOSE:
            if (st) st->done = true;
            return 0;
        case WM_DESTROY:
            if (st) {
                if (st->uyghurFont) { DeleteObject(st->uyghurFont); st->uyghurFont = nullptr; }
                if (st->latinFont)  { DeleteObject(st->latinFont);  st->latinFont  = nullptr; }
            }
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

std::optional<char32_t> PickUnicode(HWND owner, HINSTANCE hInst)
{
    static bool registered = false;
    const wchar_t* kClass = L"AUKUnicodePicker";
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc   = PickerProc;
        wc.hInstance     = hInst;
        wc.lpszClassName = kClass;
        wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        RegisterClassExW(&wc);
        registered = true;
    }

    PickerState st;
    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, kClass, L"Insert Unicode Character",
        WS_POPUPWINDOW | WS_CAPTION, 0, 0, 500, 390, owner, nullptr, hInst, nullptr);
    if (!dlg) return std::nullopt;
    SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&st));

    auto mk = [&](const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id) {
        return CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style,
            x, y, w, h, dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hInst, nullptr);
    };

    mk(L"STATIC", L"Search (character name or U+XXXX):", 0, 12, 12, 320, 18, -1);
    st.hSearch  = mk(L"EDIT", L"", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 12, 32, 336, 24, ID_SEARCH);
    st.hList    = mk(L"LISTBOX", L"", WS_BORDER | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY, 12, 64, 336, 276, ID_LIST);
    mk(L"STATIC", L"Preview:", 0, 360, 64, 120, 18, -1);
    st.hPreview = mk(L"STATIC", L"", SS_CENTER | SS_CENTERIMAGE | WS_BORDER, 360, 84, 120, 100, ID_PREVIEW);
    mk(L"BUTTON", L"Insert", BS_DEFPUSHBUTTON | WS_TABSTOP, 360, 266, 120, 30, ID_OK);
    mk(L"BUTTON", L"Cancel", WS_TABSTOP, 360, 304, 120, 30, ID_CANCEL);

    // Qocho Old Uyghur Regular (privately loaded at Designer startup) for Old Uyghur glyphs,
    // and Segoe UI for ASCII / control badge labels.
    st.uyghurFont = CreateFontW(-48, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Qocho Old Uyghur");
    st.latinFont = CreateFontW(-26, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");

    populate(&st, L"");
    updatePreview(&st);
    SetFocus(st.hSearch);

    RunModal(owner, dlg, st.done);
    if (st.accepted) return st.result;
    return std::nullopt;
}
