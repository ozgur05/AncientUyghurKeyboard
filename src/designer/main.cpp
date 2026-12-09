// main.cpp — entry point for the Ancient Uyghur Layout Designer (GUI editor).
#include <windows.h>
#include <shellapi.h>
#include <string>
#include "DesignerWindow.h"

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR, int nCmdShow)
{
    std::wstring initialFile;
    int argc = 0;
    if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        if (argc >= 2 && argv[1] && argv[1][0] != L'\0')
            initialFile = argv[1];
        LocalFree(argv);
    }

    DesignerWindow app;
    return app.Run(hInstance, nCmdShow, initialFile);
}
