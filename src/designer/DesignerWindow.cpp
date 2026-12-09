#include "DesignerWindow.h"
#include "KeyEditDialog.h"
#include "UnicodePicker.h"
#include "Modal.h"
#include "../resource.h"
#include "../BuildInfo.hpp"
#include "../win/WinPaths.h"
#include "../core/LayoutSerializer.hpp"
#include "../core/Normalizer.hpp"
#include "../core/VirtualKeys.hpp"
#include "../core/Unicode.hpp"
#include "../core/PathUtf8.hpp"

#include <commctrl.h>
#include <commdlg.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cwchar>

namespace fs = std::filesystem;
using namespace core;

namespace {

// Menu / control command ids.
enum {
    IDM_NEW = 100, IDM_OPEN, IDM_IMPORT, IDM_SAVE, IDM_SAVEAS, IDM_EXPORT, IDM_EXIT,
    IDM_UNDO, IDM_REDO, IDM_COPYKEY, IDM_PASTEKEY, IDM_EDITKEY, IDM_CLEARKEY,
    IDM_ANSI, IDM_ISO,
    IDM_LAYER_BASE, IDM_LAYER_SHIFT, IDM_LAYER_ALTGR, IDM_LAYER_SAG,
    IDM_META, IDM_DUPLICATE, IDM_VALIDATE, IDM_CLEARPREVIEW, IDM_ABOUT,
    IDC_PREVIEW = 700, IDC_VALIDATION = 701, IDC_STATUS = 702,
    IDM_RECENT_BASE = 900   // .. IDM_RECENT_BASE + N
};

constexpr int kToolbarH = 42;
constexpr int kRightW   = 320;

std::wstring toW(const std::string& s)
{
    std::u32string u32 = unicode::utf8ToUtf32(s);
    std::u16string u16 = unicode::utf32ToUtf16(u32);
    return std::wstring(reinterpret_cast<const wchar_t*>(u16.c_str()), u16.size());
}

std::string toUtf8(const std::wstring& w)
{
    std::u16string u16(w.begin(), w.end());
    return unicode::utf32ToUtf8(unicode::utf16ToUtf32(u16));
}

bool isOldUyghurOrAuxiliary(char32_t cp)
{
    return (cp >= 0x10F70 && cp <= 0x10FAF) ||
           (cp >= 0x10AF0 && cp <= 0x10AF6) ||
           cp == 0x0640 || cp == 0x25CC;
}

enum class CapDisplayKind { Badge, AsciiGlyph, UyghurGlyph };

// Format a KeyAction for crystal-clear display on a keycap:
// - Invisible formatting chars (ZWNJ, ZWJ, NBSP, LRM, RLM) render as readable badges.
// - Standalone combining marks (U+10F82..U+10F85) are visually anchored on U+25CC (◌).
// - Old Uyghur / Manichaean / Tatweel / Dotted Circle use Qocho Old Uyghur Regular;
//   ASCII digits and punctuation use Segoe UI so they never render as .notdef boxes.
std::wstring formatCapAction(const KeyAction& a, CapDisplayKind& kind)
{
    kind = CapDisplayKind::Badge;
    if (a.kind == ActionKind::None)    return {};
    if (a.kind == ActionKind::DeadKey) return L"dead";
    if (a.kind == ActionKind::Compose) return L"comp";
    if (a.output.empty())              return {};

    if (a.output.size() == 1) {
        switch (a.output[0]) {
            case 0x0020: return L"Space";
            case 0x00A0: return L"NBSP";
            case 0x200C: return L"ZWNJ";
            case 0x200D: return L"ZWJ";
            case 0x200E: return L"LRM";
            case 0x200F: return L"RLM";
            default: break;
        }
    }

    bool anyUyghur = false;
    for (char32_t cp : a.output) {
        if (isOldUyghurOrAuxiliary(cp)) { anyUyghur = true; break; }
    }

    std::u32string displaySeq;
    if (normalizer::combiningClass(a.output[0]) != 0) {
        displaySeq += char32_t(0x25CC); // Dotted Circle anchor for combining marks
        anyUyghur = true;
    }
    displaySeq += a.output;

    kind = anyUyghur ? CapDisplayKind::UyghurGlyph : CapDisplayKind::AsciiGlyph;
    std::u16string u16 = unicode::utf32ToUtf16(displaySeq);
    return std::wstring(reinterpret_cast<const wchar_t*>(u16.c_str()), u16.size());
}

bool safeFileStemId(const std::string& id)
{
    return !id.empty() && id.find_first_of("/\\: ") == std::string::npos &&
           id != "." && id != "..";
}

} // namespace

// ---------------------------------------------------------------------------

