// Dll.cpp — COM in-proc server entry points for the TSF text service.
#include "Globals.h"
#include "ClassFactory.h"
#include "Register.h"

#include <objbase.h>
#include <new>

HINSTANCE g_hInst  = nullptr;
LONG      g_cRefDll = 0;
LONG      g_cLocks  = 0;

BOOL WINAPI DllMain(HINSTANCE hInst, DWORD reason, LPVOID)
{
    switch (reason) {
        case DLL_PROCESS_ATTACH:
            g_hInst = hInst;
            // The statically linked CRT needs thread attach/detach notifications.
            break;
        default:
            break;
    }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppv)
{
    if (!ppv) return E_INVALIDARG;
    *ppv = nullptr;
    if (!IsEqualCLSID(rclsid, CLSID_AukTextService))
        return CLASS_E_CLASSNOTAVAILABLE;

    CClassFactory* factory = new (std::nothrow) CClassFactory();
    if (!factory) return E_OUTOFMEMORY;
    HRESULT hr = factory->QueryInterface(riid, ppv);
    factory->Release();
    return hr;
}

STDAPI DllCanUnloadNow()
{
    return (InterlockedCompareExchange(&g_cRefDll, 0, 0) == 0 &&
            InterlockedCompareExchange(&g_cLocks, 0, 0) == 0) ? S_OK : S_FALSE;
}

STDAPI DllUnregisterServer()
{
    const HRESULT hrCo = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    UnregisterCategories();
    UnregisterProfiles();
    UnregisterServer();
    if (SUCCEEDED(hrCo))
        CoUninitialize();
    return S_OK;
}

STDAPI DllRegisterServer()
{
    const HRESULT hrCo = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    HRESULT hr = RegisterServer();
    if (SUCCEEDED(hr)) hr = RegisterProfiles();
    if (SUCCEEDED(hr)) hr = RegisterCategories();
    if (FAILED(hr)) {
        UnregisterCategories();
        UnregisterProfiles();
        UnregisterServer();
    }
    if (SUCCEEDED(hrCo))
        CoUninitialize();
    return hr;
}
