#include "EditSession.h"
#include "../core/Unicode.hpp"

#include <algorithm>
#include <string>

CEditSession::CEditSession(ITfContext* pContext, const core::EmitOp& op)
    : m_cRef(1), m_pContext(pContext), m_op(op)
{
    if (m_pContext) m_pContext->AddRef();
    DllAddRef();
}

CEditSession::~CEditSession()
{
    if (m_pContext) m_pContext->Release();
    DllRelease();
}

STDMETHODIMP CEditSession::QueryInterface(REFIID riid, void** ppv)
{
    if (!ppv) return E_INVALIDARG;
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfEditSession))
        *ppv = static_cast<ITfEditSession*>(this);
    else { *ppv = nullptr; return E_NOINTERFACE; }
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG) CEditSession::AddRef()
{
    return static_cast<ULONG>(InterlockedIncrement(&m_cRef));
}

STDMETHODIMP_(ULONG) CEditSession::Release()
{
    LONG c = InterlockedDecrement(&m_cRef);
    if (c == 0) delete this;
    return static_cast<ULONG>(c);
}

STDMETHODIMP CEditSession::DoEditSession(TfEditCookie ec)
{
    if (!m_pContext) return E_FAIL;

    TF_SELECTION sel{};
    ULONG fetched = 0;
    HRESULT hr = m_pContext->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &fetched);
    if (FAILED(hr)) return hr;
    if (!fetched || !sel.range) return E_FAIL;

    ITfRange* range = sel.range;
    if (m_op.backspacesUtf16 > 0) {
        // A selection, short read, failed range operation or changed preceding
        // text means we cannot safely replace any part of the previous commit.
        ITfRange* preceding = nullptr;
        BOOL empty = FALSE;
        LONG shifted = 0;
        ULONG read = 0;
        const auto expected = core::unicode::utf32ToUtf16(m_op.expectedDelete);
        std::wstring actual(expected.size(), L'\0');
        const bool verified =
            expected.size() == static_cast<size_t>(m_op.backspacesUtf16) &&
            SUCCEEDED(range->IsEmpty(ec, &empty)) && empty &&
            SUCCEEDED(range->Clone(&preceding)) && preceding &&
            SUCCEEDED(preceding->ShiftStart(ec, -m_op.backspacesUtf16, &shifted, nullptr)) &&
            shifted == -m_op.backspacesUtf16 &&
            SUCCEEDED(preceding->GetText(ec, 0, actual.data(),
                                         static_cast<ULONG>(actual.size()), &read)) &&
            read == expected.size() && std::equal(expected.begin(), expected.end(), actual.begin());
        if (verified) {
            range->Release();
            range = preceding;
        } else {
            if (preceding) preceding->Release();
            m_contextMismatch = true;
        }
    }

    // Replace the verified range in one operation. Separate delete/insert
    // calls can lose the old text if the host rejects the second operation.
    const auto u16 = core::unicode::utf32ToUtf16(m_contextMismatch ? m_op.rawCommit : m_op.insert);
    const std::wstring text(u16.begin(), u16.end());
    if (!m_contextMismatch || !text.empty()) {
        hr = range->SetText(ec, 0, text.c_str(), static_cast<LONG>(text.size()));
        if (SUCCEEDED(hr)) {
            TF_SELECTION end{};
            end.range = range;
            end.style.ase = TF_AE_NONE;
            // The edit already succeeded. Don't duplicate it by passing the key
            // through if only caret placement failed.
            if (FAILED(range->Collapse(ec, TF_ANCHOR_END)) ||
                FAILED(m_pContext->SetSelection(ec, 1, &end)))
                m_contextMismatch = true;
        }
    }

    range->Release();
    return hr;
}
