#pragma once

#include <windows.h>
#include <string>

namespace win {

// Both the Designer and migration stage a sibling file before replacing the
// original. Never publish it when the promised backup cannot be made.
inline bool PublishLayout(const std::wstring& staged, const std::wstring& destination)
{
    DWORD flags = MOVEFILE_WRITE_THROUGH;
    if (GetFileAttributesW(destination.c_str()) != INVALID_FILE_ATTRIBUTES) {
        if (!CopyFileW(destination.c_str(), (destination + L".bak").c_str(), FALSE)) return false;
        flags |= MOVEFILE_REPLACE_EXISTING;
    } else if (GetLastError() != ERROR_FILE_NOT_FOUND) {
        return false;
    }
    return MoveFileExW(staged.c_str(), destination.c_str(), flags) != FALSE;
}

inline std::wstring LayoutTempPath(const std::wstring& path)
{
    return path + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
}

} // namespace win