int DesignerWindow::Run(HINSTANCE hInstance, int nCmdShow, const std::wstring& initialFile)
{
    m_hInst = hInstance;
    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC  = ICC_BAR_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    if (!Create())
        return 1;

    LoadRecent();
    RebuildRecentMenu();

    std::error_code ec;
    if (!initialFile.empty() && fs::exists(fs::path(initialFile), ec)) {
        if (!OpenPath(initialFile))
            DoNew(/*markClean*/ true);
    } else {
        DoNew(/*markClean*/ true);
    }

    ShowWindow(m_hwnd, nCmdShow);
    UpdateWindow(m_hwnd);

    ACCEL fileAccels[] = {
        { FVIRTKEY | FCONTROL, 'N', IDM_NEW },
        { FVIRTKEY | FCONTROL, 'O', IDM_OPEN },
        { FVIRTKEY | FCONTROL, 'S', IDM_SAVE },
    };
    ACCEL canvasAccels[] = {
        { FVIRTKEY | FCONTROL, 'N', IDM_NEW },
        { FVIRTKEY | FCONTROL, 'O', IDM_OPEN },
        { FVIRTKEY | FCONTROL, 'S', IDM_SAVE },
        { FVIRTKEY | FCONTROL, 'Z', IDM_UNDO },
        { FVIRTKEY | FCONTROL, 'Y', IDM_REDO },
        { FVIRTKEY | FCONTROL, 'C', IDM_COPYKEY },
        { FVIRTKEY | FCONTROL, 'V', IDM_PASTEKEY },
    };
    HACCEL hFileAccel   = CreateAcceleratorTableW(fileAccels,   ARRAYSIZE(fileAccels));
    HACCEL hCanvasAccel = CreateAcceleratorTableW(canvasAccels, ARRAYSIZE(canvasAccels));

    MSG msg;
    BOOL ret;
    while ((ret = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
        // When keyboard focus is inside the Live Preview box, let Ctrl+C / Ctrl+A
        // work on the preview text rather than triggering Copy Key on the canvas.
        HACCEL activeAccel = (GetFocus() == m_preview) ? hFileAccel : hCanvasAccel;
        if (!TranslateAcceleratorW(m_hwnd, activeAccel, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (hFileAccel)   DestroyAcceleratorTable(hFileAccel);
    if (hCanvasAccel) DestroyAcceleratorTable(hCanvasAccel);
    return (ret == -1) ? 1 : static_cast<int>(msg.wParam);
}

bool DesignerWindow::Create()
{
    // Privately register bundled QochoOldUyghur-Regular.ttf & NotoSerifOldUyghur-Regular.ttf
    // for this process so Old Uyghur glyphs render crisply even without system installation.
    m_loadedFonts = win::LoadPrivateBundledFonts(nullptr);

    const wchar_t* kClass = L"AncientUyghurDesignerWnd";
    HICON appIco = LoadIconW(m_hInst, MAKEINTRESOURCEW(IDI_APPICON));
    if (!appIco) appIco = LoadIconW(nullptr, IDI_APPLICATION);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style         = CS_DBLCLKS;
    wc.lpfnWndProc   = &DesignerWindow::WndProc;
    wc.hInstance     = m_hInst;
    wc.lpszClassName = kClass;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.hIcon         = appIco;
    wc.hIconSm       = appIco;
    if (!RegisterClassExW(&wc))
        return false;

    m_hwnd = CreateWindowExW(0, kClass, L"Ancient Uyghur Layout Designer",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 1080, 660,
        nullptr, nullptr, m_hInst, this);
    if (!m_hwnd)
        return false;

    BuildMenu();

    m_uiFont = CreateFontW(-13, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    m_capFont = CreateFontW(-12, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    m_asciiGlyphFont = CreateFontW(-20, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    m_uyghurFont = CreateFontW(-28, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Qocho Old Uyghur");
    m_previewFont = CreateFontW(-24, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Qocho Old Uyghur");

    // Toolbar band: common actions + direct 1-click Layer switcher buttons.
    struct TB { const wchar_t* label; int id; int w; } tbs[] = {
        { L"New",         IDM_NEW,          58 },
        { L"Open",        IDM_OPEN,         60 },
        { L"Save",        IDM_SAVE,         60 },
        { L"Undo",        IDM_UNDO,         58 },
        { L"Redo",        IDM_REDO,         58 },
        { L"Edit Key",    IDM_EDITKEY,      76 },
        { L"Base",        IDM_LAYER_BASE,   58 },
        { L"Shift",       IDM_LAYER_SHIFT,  58 },
        { L"AltGr",       IDM_LAYER_ALTGR,  60 },
        { L"Shift+AltGr", IDM_LAYER_SAG,    86 },
        { L"Clear Test",  IDM_CLEARPREVIEW, 80 },
    };
    int x = 8;
    for (const auto& t : tbs) {
        HWND btn = CreateWindowExW(0, L"BUTTON", t.label, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            x, 7, t.w, 28, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(t.id)),
            m_hInst, nullptr);
        if (btn && m_uiFont)
            SendMessageW(btn, WM_SETFONT, reinterpret_cast<WPARAM>(m_uiFont), FALSE);
        x += t.w + 4;
    }

    m_status = CreateWindowExW(0, STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
        0, 0, 0, 0, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_STATUS)), m_hInst, nullptr);
    if (m_status && m_uiFont)
        SendMessageW(m_status, WM_SETFONT, reinterpret_cast<WPARAM>(m_uiFont), FALSE);

    m_previewLabel = CreateWindowExW(0, L"STATIC", L"Live Typing Preview (click below and type):",
        WS_CHILD | WS_VISIBLE, 0, 0, 10, 18, m_hwnd, nullptr, m_hInst, nullptr);
    if (m_previewLabel && m_uiFont)
        SendMessageW(m_previewLabel, WM_SETFONT, reinterpret_cast<WPARAM>(m_uiFont), FALSE);

    m_preview = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL,
        0, 0, 10, 10, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PREVIEW)), m_hInst, nullptr);
    if (m_preview && m_previewFont)
        SendMessageW(m_preview, WM_SETFONT, reinterpret_cast<WPARAM>(m_previewFont), FALSE);
    SetWindowSubclass(m_preview, &DesignerWindow::PreviewProc, 1,
                      reinterpret_cast<DWORD_PTR>(this));

    m_validLabel = CreateWindowExW(0, L"STATIC", L"Validation & Diagnostics:",
        WS_CHILD | WS_VISIBLE, 0, 0, 10, 18, m_hwnd, nullptr, m_hInst, nullptr);
    if (m_validLabel && m_uiFont)
        SendMessageW(m_validLabel, WM_SETFONT, reinterpret_cast<WPARAM>(m_uiFont), FALSE);

    m_validation = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | LBS_NOINTEGRALHEIGHT,
        0, 0, 10, 10, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_VALIDATION)), m_hInst, nullptr);
    if (m_validation && m_uiFont)
        SendMessageW(m_validation, WM_SETFONT, reinterpret_cast<WPARAM>(m_uiFont), FALSE);

    UpdateMenuChecks();
    Layout();
    return true;
}

