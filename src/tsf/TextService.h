// TextService.h — the TSF text input processor.
//
// Implements the standard text-service interface set:
//   ITfTextInputProcessor   (activation),
//   ITfThreadMgrEventSink    (focus / document lifecycle),
//   ITfKeyEventSink          (keystroke interception),
//   ITfCompositionSink       (composition termination).
// Keystrokes are translated into core::KeyInput and run through the shared,
// unit-tested core::Composer; the resulting edits are applied to the focused
// document through a TSF edit session (see EditSession.*).
#pragma once

#include "Globals.h"
#include "../win/WinPaths.h"
#include "../core/KeyboardLayoutManager.hpp"
#include "../core/Composer.hpp"

#include <string>

class CTextService final : public ITfTextInputProcessor,
                           public ITfThreadMgrEventSink,
                           public ITfKeyEventSink,
                           public ITfCompositionSink {
public:
    CTextService();

    // IUnknown
    STDMETHODIMP          QueryInterface(REFIID riid, void** ppv) override;
    STDMETHODIMP_(ULONG)  AddRef() override;
    STDMETHODIMP_(ULONG)  Release() override;

    // ITfTextInputProcessor
    STDMETHODIMP Activate(ITfThreadMgr* ptim, TfClientId tid) override;
    STDMETHODIMP Deactivate() override;

    // ITfThreadMgrEventSink
    STDMETHODIMP OnInitDocumentMgr(ITfDocumentMgr*) override;
    STDMETHODIMP OnUninitDocumentMgr(ITfDocumentMgr*) override;
    STDMETHODIMP OnSetFocus(ITfDocumentMgr* pdimFocus, ITfDocumentMgr* pdimPrev) override;
    STDMETHODIMP OnPushContext(ITfContext*) override;
    STDMETHODIMP OnPopContext(ITfContext*) override;

    // ITfKeyEventSink
    STDMETHODIMP OnSetFocus(BOOL fForeground) override;
    STDMETHODIMP OnTestKeyDown(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) override;
    STDMETHODIMP OnKeyDown(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) override;
    STDMETHODIMP OnTestKeyUp(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) override;
    STDMETHODIMP OnKeyUp(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) override;
    STDMETHODIMP OnPreservedKey(ITfContext* pic, REFGUID rguid, BOOL* pfEaten) override;

    // ITfCompositionSink
    STDMETHODIMP OnCompositionTerminated(TfEditCookie ecWrite, ITfComposition* pComposition) override;

    TfClientId ClientId() const { return m_clientId; }

private:
    ~CTextService();

    bool InitKeyEventSink();
    void UninitKeyEventSink();
    bool InitThreadMgrEventSink();
    void UninitThreadMgrEventSink();

    void InitSharedState();
    void UninitSharedState();
    void SetSharedFocus(bool focused);

    void LoadOrReloadLayout(bool force);
    std::string ReadPreferredLayoutId() const;
    std::wstring ResolveLayoutsDirectory() const;

    // Shared handler for real + test key-down.
    bool HandleKeyDown(ITfContext* pic, WPARAM wParam, LPARAM lParam, bool apply);
    bool ApplyEdit(ITfContext* pic, const core::EmitOp& op);
    static bool IsModifierVk(unsigned vk);

    LONG              m_cRef;
    ITfThreadMgr*     m_pThreadMgr      = nullptr;
    TfClientId        m_clientId        = TF_CLIENTID_NULL;
    DWORD             m_threadMgrCookie = TF_INVALID_COOKIE;

    HANDLE                 m_sharedMap   = nullptr;
    win::SharedInputState* m_sharedState = nullptr;

    std::wstring                m_dataRoot;
    std::wstring                m_configPath;
    std::wstring                m_layoutsDir;
    std::wstring                m_activeLayoutPath;
    FILETIME                    m_configWriteTime     = {};
    FILETIME                    m_layoutsDirWriteTime = {};
    FILETIME                    m_layoutFileWriteTime = {};
    ULONGLONG                   m_lastReloadCheckTick = 0;

    core::KeyboardLayoutManager m_manager;
    core::Composer              m_composer;
    bool                        m_haveLayout = false;
    bool                        m_eatenVk[256] = {};
    LPARAM                      m_lastTestBackLParam = 0;
};
