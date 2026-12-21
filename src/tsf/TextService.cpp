#include "TextService.h"
#include "EditSession.h"
#include "../core/VirtualKeys.hpp"
#include "../core/Ascii.hpp"

#include <filesystem>
#include <fstream>
#include <new>
#include <cstring>

namespace fs = std::filesystem;

namespace {
bool HasAnyJsonLayout(const std::wstring& dir)
{
    std::error_code ec;
    if (!fs::is_directory(fs::path(dir), ec))
        return false;
    for (fs::directory_iterator it(fs::path(dir), ec), end; !ec && it != end; it.increment(ec)) {
        const auto& entry = *it;
        std::error_code fec;
        if (!entry.is_regular_file(fec) || fec) continue;
        std::wstring ext = entry.path().extension().wstring();
        if (ext.size() == 5 &&
            (ext[1] == L'j' || ext[1] == L'J') &&
            (ext[2] == L's' || ext[2] == L'S') &&
            (ext[3] == L'o' || ext[3] == L'O') &&
            (ext[4] == L'n' || ext[4] == L'N')) {
            return true;
        }
    }
    return false;
}
} // namespace

CTextService::CTextService() : m_cRef(1) { DllAddRef(); }

CTextService::~CTextService()
{
    UninitSharedState();
    DllRelease();
}

// ---- IUnknown ---------------------------------------------------------------

STDMETHODIMP CTextService::QueryInterface(REFIID riid, void** ppv)
{
    if (!ppv) return E_INVALIDARG;
    if (IsEqualIID(riid, IID_IUnknown) ||
        IsEqualIID(riid, IID_ITfTextInputProcessor))
        *ppv = static_cast<ITfTextInputProcessor*>(this);
    else if (IsEqualIID(riid, IID_ITfThreadMgrEventSink))
        *ppv = static_cast<ITfThreadMgrEventSink*>(this);
    else if (IsEqualIID(riid, IID_ITfKeyEventSink))
        *ppv = static_cast<ITfKeyEventSink*>(this);
    else if (IsEqualIID(riid, IID_ITfCompositionSink))
        *ppv = static_cast<ITfCompositionSink*>(this);
    else { *ppv = nullptr; return E_NOINTERFACE; }
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG) CTextService::AddRef()
{
    return static_cast<ULONG>(InterlockedIncrement(&m_cRef));
}

STDMETHODIMP_(ULONG) CTextService::Release()
{
    LONG c = InterlockedDecrement(&m_cRef);
    if (c == 0) delete this;
    return static_cast<ULONG>(c);
}

// ---- Shared IPC state (coexistence with WH_KEYBOARD_LL hook app) ------------

void CTextService::InitSharedState()
{
    if (m_sharedState) return;
    m_sharedMap = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                     0, sizeof(win::SharedInputState), win::kSharedStateName);
    if (!m_sharedMap) return;
    const bool existed = (GetLastError() == ERROR_ALREADY_EXISTS);
    m_sharedState = static_cast<win::SharedInputState*>(
        MapViewOfFile(m_sharedMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(win::SharedInputState)));
    if (m_sharedState) {
        if (!existed) {
            m_sharedState->tsfActiveCount     = 0;
            m_sharedState->tsfFocusedThreadId = 0;
        }
        InterlockedIncrement(&m_sharedState->tsfActiveCount);
        SetSharedFocus(true);
    }
}

void CTextService::SetSharedFocus(bool focused)
{
    if (!m_sharedState) return;
    const LONG tid = static_cast<LONG>(GetCurrentThreadId());
    if (focused) {
        InterlockedExchange(&m_sharedState->tsfFocusedThreadId, tid);
    } else {
        InterlockedCompareExchange(&m_sharedState->tsfFocusedThreadId, 0, tid);
    }
}

void CTextService::UninitSharedState()
{
    if (m_sharedState) {
        SetSharedFocus(false);
        InterlockedDecrement(&m_sharedState->tsfActiveCount);
        UnmapViewOfFile(m_sharedState);
        m_sharedState = nullptr;
    }
    if (m_sharedMap) {
        CloseHandle(m_sharedMap);
        m_sharedMap = nullptr;
    }
}