void DesignerWindow::BuildMenu()
{
    m_menu = CreateMenu();

    HMENU file = CreatePopupMenu();
    AppendMenuW(file, MF_STRING, IDM_NEW,    L"&New\tCtrl+N");
    AppendMenuW(file, MF_STRING, IDM_OPEN,   L"&Open…\tCtrl+O");
    AppendMenuW(file, MF_STRING, IDM_IMPORT, L"&Import…");
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file, MF_STRING, IDM_SAVE,   L"&Save\tCtrl+S");
    AppendMenuW(file, MF_STRING, IDM_SAVEAS, L"Save &As…");
    AppendMenuW(file, MF_STRING, IDM_EXPORT, L"&Export…");
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    m_recentMenu = CreatePopupMenu();
    AppendMenuW(file, MF_POPUP, reinterpret_cast<UINT_PTR>(m_recentMenu), L"&Recent");
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file, MF_STRING, IDM_EXIT,   L"E&xit");

    HMENU edit = CreatePopupMenu();
    AppendMenuW(edit, MF_STRING, IDM_UNDO,     L"&Undo\tCtrl+Z");
    AppendMenuW(edit, MF_STRING, IDM_REDO,     L"&Redo\tCtrl+Y");
    AppendMenuW(edit, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(edit, MF_STRING, IDM_COPYKEY,  L"&Copy Key\tCtrl+C");
    AppendMenuW(edit, MF_STRING, IDM_PASTEKEY, L"&Paste Key\tCtrl+V");
    AppendMenuW(edit, MF_STRING, IDM_EDITKEY,  L"&Edit Key…\tEnter");
    AppendMenuW(edit, MF_STRING, IDM_CLEARKEY, L"C&lear Key\tDel");

    m_viewMenu = CreatePopupMenu();
    AppendMenuW(m_viewMenu, MF_STRING, IDM_ANSI, L"&ANSI keyboard");
    AppendMenuW(m_viewMenu, MF_STRING, IDM_ISO,  L"&ISO keyboard");
    AppendMenuW(m_viewMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m_viewMenu, MF_STRING, IDM_LAYER_BASE,  L"Layer: &Base");
    AppendMenuW(m_viewMenu, MF_STRING, IDM_LAYER_SHIFT, L"Layer: &Shift");
    AppendMenuW(m_viewMenu, MF_STRING, IDM_LAYER_ALTGR, L"Layer: &AltGr");
    AppendMenuW(m_viewMenu, MF_STRING, IDM_LAYER_SAG,   L"Layer: Shift+A&ltGr");

    HMENU layout = CreatePopupMenu();
    AppendMenuW(layout, MF_STRING, IDM_META,         L"&Metadata…");
    AppendMenuW(layout, MF_STRING, IDM_DUPLICATE,    L"&Duplicate…");
    AppendMenuW(layout, MF_STRING, IDM_VALIDATE,     L"&Validate");
    AppendMenuW(layout, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(layout, MF_STRING, IDM_CLEARPREVIEW, L"&Clear Live Preview");

    HMENU help = CreatePopupMenu();
    AppendMenuW(help, MF_STRING, IDM_ABOUT, L"&About");

    AppendMenuW(m_menu, MF_POPUP, reinterpret_cast<UINT_PTR>(file),       L"&File");
    AppendMenuW(m_menu, MF_POPUP, reinterpret_cast<UINT_PTR>(edit),       L"&Edit");
    AppendMenuW(m_menu, MF_POPUP, reinterpret_cast<UINT_PTR>(m_viewMenu), L"&View");
    AppendMenuW(m_menu, MF_POPUP, reinterpret_cast<UINT_PTR>(layout),     L"&Layout");
    AppendMenuW(m_menu, MF_POPUP, reinterpret_cast<UINT_PTR>(help),       L"&Help");
    SetMenu(m_hwnd, m_menu);
}

void DesignerWindow::UpdateMenuChecks()
{
    if (!m_viewMenu) return;
    CheckMenuRadioItem(m_viewMenu, IDM_ANSI, IDM_ISO,
                       m_board == BoardType::ISO ? IDM_ISO : IDM_ANSI, MF_BYCOMMAND);
    UINT layerCmd = IDM_LAYER_BASE;
    switch (m_layer) {
        case Level::Base:       layerCmd = IDM_LAYER_BASE;  break;
        case Level::Shift:      layerCmd = IDM_LAYER_SHIFT; break;
        case Level::AltGr:      layerCmd = IDM_LAYER_ALTGR; break;
        case Level::ShiftAltGr: layerCmd = IDM_LAYER_SAG;   break;
        default: break;
    }
    CheckMenuRadioItem(m_viewMenu, IDM_LAYER_BASE, IDM_LAYER_SAG, layerCmd, MF_BYCOMMAND);
}

RECT DesignerWindow::CanvasRect() const
{
    RECT rc{}; GetClientRect(m_hwnd, &rc);
    RECT sb{}; if (m_status) GetWindowRect(m_status, &sb);
    int statusH = sb.bottom - sb.top;
    RECT c = rc;
    c.top    += kToolbarH;
    c.bottom -= statusH;
    c.right  -= kRightW;
    if (c.right < c.left + 40) c.right = c.left + 40;
    if (c.bottom < c.top + 40) c.bottom = c.top + 40;
    return c;
}

void DesignerWindow::Layout()
{
    if (m_status) SendMessageW(m_status, WM_SIZE, 0, 0);
    RECT rc{}; GetClientRect(m_hwnd, &rc);
    RECT sb{}; if (m_status) GetWindowRect(m_status, &sb);
    int statusH = sb.bottom - sb.top;

    int rightX = rc.right - kRightW + 8;
    int top = kToolbarH + 4;
    int bottom = rc.bottom - statusH - 6;
    int colW = kRightW - 16;
    if (bottom < top + 80) bottom = top + 80;
    int halfH = (bottom - top) / 2;

    if (m_previewLabel)
        MoveWindow(m_previewLabel, rightX, top, colW, 18, TRUE);
    if (m_preview)
        MoveWindow(m_preview, rightX, top + 20, colW, halfH - 28, TRUE);
    if (m_validLabel)
        MoveWindow(m_validLabel, rightX, top + halfH, colW, 18, TRUE);
    if (m_validation)
        MoveWindow(m_validation, rightX, top + halfH + 20, colW, bottom - (top + halfH + 20), TRUE);

    RECT c = CanvasRect();
    InvalidateRect(m_hwnd, &c, FALSE);
}

void DesignerWindow::PaintCanvas(HDC hdc, const RECT& area)
{
    const int areaW = area.right - area.left;
    const int areaH = area.bottom - area.top;
    if (areaW <= 0 || areaH <= 0) return;

    // Double-buffer into an off-screen bitmap so resizing/clicking has zero flicker.
    HDC memDc = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, areaW, areaH);
    HGDIOBJ oldBmp = SelectObject(memDc, memBmp);

    RECT localArea = { 0, 0, areaW, areaH };
    HBRUSH bgBrush = CreateSolidBrush(RGB(250, 251, 253));
    FillRect(memDc, &localArea, bgBrush);
    DeleteObject(bgBrush);

    const auto& caps = KeyCaps::caps(m_board);
    double unitsW = KeyCaps::width(m_board);
    double unitsH = KeyCaps::height(m_board);
    int availW = areaW - 24;
    int availH = areaH - 24;
    double unit = (std::min)(availW / unitsW, availH / unitsH);
    if (unit < 12) unit = 12;
    int totalW = static_cast<int>(unitsW * unit);
    int totalH = static_cast<int>(unitsH * unit);
    int ox = (areaW - totalW) / 2;
    int oy = (areaH - totalH) / 2;
    if (ox < 8) ox = 8;
    if (oy < 8) oy = 8;
    const int gap = 3;

    HBRUSH keyBrush    = CreateSolidBrush(RGB(255, 255, 255));
    HBRUSH mappedBrush = CreateSolidBrush(RGB(240, 246, 255));
    HBRUSH selBrush    = CreateSolidBrush(RGB(190, 218, 255));
    HBRUSH decoBrush   = CreateSolidBrush(RGB(228, 230, 235));
    HBRUSH badgeBrush  = CreateSolidBrush(RGB(228, 237, 250));
    HPEN   pen         = CreatePen(PS_SOLID, 1, RGB(175, 182, 194));
    HPEN   selPen      = CreatePen(PS_SOLID, 2, RGB(36, 104, 212));
    HGDIOBJ oldPen = SelectObject(memDc, pen);
    SetBkMode(memDc, TRANSPARENT);

    for (const auto& c : caps) {
        RECT r;
        r.left   = ox + static_cast<int>(c.x * unit) + gap;
        r.top    = oy + static_cast<int>(c.y * unit) + gap;
        r.right  = ox + static_cast<int>((c.x + c.w) * unit) - gap;
        r.bottom = oy + static_cast<int>((c.y + c.h) * unit) - gap;

        CapDisplayKind dispKind = CapDisplayKind::Badge;
        std::wstring glyphText;
        if (c.editable && c.vk) {
            if (const KeyDef* def = m_doc.layout().key(c.vk)) {
                const KeyAction& a = def->levels[static_cast<size_t>(m_layer)];
                glyphText = formatCapAction(a, dispKind);
            }
        }

        const bool isSelected = (c.editable && c.vk != 0 && c.vk == m_selectedVk);
        HBRUSH fill = !c.editable ? decoBrush
                    : isSelected  ? selBrush
                    : !glyphText.empty() ? mappedBrush : keyBrush;

        FillRect(memDc, &r, fill);
        SelectObject(memDc, isSelected ? selPen : pen);
        SelectObject(memDc, GetStockObject(NULL_BRUSH));
        RoundRect(memDc, r.left, r.top, r.right, r.bottom, 6, 6);

        // Key legend (top-left, small).
        SelectObject(memDc, m_capFont);
        SetTextColor(memDc, !c.editable ? RGB(105, 110, 120) : RGB(110, 116, 128));
        RECT lr = { r.left + 5, r.top + 3, r.right - 3, r.top + 18 };
        std::wstring label(c.label.begin(), c.label.end());
        DrawTextW(memDc, label.c_str(), -1, &lr,
                  (!c.editable ? (DT_CENTER | DT_VCENTER) : DT_LEFT) | DT_SINGLELINE);

        // Mapped glyph or control badge for the active layer.
        if (!glyphText.empty()) {
            RECT gr = { r.left + 3, r.top + 15, r.right - 3, r.bottom - 3 };
            if (dispKind == CapDisplayKind::Badge) {
                RECT pill = { r.left + 6, (gr.top + gr.bottom) / 2 - 9,
                              r.right - 6, (gr.top + gr.bottom) / 2 + 9 };
                FillRect(memDc, &pill, badgeBrush);
                SelectObject(memDc, m_capFont);
                SetTextColor(memDc, RGB(28, 78, 156));
                DrawTextW(memDc, glyphText.c_str(), -1, &pill,
                          DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            } else {
                SelectObject(memDc, dispKind == CapDisplayKind::UyghurGlyph
                                    ? m_uyghurFont : m_asciiGlyphFont);
                SetTextColor(memDc, RGB(18, 24, 38));
                DrawTextW(memDc, glyphText.c_str(), -1, &gr,
                          DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }
        }
    }

    BitBlt(hdc, area.left, area.top, areaW, areaH, memDc, 0, 0, SRCCOPY);

    SelectObject(memDc, oldPen);
    SelectObject(memDc, oldBmp);
    DeleteObject(selPen);
    DeleteObject(pen);
    DeleteObject(badgeBrush);
    DeleteObject(decoBrush);
    DeleteObject(selBrush);
    DeleteObject(mappedBrush);
    DeleteObject(keyBrush);
    DeleteObject(memBmp);
    DeleteDC(memDc);
}

unsigned DesignerWindow::HitTestCanvas(int px, int py) const
{
    RECT area = CanvasRect();
    const int areaW = area.right - area.left;
    const int areaH = area.bottom - area.top;
    if (px < area.left || px >= area.right || py < area.top || py >= area.bottom)
        return 0;

    const auto& caps = KeyCaps::caps(m_board);
    double unitsW = KeyCaps::width(m_board);
    double unitsH = KeyCaps::height(m_board);
    int availW = areaW - 24;
    int availH = areaH - 24;
    double unit = (std::min)(availW / unitsW, availH / unitsH);
    if (unit < 12) unit = 12;
    int totalW = static_cast<int>(unitsW * unit);
    int totalH = static_cast<int>(unitsH * unit);
    int ox = area.left + (std::max)(8, (areaW - totalW) / 2);
    int oy = area.top  + (std::max)(8, (areaH - totalH) / 2);

    for (const auto& c : caps) {
        if (!c.editable || !c.vk) continue;
        int l  = ox + static_cast<int>(c.x * unit);
        int t  = oy + static_cast<int>(c.y * unit);
        int rr = ox + static_cast<int>((c.x + c.w) * unit);
        int bb = oy + static_cast<int>((c.y + c.h) * unit);
        if (px >= l && px < rr && py >= t && py < bb)
            return c.vk;
    }
    return 0;
}

// ---- Commands ---------------------------------------------------------------

void DesignerWindow::OnCommand(int id)
{
    if (id >= IDM_RECENT_BASE && id < IDM_RECENT_BASE + static_cast<int>(m_recent.size())) {
        if (!ConfirmDiscardIfDirty()) return;
        OpenPath(m_recent[static_cast<size_t>(id - IDM_RECENT_BASE)]);
        return;
    }
    switch (id) {
        case IDM_NEW:          if (ConfirmDiscardIfDirty()) DoNew(false); break;
        case IDM_OPEN:         DoOpen(); break;
        case IDM_IMPORT:       DoImport(); break;
        case IDM_SAVE:         DoSave(); break;
        case IDM_SAVEAS:       DoSaveAs(); break;
        case IDM_EXPORT:       DoExport(); break;
        case IDM_EXIT:         if (ConfirmDiscardIfDirty()) DestroyWindow(m_hwnd); break;
        case IDM_UNDO:         if (m_doc.undo()) { m_previewComposer.setLayout(&m_doc.layout()); RefreshValidation(); RefreshTitle(); RECT c = CanvasRect(); InvalidateRect(m_hwnd,&c,FALSE);} break;
        case IDM_REDO:         if (m_doc.redo()) { m_previewComposer.setLayout(&m_doc.layout()); RefreshValidation(); RefreshTitle(); RECT c = CanvasRect(); InvalidateRect(m_hwnd,&c,FALSE);} break;
        case IDM_COPYKEY:      if (m_selectedVk) m_doc.copyKey(m_selectedVk); break;
        case IDM_PASTEKEY:     if (m_selectedVk && m_doc.pasteKey(m_selectedVk)) { m_previewComposer.setLayout(&m_doc.layout()); RefreshValidation(); RefreshTitle(); RECT c = CanvasRect(); InvalidateRect(m_hwnd,&c,FALSE);} break;
        case IDM_EDITKEY:      DoEditSelectedKey(); break;
        case IDM_CLEARKEY:     DoClearSelectedKey(); break;
        case IDM_ANSI:         SetBoard(BoardType::ANSI); break;
        case IDM_ISO:          SetBoard(BoardType::ISO); break;
        case IDM_LAYER_BASE:   SetLayer(Level::Base); break;
        case IDM_LAYER_SHIFT:  SetLayer(Level::Shift); break;
        case IDM_LAYER_ALTGR:  SetLayer(Level::AltGr); break;
        case IDM_LAYER_SAG:    SetLayer(Level::ShiftAltGr); break;
        case IDM_META:         DoMetadata(); break;
        case IDM_DUPLICATE:    DoDuplicate(); break;
        case IDM_VALIDATE:     RefreshValidation(); break;
        case IDM_CLEARPREVIEW: ClearPreview(); break;
        case IDM_ABOUT: {
            std::wstring msg =
                L"Ancient Uyghur Layout Designer v" + toW(buildinfo::version()) +
                L"\n\nVisual editor for Ancient Uyghur JSON keyboard layouts.\n"
                L"Rendered with Qocho Old Uyghur Regular v1.001.";
            MessageBoxW(m_hwnd, msg.c_str(), L"About Layout Designer", MB_ICONINFORMATION);
            break;
        }
    }
}

void DesignerWindow::SetLayer(Level l)
{
    m_layer = l;
    UpdateMenuChecks();
    RefreshTitle();
    RECT c = CanvasRect();
    InvalidateRect(m_hwnd, &c, FALSE);
}

void DesignerWindow::SetBoard(BoardType b)
{
    m_board = b;
    m_selectedVk = 0;
    UpdateMenuChecks();
    RECT c = CanvasRect();
    InvalidateRect(m_hwnd, &c, FALSE);
}

void DesignerWindow::ClearPreview()
{
    m_previewText.clear();
    m_previewComposer.reset();
    if (m_preview) SetWindowTextW(m_preview, L"");
}

void DesignerWindow::DoNew(bool markClean)
{
    m_doc.newLayout("new_layout", "New Layout");
    if (markClean)
        m_doc.markSaved();
    m_filePath.clear();
    m_selectedVk = 0;
    m_previewComposer.setLayout(&m_doc.layout());
    ClearPreview();
    RefreshTitle();
    RefreshValidation();
    RECT c = CanvasRect();
    InvalidateRect(m_hwnd, &c, FALSE);
}

void DesignerWindow::DoEditSelectedKey()
{
    if (!m_selectedVk) {
        MessageBoxW(m_hwnd, L"Click a key on the keyboard canvas first.", L"Edit Key", MB_ICONINFORMATION);
        return;
    }
    KeyDef def;
    if (const KeyDef* d = m_doc.layout().key(m_selectedVk)) def = *d;
    if (EditKey(m_hwnd, m_hInst, m_selectedVk, def)) {
        m_doc.setKeyDef(m_selectedVk, def);
        m_previewComposer.setLayout(&m_doc.layout());
        RefreshValidation();
        RefreshTitle();
        RECT c = CanvasRect();
        InvalidateRect(m_hwnd, &c, FALSE);
    }
}

void DesignerWindow::DoClearSelectedKey()
{
    if (!m_selectedVk || !m_doc.layout().key(m_selectedVk))
        return;
    m_doc.clearKey(m_selectedVk);
    m_previewComposer.setLayout(&m_doc.layout());
    RefreshValidation();
    RefreshTitle();
    RECT c = CanvasRect();
    InvalidateRect(m_hwnd, &c, FALSE);
}

// ---- File helpers (portable-aware + atomic writes) --------------------------

std::wstring DesignerWindow::DataRootDir() const
{
    std::wstring root = win::ResolveDataRoot(nullptr);
    std::error_code ec;
    fs::create_directories(fs::path(root), ec);
    return root;
}

std::wstring DesignerWindow::LayoutsDir() const
{
    std::wstring dir = DataRootDir() + L"\\layouts";
    std::error_code ec;
    fs::create_directories(fs::path(dir), ec);
    return dir;
}

bool DesignerWindow::ReadFile(const std::wstring& path, std::string& out)
{
    std::ifstream in(fs::path(path), std::ios::binary);
    if (!in.is_open()) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

bool DesignerWindow::WriteFileBackup(const std::wstring& path, const std::string& data)
{
    std::error_code ec;
    if (fs::exists(fs::path(path), ec)) {
        fs::copy_file(fs::path(path), fs::path(path + L".bak"),
                      fs::copy_options::overwrite_existing, ec);
    }

    const std::wstring tmp = path + L".tmp";
    {
        std::ofstream out(fs::path(tmp), std::ios::binary | std::ios::trunc);
        if (!out.is_open()) return false;
        out.write(data.data(), static_cast<std::streamsize>(data.size()));
        out.flush();
        if (!out.good()) {
            out.close();
            DeleteFileW(tmp.c_str());
            return false;
        }
    }
    if (!MoveFileExW(tmp.c_str(), path.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

bool DesignerWindow::ConfirmDiscardIfDirty()
{
    if (!m_doc.dirty()) return true;
    int r = MessageBoxW(m_hwnd, L"Discard unsaved changes to the current layout?",
                        L"Layout Designer", MB_YESNO | MB_ICONWARNING);
    return r == IDYES;
}

static bool BrowseFile(HWND owner, bool save, const std::wstring& initialDir, std::wstring& path)
{
    std::vector<wchar_t> buf(4096, L'\0');
    if (!path.empty())
        wcsncpy_s(buf.data(), buf.size(), path.c_str(), _TRUNCATE);

    OPENFILENAMEW ofn{};
    ofn.lStructSize     = sizeof(ofn);
    ofn.hwndOwner       = owner;
    ofn.lpstrFilter     = L"Layout JSON (*.json)\0*.json\0All files (*.*)\0*.*\0";
    ofn.lpstrFile       = buf.data();
    ofn.nMaxFile        = static_cast<DWORD>(buf.size());
    ofn.lpstrDefExt     = L"json";
    ofn.lpstrInitialDir = path.empty() ? initialDir.c_str() : nullptr;
    ofn.Flags           = save ? (OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST)
                               : (OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST);
    BOOL ok = save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
    if (!ok) return false;
    path = buf.data();
    return true;
}

bool DesignerWindow::OpenPath(const std::wstring& path)
{
    std::string data, err;
    if (ReadFile(path, data) && m_doc.loadFromJson(data, &err)) {
        m_filePath = path;
        m_selectedVk = 0;
        AddRecent(path);
        m_previewComposer.setLayout(&m_doc.layout());
        ClearPreview();
        RefreshTitle();
        RefreshValidation();
        RECT c = CanvasRect();
        InvalidateRect(m_hwnd, &c, FALSE);
        return true;
    }
    MessageBoxW(m_hwnd, toW(err.empty() ? "Failed to open layout file." : err).c_str(),
                L"Open Layout", MB_ICONERROR);
    return false;
}

void DesignerWindow::DoOpen()
{
    if (!ConfirmDiscardIfDirty()) return;
    std::wstring path = m_filePath;
    if (!BrowseFile(m_hwnd, false, LayoutsDir(), path)) return;
    OpenPath(path);
}

void DesignerWindow::DoImport() { DoOpen(); }

bool DesignerWindow::SaveToPath(const std::wstring& path, bool isSaveAs)
{
    auto rep = m_doc.validate();
    if (!rep.ok()) {
        RefreshValidation();
        if (MessageBoxW(m_hwnd,
                        L"The layout has validation errors and may not load in the keyboard.\n"
                        L"Save anyway?", L"Validation Errors",
                        MB_YESNO | MB_ICONWARNING) != IDYES) {
            return false;
        }
    }

    // Keep meta.id aligned with the chosen filename stem when saving a new layout
    // or performing Save As to a new filename, avoiding duplicate meta.id collisions.
    const std::string stem = pathToUtf8(fs::path(path).stem());
    const std::string oldStem = m_filePath.empty() ? "" : pathToUtf8(fs::path(m_filePath).stem());
    if (safeFileStemId(stem)) {
        LayoutMeta meta = m_doc.layout().meta();
        const bool shouldSyncId = (meta.id.empty() || meta.id == "new_layout") ||
                                  (isSaveAs && stem != oldStem && meta.id == oldStem);
        if (shouldSyncId && meta.id != stem) {
            if (meta.name.empty() || meta.name == "New Layout")
                meta.name = stem;
            meta.id = stem;
            m_doc.setMeta(meta);
        }
    }

    if (!WriteFileBackup(path, m_doc.toJson())) {
        MessageBoxW(m_hwnd, L"Failed to write layout file.", L"Save", MB_ICONERROR);
        return false;
    }
    m_filePath = path;
    m_doc.markSaved();
    AddRecent(m_filePath);
    RefreshTitle();
    return true;
}

bool DesignerWindow::DoSave()
{
    if (m_filePath.empty()) return DoSaveAs();
    return SaveToPath(m_filePath, false);
}

bool DesignerWindow::DoSaveAs()
{
    std::wstring path = m_filePath;
    if (!BrowseFile(m_hwnd, true, LayoutsDir(), path)) return false;
    return SaveToPath(path, true);
}

void DesignerWindow::DoExport()
{
    std::wstring path;
    if (!BrowseFile(m_hwnd, true, LayoutsDir(), path)) return;
    if (!WriteFileBackup(path, m_doc.toJson()))
        MessageBoxW(m_hwnd, L"Failed to export layout.", L"Export", MB_ICONERROR);
}

// ---- Metadata + duplicate (modal dialogs) -----------------------------------

namespace {
struct MetaState {
    bool done = false, accepted = false;
    HWND id{}, name{}, lang{}, author{}, ver{}, desc{};
    LayoutMeta result;
};
LRESULT CALLBACK MetaProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    auto* st = reinterpret_cast<MetaState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_COMMAND && st) {
        int id = LOWORD(wp);
        if (id == IDOK) {
            wchar_t b[512];
            auto get = [&](HWND h) { GetWindowTextW(h, b, 511); return toUtf8(b); };
            st->result.id          = get(st->id);
            st->result.name        = get(st->name);
            st->result.language    = get(st->lang);
            st->result.author      = get(st->author);
            st->result.description = get(st->desc);
            GetWindowTextW(st->ver, b, 511);
            try {
                int v = std::stoi(b);
                st->result.version = (v >= 0 && v <= 1000000) ? v : 1;
            } catch (...) {
                st->result.version = 1;
            }
            st->accepted = true;
            st->done = true;
            return 0;
        }
        if (id == IDCANCEL) { st->done = true; return 0; }
    }
    if (msg == WM_CLOSE && st) { st->done = true; return 0; }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
} // namespace

void DesignerWindow::DoMetadata()
{
    static bool reg = false;
    const wchar_t* cls = L"AUKMetaDialog";
    if (!reg) {
        WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
        wc.lpfnWndProc   = MetaProc;
        wc.hInstance     = m_hInst;
        wc.lpszClassName = cls;
        wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        RegisterClassExW(&wc);
        reg = true;
    }
    MetaState st;
    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, cls, L"Layout Metadata",
        WS_POPUPWINDOW | WS_CAPTION, 0, 0, 470, 320,
        m_hwnd, nullptr, m_hInst, nullptr);
    if (!dlg) return;
    SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&st));
    auto mk = [&](const wchar_t* cl, const wchar_t* t, DWORD s, int x, int y, int w, int h, int id) {
        return CreateWindowExW(0, cl, t, WS_CHILD | WS_VISIBLE | s, x, y, w, h, dlg,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), m_hInst, nullptr);
    };
    const LayoutMeta& m = m_doc.layout().meta();
    struct Row { const wchar_t* label; HWND* out; std::wstring val; } rows[] = {
        { L"Identifier", &st.id,     toW(m.id) },
        { L"Name",       &st.name,   toW(m.name) },
        { L"Language",   &st.lang,   toW(m.language) },
        { L"Author",     &st.author, toW(m.author) },
        { L"Version",    &st.ver,    std::to_wstring(m.version) },
    };
    int y = 14;
    for (auto& r : rows) {
        mk(L"STATIC", r.label, 0, 14, y + 3, 92, 20, -1);
        *r.out = mk(L"EDIT", r.val.c_str(), WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL,
                    112, y, 326, 24, -1);
        y += 34;
    }
    mk(L"STATIC", L"Description", 0, 14, y + 3, 92, 20, -1);
    st.desc = mk(L"EDIT", toW(m.description).c_str(), WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL,
                 112, y, 326, 24, -1);
    y += 42;
    mk(L"BUTTON", L"OK",     BS_DEFPUSHBUTTON | WS_TABSTOP, 256, y, 88, 28, IDOK);
    mk(L"BUTTON", L"Cancel", WS_TABSTOP,                    350, y, 88, 28, IDCANCEL);

    RunModal(m_hwnd, dlg, st.done);
    if (st.accepted) { m_doc.setMeta(st.result); RefreshTitle(); RefreshValidation(); }
}

void DesignerWindow::DoDuplicate()
{
    LayoutMeta m = m_doc.layout().meta();
    m.id   += "_copy";
    m.name += " (copy)";
    m_doc.setMeta(m);
    m_filePath.clear();
    RefreshTitle();
    MessageBoxW(m_hwnd, L"Created an unsaved duplicate. Use Save As to write it to a new file.",
                L"Duplicate Layout", MB_ICONINFORMATION);
}

// ---- Validation / title -----------------------------------------------------

void DesignerWindow::RefreshValidation()
{
    SendMessageW(m_validation, LB_RESETCONTENT, 0, 0);
    auto rep = m_doc.validate();
    for (const auto& e : rep.errors)
        SendMessageW(m_validation, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>((L"ERROR: " + toW(e)).c_str()));
    for (const auto& w : rep.warnings)
        SendMessageW(m_validation, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>((L"warn: " + toW(w)).c_str()));
    if (rep.errors.empty() && rep.warnings.empty())
        SendMessageW(m_validation, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Layout is valid (0 errors, 0 warnings)."));

    wchar_t status[160];
    swprintf_s(status, L"Keys: %zu   Errors: %zu   Warnings: %zu   |   Double-click any key to edit",
               m_doc.layout().keys().size(), rep.errors.size(), rep.warnings.size());
    SendMessageW(m_status, SB_SETTEXTW, 0, reinterpret_cast<LPARAM>(status));
}

void DesignerWindow::RefreshTitle()
{
    const wchar_t* layerName =
        m_layer == Level::Base ? L"Base" : m_layer == Level::Shift ? L"Shift" :
        m_layer == Level::AltGr ? L"AltGr" : L"Shift+AltGr";
    std::wstring name = m_filePath.empty() ? L"(untitled)" : fs::path(m_filePath).filename().wstring();
    std::wstring title = L"Ancient Uyghur Layout Designer — " + name +
        (m_doc.dirty() ? L" *" : L"") + L"   [Layer: " + layerName + L"]";
    SetWindowTextW(m_hwnd, title.c_str());
}

// ---- Recent -----------------------------------------------------------------

std::wstring DesignerWindow::RecentStorePath() const
{
    return DataRootDir() + L"\\designer_recent.txt";
}

void DesignerWindow::LoadRecent()
{
    m_recent.clear();
    std::ifstream in(fs::path(RecentStorePath()), std::ios::binary);
    std::string line;
    while (std::getline(in, line) && m_recent.size() < 10) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) m_recent.push_back(toW(line));
    }
}

