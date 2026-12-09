// DesignerWindow.h — the main layout-designer window.
//
// Owns a core::LayoutDocument and presents it: a double-buffered owner-drawn
// keyboard canvas (ANSI/ISO), a layer selector, a live-typing preview powered
// directly by core::Composer + privately loaded Qocho Old Uyghur Regular v1.001,
// a validation panel, toolbar, status bar, and full File/Edit/View/Layout menus.
#pragma once

#include <windows.h>
#include <string>
#include <vector>
#include "../core/LayoutDocument.hpp"
#include "../core/Composer.hpp"
#include "../core/KeyCaps.hpp"

class DesignerWindow {
public:
    int Run(HINSTANCE hInstance, int nCmdShow, const std::wstring& initialFile = {});

private:
    bool Create();
    void BuildMenu();
    void UpdateMenuChecks();
    void Layout();                 // reposition child controls on resize
    void PaintCanvas(HDC hdc, const RECT& area);
    unsigned HitTestCanvas(int px, int py) const;
    RECT CanvasRect() const;

    // Commands.
    void OnCommand(int id);
    void DoNew(bool markClean = false);
    bool OpenPath(const std::wstring& path);
    void DoOpen(); void DoImport(); bool DoSave(); bool DoSaveAs();
    bool SaveToPath(const std::wstring& path, bool isSaveAs);
    void DoExport(); void DoEditSelectedKey(); void DoClearSelectedKey();
    void DoMetadata(); void DoDuplicate(); void ClearPreview();
    void RefreshValidation();
    void RefreshTitle();
    void SetLayer(core::Level l);
    void SetBoard(core::BoardType b);

    // File helpers.
    bool ReadFile(const std::wstring& path, std::string& out);
    bool WriteFileBackup(const std::wstring& path, const std::string& data);
    bool ConfirmDiscardIfDirty();

    // Recent layouts (persisted under the resolved portable or %APPDATA% root).
    void LoadRecent(); void SaveRecent(); void AddRecent(const std::wstring& path);
    void RebuildRecentMenu();
    std::wstring DataRootDir() const;
    std::wstring LayoutsDir() const;
    std::wstring RecentStorePath() const;

    // Live-preview keystroke subclass callback.
    static LRESULT CALLBACK PreviewProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    bool HandlePreviewKeyDown(unsigned vk);
    void SyncPreviewControl();

    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT Handle(HWND, UINT, WPARAM, LPARAM);

    HINSTANCE m_hInst          = nullptr;
    HWND      m_hwnd           = nullptr;
    HWND      m_status         = nullptr;
    HWND      m_previewLabel   = nullptr;
    HWND      m_preview        = nullptr;
    HWND      m_validLabel     = nullptr;
    HWND      m_validation     = nullptr;
    HMENU     m_menu           = nullptr;
    HMENU     m_viewMenu       = nullptr;
    HMENU     m_recentMenu     = nullptr;
    HFONT     m_uiFont         = nullptr;
    HFONT     m_capFont        = nullptr;
    HFONT     m_asciiGlyphFont = nullptr;
    HFONT     m_uyghurFont     = nullptr;
    HFONT     m_previewFont    = nullptr;

    std::vector<std::wstring> m_loadedFonts;

    core::LayoutDocument m_doc;
    core::BoardType      m_board = core::BoardType::ANSI;
    core::Level          m_layer = core::Level::Base;
    unsigned             m_selectedVk = 0;
    std::wstring         m_filePath;      // empty => untitled
    std::vector<std::wstring> m_recent;

    std::u32string m_previewText;
    core::Composer m_previewComposer;
};
