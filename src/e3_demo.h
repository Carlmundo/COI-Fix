#pragma once

#include <windows.h>

namespace coi {
enum class E3Demo { Off, Castle, Toyland };

bool isE3Demo(const BYTE* image);
bool applyE3Demo(BYTE* image, const char* commandLine, E3Demo demo);
inline E3Demo e3DemoMode(const wchar_t* ini) {
    switch (GetPrivateProfileIntW(L"Fix", L"E3Demo", 0, ini)) {
    case 1: return E3Demo::Castle;
    case 2: return E3Demo::Toyland;
    default: return E3Demo::Off;
    }
}
}
