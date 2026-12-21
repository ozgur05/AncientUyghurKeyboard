#include "TestFramework.hpp"
#include "tsf/Globals.h"

#include <bit>

// Load the actual DLL without registering an input method on the test machine.
TEST(Tsf_ClassFactoryAndServiceKeepDllLoaded)
{
    HMODULE dll = LoadLibraryW(L"AncientUyghurTsf.dll");
    CHECK(dll);
    if (!dll) return;

    using GetFactory = HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, void**);
    using CanUnload = HRESULT(STDAPICALLTYPE*)();
    auto getFactory = std::bit_cast<GetFactory>(GetProcAddress(dll, "DllGetClassObject"));
    auto canUnload = std::bit_cast<CanUnload>(GetProcAddress(dll, "DllCanUnloadNow"));
    CHECK(getFactory && canUnload);
    if (getFactory && canUnload) {
        CHECK_EQ(canUnload(), S_OK);
        IClassFactory* factory = nullptr;
        CHECK_EQ(
            getFactory(CLSID_AukTextService, IID_IClassFactory, reinterpret_cast<void**>(&factory)),
            S_OK);
        if (factory) {
            CHECK_EQ(canUnload(), S_FALSE);
            ITfTextInputProcessor* service = nullptr;
            CHECK_EQ(factory->CreateInstance(nullptr, IID_ITfTextInputProcessor,
                                             reinterpret_cast<void**>(&service)),
                     S_OK);
            factory->Release();
            if (service) {
                CHECK_EQ(canUnload(), S_FALSE);
                CHECK_EQ(service->Activate(nullptr, TF_CLIENTID_NULL), E_INVALIDARG);
                ITfKeyEventSink* sink = nullptr;
                CHECK_EQ(
                    service->QueryInterface(IID_ITfKeyEventSink, reinterpret_cast<void**>(&sink)),
                    S_OK);
                service->Release();
                if (sink) {
                    CHECK_EQ(canUnload(), S_FALSE);
                    sink->Release();
                }
            }
            CHECK_EQ(canUnload(), S_OK);
        }
    }
    CHECK(FreeLibrary(dll));
}