// ---- Activation & Layout Hot-Reload -----------------------------------------

STDMETHODIMP CTextService::Activate(ITfThreadMgr* ptim, TfClientId tid)
{
    if (!ptim) return E_INVALIDARG;
    m_pThreadMgr = ptim;
    m_pThreadMgr->AddRef();
    m_clientId = tid;

    m_dataRoot   = win::ResolveDataRoot(g_hInst);
    m_configPath = m_dataRoot + L"\\config.ini";

    m_manager.setOnChange([this](const core::KeyboardLayout* l) {
        m_composer.setLayout(l);
    });
    LoadOrReloadLayout(true);

    if (!InitThreadMgrEventSink()) { Deactivate(); return E_FAIL; }
    if (!InitKeyEventSink())       { Deactivate(); return E_FAIL; }
    InitSharedState();
    return S_OK;
}

STDMETHODIMP CTextService::Deactivate()
{
    UninitSharedState();
    UninitKeyEventSink();
    UninitThreadMgrEventSink();
    if (m_pThreadMgr) { m_pThreadMgr->Release(); m_pThreadMgr = nullptr; }
    m_clientId = TF_CLIENTID_NULL;
    m_composer.reset();
    std::memset(m_eatenVk, 0, sizeof(m_eatenVk));
    return S_OK;
}

std::string CTextService::ReadPreferredLayoutId() const
{
    std::ifstream in(fs::path(m_configPath), std::ios::binary);
    if (!in.is_open())
        return "old_uyghur";

    std::string line;
    std::string preferred = "old_uyghur";
    bool first = true;
    while (std::getline(in, line)) {
        if (first) {
            first = false;
            if (line.size() >= 3 &&
                static_cast<unsigned char>(line[0]) == 0xEF &&
                static_cast<unsigned char>(line[1]) == 0xBB &&
                static_cast<unsigned char>(line[2]) == 0xBF) {
                line.erase(0, 3);
            }
        }
        std::string s = core::ascii::trim(line);
        if (s.empty() || s[0] == '#' || s[0] == ';' || s[0] == '[') continue;
        auto eq = s.find('=');
        if (eq == std::string::npos) continue;
        if (core::ascii::trim(s.substr(0, eq)) == "layout") {
            std::string val = core::ascii::trim(s.substr(eq + 1));
            if (!val.empty())
                preferred = val;
        }
    }
    return preferred;
}

std::wstring CTextService::ResolveLayoutsDirectory() const
{
    const std::wstring userLayouts = m_dataRoot + L"\\layouts";
    if (HasAnyJsonLayout(userLayouts))
        return userLayouts;

    // Fallback to bundled layouts beside AncientUyghurTsf.dll if %APPDATA% has
    // not been seeded yet (e.g. user ran regsvr32 before AncientUyghurKeyboard.exe).
    const std::wstring bundledLayouts = win::ModuleDir(g_hInst) + L"\\layouts";
    if (HasAnyJsonLayout(bundledLayouts))
        return bundledLayouts;

    return userLayouts;
}

void CTextService::LoadOrReloadLayout(bool force)
{
    const ULONGLONG now = GetTickCount64();
    if (!force && (now - m_lastReloadCheckTick) < 1000ULL)
        return;
    m_lastReloadCheckTick = now;

    const auto directory = win::WideToUtf8(ResolveLayoutsDirectory());
    const auto preferred = ReadPreferredLayoutId();
    if (force)
        m_manager.initialize(directory, preferred);
    else
        m_manager.refresh(directory, preferred);
}

bool CTextService::InitThreadMgrEventSink()
{
    ITfSource* src = nullptr;
    if (FAILED(m_pThreadMgr->QueryInterface(IID_ITfSource, reinterpret_cast<void**>(&src))) || !src)
        return false;
    HRESULT hr = src->AdviseSink(IID_ITfThreadMgrEventSink,
                                 static_cast<ITfThreadMgrEventSink*>(this), &m_threadMgrCookie);
    src->Release();
    return SUCCEEDED(hr);
}

