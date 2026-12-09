#include "EditSession.h"
#include "../core/Unicode.hpp"

#include <vector>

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

    // Current selection (the insertion point / selected range).
    TF_SELECTION sel = {};
    ULONG fetched = 0;
    if (FAILED(m_pContext->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &fetched)) || fetched == 0)
        return S_OK; // nothing to act on
    ITfRange* range = sel.range; // owned; released below

    std::u32string toInsert = m_op.insert;

    // 1. Delete the preceding UTF-16 code units requested by the reconciliation
    //    model, AFTER verifying that the document before the caret actually
    //    contains m_op.expectedDelete (protects against mouse-click caret moves!).
    const int deleteUnits = m_op.backspacesUtf16;
    if (deleteUnits > 0) {
        ITfRange* del = nullptr;
        if (SUCCEEDED(range->Clone(&del)) && del) {
            del->Collapse(ec, TF_ANCHOR_START);
            LONG shifted = 0;
            del->ShiftStart(ec, -deleteUnits, &shifted, nullptr);

            bool matchesExpected = true;
            if (!m_op.expectedDelete.empty()) {
                const std::u16string exp16 = core::unicode::utf32ToUtf16(m_op.expectedDelete);
                if (shifted != -static_cast<LONG>(exp16.size())) {
                    matchesExpected = false;
                } else {
                    std::vector<WCHAR> actual(exp16.size() + 1, 0);
                    ULONG cch = 0;
                    if (SUCCEEDED(del->GetText(ec, 0, actual.data(),
                                               static_cast<ULONG>(exp16.size()), &cch)) &&
                        cch == exp16.size()) {
                        for (size_t i = 0; i < exp16.size(); ++i) {
                            if (static_cast<char16_t>(actual[i]) != exp16[i]) {
                                matchesExpected = false;
                                break;
                            }
                        }
                    } else {
                        matchesExpected = false;
                    }
                }
            }

            if (matchesExpected && shifted < 0) {
                // Defensive surrogate-pair guard: never leave an orphaned high surrogate.
                WCHAR firstCh = 0;
                ULONG cch = 0;
                if (SUCCEEDED(del->GetText(ec, 0, &firstCh, 1, &cch)) && cch == 1 &&
                    core::unicode::isLowSurrogate(static_cast<char32_t>(firstCh))) {
                    LONG extra = 0;
                    del->ShiftStart(ec, -1, &extra, nullptr);
                }
                del->SetText(ec, 0, L"", 0);
            } else if (!matchesExpected) {
                // The user moved the caret externally (mouse click / paste / undo).
                // Leave surrounding host text untouched and insert only rawCommit.
                m_contextMismatch = true;
                toInsert = m_op.rawCommit;
            }
            del->Release();
        }
    }

    // 2. Insert the new text at the selection and collapse the caret to the end.
    if (!toInsert.empty()) {
        std::u16string u16 = core::unicode::utf32ToUtf16(toInsert);
        ITfInsertAtSelection* insert = nullptr;
        if (SUCCEEDED(m_pContext->QueryInterface(IID_ITfInsertAtSelection,
                                                 reinterpret_cast<void**>(&insert))) && insert) {
            ITfRange* inserted = nullptr;
            HRESULT hrIns = insert->InsertTextAtSelection(ec, TF_IAS_NOQUERY,
                reinterpret_cast<const WCHAR*>(u16.c_str()),
                static_cast<LONG>(u16.size()), &inserted);
            if (SUCCEEDED(hrIns) && inserted) {
                inserted->Collapse(ec, TF_ANCHOR_END);
                TF_SELECTION endSel = {};
                endSel.range = inserted;
                endSel.style.ase = TF_AE_NONE;
                endSel.style.fInterimChar = FALSE;
                m_pContext->SetSelection(ec, 1, &endSel);
                inserted->Release();
            }
            insert->Release();
        }
    }

    range->Release();
    return S_OK;
}
