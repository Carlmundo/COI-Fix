#pragma once

#include <windows.h>

namespace coi {
// All fixes use RVAs from the 32-bit Steam build 326337.
inline const IMAGE_NT_HEADERS32* gameHeaders(const BYTE* image) {
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
    return reinterpret_cast<const IMAGE_NT_HEADERS32*>(image + dos->e_lfanew);
}

inline bool isSupportedGame(const BYTE* image) {
    const auto* nt = gameHeaders(image);
    return nt->FileHeader.Machine == IMAGE_FILE_MACHINE_I386 &&
           nt->FileHeader.TimeDateStamp == 0x5246FA94 &&
           nt->OptionalHeader.SizeOfImage == 0x6E1000 &&
           nt->OptionalHeader.AddressOfEntryPoint == 0x28FC80;
}
}