void CTextService::UninitThreadMgrEventSink()
{
    if (m_threadMgrCookie == TF_INVALID_COOKIE || !m_pThreadMgr) return;
    ITfSource* src = nullptr;
    if (SUCCEEDED(m_pThreadMgr->QueryInterface(IID_ITfSource, reinterpret_cast<void**>(&src))) && src) {
        src->UnadviseSink(m_threadMgrCookie);
        src->Release();
    }
    m_threadMgrCookie = TF_INVALID_COOKIE;
}

bool CTextService::InitKeyEventSink()
{
    ITfKeystrokeMgr* ksm = nullptr;
    if (FAILED(m_pThreadMgr->QueryInterface(IID_ITfKeystrokeMgr, reinterpret_cast<void**>(&ksm))) || !ksm)
        return false;
    HRESULT hr = ksm->AdviseKeyEventSink(m_clientId, static_cast<ITfKeyEventSink*>(this), TRUE);
    ksm->Release();
    return SUCCEEDED(hr);
}

void CTextService::UninitKeyEventSink()
{
    if (!m_pThreadMgr || m_clientId == TF_CLIENTID_NULL) return;
    ITfKeystrokeMgr* ksm = nullptr;
    if (SUCCEEDED(m_pThreadMgr->QueryInterface(IID_ITfKeystrokeMgr, reinterpret_cast<void**>(&ksm))) && ksm) {
        ksm->UnadviseKeyEventSink(m_clientId);
        ksm->Release();
    }
}

// ---- ITfThreadMgrEventSink --------------------------------------------------

STDMETHODIMP CTextService::OnInitDocumentMgr(ITfDocumentMgr*)   { return S_OK; }
STDMETHODIMP CTextService::OnUninitDocumentMgr(ITfDocumentMgr*) { return S_OK; }

STDMETHODIMP CTextService::OnSetFocus(ITfDocumentMgr* pdimFocus, ITfDocumentMgr*)
{
    m_composer.reset();
    SetSharedFocus(pdimFocus != nullptr);
    if (pdimFocus)
        LoadOrReloadLayout(false);
    return S_OK;
}

STDMETHODIMP CTextService::OnPushContext(ITfContext*) { m_composer.reset(); return S_OK; }
STDMETHODIMP CTextService::OnPopContext(ITfContext*)  { m_composer.reset(); return S_OK; }

// ---- ITfKeyEventSink --------------------------------------------------------

STDMETHODIMP CTextService::OnSetFocus(BOOL fForeground)
{
    m_composer.reset();
    std::memset(m_eatenVk, 0, sizeof(m_eatenVk));
    SetSharedFocus(fForeground != FALSE);
    if (fForeground)
        LoadOrReloadLayout(false);
    return S_OK;
}

bool CTextService::ApplyEdit(ITfContext* pic, const core::EmitOp& op)
{
    if (op.empty()) return true;
    if (!pic) return false;

    CEditSession* session = new (std::nothrow) CEditSession(pic, op);
    if (!session)
        return false;

    HRESULT hrSession = E_FAIL;
    HRESULT hr = pic->RequestEditSession(
        m_clientId, session, TF_ES_SYNC | TF_ES_READWRITE, &hrSession);

    if (SUCCEEDED(hr) && SUCCEEDED(hrSession)) {
        if (session->ContextMismatchDetected())
            m_composer.reset();
    } else if (hr == TF_E_SYNCHRONOUS || hrSession == TF_E_SYNCHRONOUS) {
        // Fallback to async edit session for UWP / Chromium hosts when needed.
        hrSession = E_FAIL;
        hr = pic->RequestEditSession(
            m_clientId, session, TF_ES_ASYNC | TF_ES_READWRITE, &hrSession);
        // The host can still move the selection or reject this deferred edit.
        m_composer.reset();
    }

    session->Release();
    return SUCCEEDED(hr) && SUCCEEDED(hrSession);
}

