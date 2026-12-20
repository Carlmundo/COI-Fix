#pragma once

#include <windows.h>

namespace coi {
bool applyUnlockResolution(BYTE* image);
inline bool unlockResolutionEnabled(const wchar_t* ini) {
    return GetPrivateProfileIntW(L"Fix", L"UnlockResolution", 0, ini) == 1;
}
}