void DesignerWindow::SaveRecent()
{
    std::ofstream out(fs::path(RecentStorePath()), std::ios::binary | std::ios::trunc);
    for (const auto& p : m_recent) out << toUtf8(p) << "\n";
}

void DesignerWindow::AddRecent(const std::wstring& path)
{
    m_recent.erase(std::remove(m_recent.begin(), m_recent.end(), path), m_recent.end());
    m_recent.insert(m_recent.begin(), path);
    if (m_recent.size() > 10) m_recent.resize(10);
    SaveRecent();
    RebuildRecentMenu();
}

void DesignerWindow::RebuildRecentMenu()
{
    if (!m_recentMenu) return;
    while (GetMenuItemCount(m_recentMenu) > 0) DeleteMenu(m_recentMenu, 0, MF_BYPOSITION);
    if (m_recent.empty()) {
        AppendMenuW(m_recentMenu, MF_STRING | MF_GRAYED, 0, L"(none)");
        return;
    }
    for (size_t i = 0; i < m_recent.size(); ++i) {
        std::wstring label = std::to_wstring(i + 1) + L"  " + fs::path(m_recent[i]).filename().wstring();
        AppendMenuW(m_recentMenu, MF_STRING, IDM_RECENT_BASE + i, label.c_str());
    }
}