bool CTextService::HandleKeyDown(ITfContext* pic, WPARAM wParam, LPARAM, bool apply)
{
    LoadOrReloadLayout(false);
    if (!m_composer.layout()) return false;
    const unsigned vk = static_cast<unsigned>(wParam);
    if (core::vk::isModifier(vk)) return false;

    auto down = [](int k) { return (GetKeyState(k) & 0x8000) != 0; };
    const bool shift = down(VK_SHIFT);
    const bool ctrl  = down(VK_CONTROL);
    const bool lAlt  = down(VK_LMENU);
    const bool rAlt  = down(VK_RMENU);
    const bool win   = down(VK_LWIN) || down(VK_RWIN);
    const bool caps  = (GetKeyState(VK_CAPITAL) & 1) != 0;

    // Treat Right Alt alone (for US QWERTY) OR Ctrl+LeftAlt as AltGr.
    const bool altgr = rAlt || (ctrl && lAlt);
    if (win || (lAlt && !altgr) || (ctrl && !altgr)) {
        m_composer.reset();
        return false; // let real shortcuts through
    }

    // Prediction path (OnTestKeyDown): decide whether OnKeyDown must run.
    if (!apply) {
        if (m_composer.deadPending() || m_composer.composing())
            return true;
        if (vk == core::vk::Back) {
            // TestKeyDown can repeat for one message, and separate presses
            // often have identical lParams. Dropping the window is idempotent.
            m_composer.reset();
            return false;
        }
        if (vk == core::vk::Enter || vk == core::vk::Tab) {
            m_composer.notifyPassThroughKey(vk);
            return false;
        }
        const bool mapped = (m_composer.layout()->resolve(vk, shift, altgr, caps) != nullptr);
        if (!mapped)
            m_composer.notifyPassThroughKey(vk);
        return mapped;
    }

    core::KeyInput in;
    in.vk    = vk;
    in.shift = shift;
    in.altgr = altgr;
    in.caps  = caps;

    core::EmitOp op = m_composer.process(in);

    if (!ApplyEdit(pic, op)) {
        m_composer.reset();
        m_eatenVk[vk & 0xFFu] = false;
        return false;
    }

    m_eatenVk[vk & 0xFFu] = op.suppress;
    return op.suppress;
}

STDMETHODIMP CTextService::OnTestKeyDown(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten)
{
    if (!pfEaten) return E_INVALIDARG;
    *pfEaten = HandleKeyDown(pic, wParam, lParam, /*apply*/ false) ? TRUE : FALSE;
    return S_OK;
}

STDMETHODIMP CTextService::OnKeyDown(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten)
{
    if (!pfEaten) return E_INVALIDARG;
    *pfEaten = HandleKeyDown(pic, wParam, lParam, /*apply*/ true) ? TRUE : FALSE;
    return S_OK;
}

STDMETHODIMP CTextService::OnTestKeyUp(ITfContext*, WPARAM wParam, LPARAM, BOOL* pfEaten)
{
    if (!pfEaten) return E_INVALIDARG;
    const unsigned vk = static_cast<unsigned>(wParam) & 0xFFu;
    *pfEaten = m_eatenVk[vk] ? TRUE : FALSE;
    return S_OK;
}

STDMETHODIMP CTextService::OnKeyUp(ITfContext*, WPARAM wParam, LPARAM, BOOL* pfEaten)
{
    if (!pfEaten) return E_INVALIDARG;
    const unsigned vk = static_cast<unsigned>(wParam) & 0xFFu;
    if (m_eatenVk[vk]) {
        m_eatenVk[vk] = false;
        *pfEaten = TRUE;
        return S_OK;
    }
    *pfEaten = FALSE;
    return S_OK;
}

STDMETHODIMP CTextService::OnPreservedKey(ITfContext*, REFGUID, BOOL* pfEaten)
{
    if (!pfEaten) return E_INVALIDARG;
    *pfEaten = FALSE;
    return S_OK;
}

STDMETHODIMP CTextService::OnCompositionTerminated(TfEditCookie, ITfComposition*) { return S_OK; }
