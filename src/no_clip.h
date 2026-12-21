#pragma once

#include <windows.h>

namespace coi {
bool applyNoClip(BYTE* image);
inline bool noClipEnabled(const wchar_t* ini) {
    return GetPrivateProfileIntW(L"Fix", L"NoClip", 0, ini) == 1;
}
}