// ---- Live preview (direct WM_KEYDOWN/WM_SYSKEYDOWN -> core::Composer) -------

void DesignerWindow::SyncPreviewControl()
{
    std::u16string u16 = unicode::utf32ToUtf16(m_previewText);
    std::wstring w(reinterpret_cast<const wchar_t*>(u16.c_str()), u16.size());
    SetWindowTextW(m_preview, w.c_str());
    SendMessageW(m_preview, EM_SETSEL, w.size(), w.size());
    SendMessageW(m_preview, EM_SCROLLCARET, 0, 0);
}

bool DesignerWindow::HandlePreviewKeyDown(unsigned vk)
{
    switch (vk) {
        case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT:
        case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL:
        case VK_MENU: case VK_LMENU: case VK_RMENU:
        case VK_LWIN: case VK_RWIN: case VK_CAPITAL:
            return false;
        default:
            break;
    }

    auto down = [](int k) { return (GetKeyState(k) & 0x8000) != 0; };
    const bool shift = down(VK_SHIFT);
    const bool ctrl  = down(VK_CONTROL);
    const bool lAlt  = down(VK_LMENU);
    const bool rAlt  = down(VK_RMENU);
    const bool win   = down(VK_LWIN) || down(VK_RWIN);
    const bool caps  = (GetKeyState(VK_CAPITAL) & 1) != 0;
    const bool altgr = rAlt || (ctrl && lAlt);

    // Let Ctrl+C / Ctrl+A / Win+_ shortcuts work naturally on the EDIT control.
    if (win || (lAlt && !altgr) || (ctrl && !altgr)) {
        m_previewComposer.reset();
        return false;
    }

    KeyInput in;
    in.vk    = vk;
    in.shift = shift;
    in.altgr = altgr;
    in.caps  = caps;

    EmitOp op = m_previewComposer.process(in);

    for (int i = 0; i < op.backspaces && !m_previewText.empty(); ++i) {
        // Edit-buffer newline is CRLF: pop both '\r' and '\n' as one break.
        if (m_previewText.size() >= 2 &&
            m_previewText.back() == U'\n' &&
            m_previewText[m_previewText.size() - 2] == U'\r') {
            m_previewText.pop_back();
            m_previewText.pop_back();
        } else {
            m_previewText.pop_back();
        }
    }
    m_previewText += op.insert;

    if (!op.suppress) {
        if (vk == vk::Back) {
            if (!m_previewText.empty()) {
                if (m_previewText.size() >= 2 &&
                    m_previewText.back() == U'\n' &&
                    m_previewText[m_previewText.size() - 2] == U'\r') {
                    m_previewText.pop_back();
                    m_previewText.pop_back();
                } else {
                    m_previewText.pop_back();
                }
            }
        } else if (vk == vk::Space) {
            m_previewText += U' ';
        } else if (vk == vk::Enter) {
            m_previewText += U"\r\n";
        } else if (vk == vk::Tab) {
            m_previewText += U'\t';
        } else {
            // Translate unmapped key via OS ToUnicode so Shift+digit (!@#) works.
            BYTE ks[256] = {};
            if (GetKeyboardState(ks)) {
                wchar_t wbuf[8] = {};
                UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
                int n = ToUnicode(vk, scan, ks, wbuf, 7, 0x4);
                if (n > 0) {
                    std::u16string u16(reinterpret_cast<const char16_t*>(wbuf),
                                       static_cast<size_t>(n));
                    std::u32string u32 = unicode::utf16ToUtf32(u16);
                    for (char32_t cp : u32)
                        if (cp >= 0x20) m_previewText += cp;
                }
            }
        }
    }

    SyncPreviewControl();
    return true;
}

