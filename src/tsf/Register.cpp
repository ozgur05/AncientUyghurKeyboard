#include "Register.h"
#include "Globals.h"
#include "../win/WinPaths.h"

#include <objbase.h>
#include <cstring>
#include <cstdio>
#include <cwchar>

namespace {

// TSF capability category GUIDs (defined explicitly so both
// MSVC Windows SDK and older MinGW headers compile without link errors):
//   GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT {13A016DF-560B-46CD-947A-4C3AF1E0E35D}
//   GUID_TFCAT_TIPCAP_SYSTRAYSUPPORT   {25504FB4-7BAB-4BC1-9C69-CF81890F0EF5}
static const GUID kCatSecureMode = {
    0x49d2f9ce, 0x1f5e, 0x11d7, { 0xa6, 0xd3, 0x00, 0x06, 0x5b, 0x84, 0x43, 0x5c }
};
static const GUID kCatUiElementEnabled = {
    0x49d2f9cf, 0x1f5e, 0x11d7, { 0xa6, 0xd3, 0x00, 0x06, 0x5b, 0x84, 0x43, 0x5c }
};
static const GUID kCatImmersiveSupport = {
    0x13a016df, 0x560b, 0x46cd, { 0x94, 0x7a, 0x4c, 0x3a, 0xf1, 0xe0, 0xe3, 0x5d }
};
static const GUID kCatSystraySupport = {
    0x25504fb4, 0x7bab, 0x4bc1, { 0x9c, 0x69, 0xcf, 0x81, 0x89, 0x0f, 0x0e, 0xf5 }
};

static const GUID* const kTipCategories[] = {
    &GUID_TFCAT_TIP_KEYBOARD,
    &kCatSecureMode,
    &kCatUiElementEnabled,
    &kCatImmersiveSupport,
    &kCatSystraySupport,
};

// Format a GUID as "{XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX}".
void GuidToString(REFGUID g, wchar_t* buf, size_t cch)
{
    StringFromGUID2(g, buf, static_cast<int>(cch));
}

bool SetRegValue(HKEY root, const wchar_t* subkey, const wchar_t* name, const wchar_t* value)
{
    HKEY key = nullptr;
    if (RegCreateKeyExW(root, subkey, 0, nullptr, REG_OPTION_NON_VOLATILE,
                        KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS)
        return false;
    LONG r = RegSetValueExW(key, name, 0, REG_SZ,
                            reinterpret_cast<const BYTE*>(value),
                            static_cast<DWORD>((wcslen(value) + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return r == ERROR_SUCCESS;
}

} // namespace

HRESULT RegisterServer()
{
    wchar_t clsid[64];
    GuidToString(CLSID_AukTextService, clsid, 64);

    const std::wstring dllPath = win::ModulePath(g_hInst);
    if (dllPath.empty())
        return E_FAIL;

    wchar_t clsidKey[128];
    swprintf_s(clsidKey, L"CLSID\\%s", clsid);
    if (!SetRegValue(HKEY_CLASSES_ROOT, clsidKey, nullptr, kTextServiceDesc))
        return E_FAIL;

    wchar_t inprocKey[160];
    swprintf_s(inprocKey, L"CLSID\\%s\\InprocServer32", clsid);
    if (!SetRegValue(HKEY_CLASSES_ROOT, inprocKey, nullptr, dllPath.c_str())) return E_FAIL;
    if (!SetRegValue(HKEY_CLASSES_ROOT, inprocKey, L"ThreadingModel", L"Apartment")) return E_FAIL;
    return S_OK;
}

void UnregisterServer()
{
    wchar_t clsid[64];
    GuidToString(CLSID_AukTextService, clsid, 64);
    wchar_t clsidKey[128];
    swprintf_s(clsidKey, L"CLSID\\%s", clsid);
    RegDeleteTreeW(HKEY_CLASSES_ROOT, clsidKey);
}

HRESULT RegisterProfiles()
{
    ITfInputProcessorProfiles* profiles = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr,
        CLSCTX_INPROC_SERVER, IID_ITfInputProcessorProfiles,
        reinterpret_cast<void**>(&profiles));
    if (FAILED(hr) || !profiles) return hr;

    const std::wstring dllPath = win::ModulePath(g_hInst);
    hr = profiles->Register(CLSID_AukTextService);
    if (SUCCEEDED(hr)) {
        hr = profiles->AddLanguageProfile(
            CLSID_AukTextService, kProfileLangId, GUID_AukProfile,
            kTextServiceDesc, static_cast<ULONG>(wcslen(kTextServiceDesc)),
            dllPath.empty() ? nullptr : dllPath.c_str(),
            static_cast<ULONG>(dllPath.size()),
            0); // icon index 0 = embedded IDI_APPICON in AncientUyghurTsf.dll
    }
    profiles->Release();
    return hr;
}

void UnregisterProfiles()
{
    ITfInputProcessorProfiles* profiles = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr,
            CLSCTX_INPROC_SERVER, IID_ITfInputProcessorProfiles,
            reinterpret_cast<void**>(&profiles))) && profiles) {
        profiles->Unregister(CLSID_AukTextService);
        profiles->Release();
    }
}

HRESULT RegisterCategories()
{
    ITfCategoryMgr* cat = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER,
        IID_ITfCategoryMgr, reinterpret_cast<void**>(&cat));
    if (FAILED(hr) || !cat) return hr;

    for (const GUID* gid : kTipCategories) {
        hr = cat->RegisterCategory(CLSID_AukTextService, *gid, CLSID_AukTextService);
        if (FAILED(hr))
            break;
    }
    cat->Release();
    return hr;
}

void UnregisterCategories()
{
    ITfCategoryMgr* cat = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER,
            IID_ITfCategoryMgr, reinterpret_cast<void**>(&cat))) && cat) {
        for (const GUID* gid : kTipCategories)
            cat->UnregisterCategory(CLSID_AukTextService, *gid, CLSID_AukTextService);
        cat->Release();
    }
}
