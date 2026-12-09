// EditSession.h — applies a composed edit to the focused document.
//
// TSF requires document changes to happen inside an edit session with an edit
// cookie. This session receives a core::EmitOp (preceding characters to delete
// + text to insert) and verifies that the characters preceding the selection
// still match m_op.expectedDelete before deleting them, protecting the host
// document if the user moved the caret with a mouse click.
#pragma once

#include "Globals.h"
#include "../core/Composer.hpp"

class CEditSession final : public ITfEditSession {
public:
    CEditSession(ITfContext* pContext, const core::EmitOp& op);

    STDMETHODIMP         QueryInterface(REFIID riid, void** ppv) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // ITfEditSession: perform the edit with the granted cookie.
    STDMETHODIMP DoEditSession(TfEditCookie ec) override;

    // True if DoEditSession detected that the document text before the caret no
    // longer matched expectedDelete (e.g. caret moved by mouse click).
    bool ContextMismatchDetected() const { return m_contextMismatch; }

private:
    ~CEditSession();

    LONG          m_cRef;
    ITfContext*   m_pContext;
    core::EmitOp  m_op;
    bool          m_contextMismatch = false;
};