LRESULT CALLBACK DesignerWindow::PreviewProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                             UINT_PTR, DWORD_PTR ref)
{
    auto* self = reinterpret_cast<DesignerWindow*>(ref);
    if (self) {
        if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
            if (self->HandlePreviewKeyDown(static_cast<unsigned>(wp)))
                return 0;
        } else if (msg == WM_CHAR || msg == WM_SYSCHAR) {
            // Suppress translated WM_CHAR/WM_SYSCHAR when we already handled WM_KEYDOWN
            // (keep Ctrl+C = 0x03 / Ctrl+A = 0x01 working for copy/select-all).
            if (wp >= 0x20 || wp == L'\b' || wp == L'\r' || wp == L'\t')
                return 0;
            if (msg == WM_SYSCHAR)
                return 0; // silence AltGr system beep in EDIT control
        }
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

// ---- Window proc ------------------------------------------------------------

LRESULT CALLBACK DesignerWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    DesignerWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<DesignerWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<DesignerWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->Handle(hwnd, msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT DesignerWindow::Handle(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
        case WM_SIZE:    Layout(); return 0;
        case WM_COMMAND: OnCommand(LOWORD(wp)); return 0;
        case WM_KEYDOWN:
            if (GetFocus() != m_preview) {
                if (wp == VK_RETURN && m_selectedVk) { DoEditSelectedKey(); return 0; }
                if (wp == VK_DELETE && m_selectedVk) { DoClearSelectedKey(); return 0; }
            }
            break;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            PaintCanvas(hdc, CanvasRect());
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            SetFocus(hwnd); // move focus out of preview when clicking the canvas
            const int px = static_cast<int>(static_cast<short>(LOWORD(lp)));
            const int py = static_cast<int>(static_cast<short>(HIWORD(lp)));
            unsigned vk = HitTestCanvas(px, py);
            if (vk) {
                m_selectedVk = vk;
                RECT c = CanvasRect();
                InvalidateRect(hwnd, &c, FALSE);
                wchar_t s[96];
                swprintf_s(s, L"Selected key: %hs   (Enter or double-click to edit, Del to clear)",
                           vk::toName(vk).c_str());
                SendMessageW(m_status, SB_SETTEXTW, 0, reinterpret_cast<LPARAM>(s));
            }
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            const int px = static_cast<int>(static_cast<short>(LOWORD(lp)));
            const int py = static_cast<int>(static_cast<short>(HIWORD(lp)));
            unsigned vk = HitTestCanvas(px, py);
            if (vk) { m_selectedVk = vk; DoEditSelectedKey(); }
            return 0;
        }
        case WM_CLOSE:
            if (ConfirmDiscardIfDirty()) DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            if (m_uiFont)         { DeleteObject(m_uiFont);         m_uiFont = nullptr; }
            if (m_capFont)        { DeleteObject(m_capFont);        m_capFont = nullptr; }
            if (m_asciiGlyphFont) { DeleteObject(m_asciiGlyphFont); m_asciiGlyphFont = nullptr; }
            if (m_uyghurFont)     { DeleteObject(m_uyghurFont);     m_uyghurFont = nullptr; }
            if (m_previewFont)    { DeleteObject(m_previewFont);    m_previewFont = nullptr; }
            win::UnloadPrivateBundledFonts(m_loadedFonts);
            m_loadedFonts.clear();
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
