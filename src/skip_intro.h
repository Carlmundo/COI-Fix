#pragma once

#include <windows.h>

namespace coi {
// Pass the first available XInput slot, or -1 for keyboard.
bool applySkipIntro(BYTE* image, int gamepad);
inline bool skipIntroEnabled(const wchar_t* ini) {
    return GetPrivateProfileIntW(L"Fix", L"SkipIntro", 0, ini) == 1;
}
}
