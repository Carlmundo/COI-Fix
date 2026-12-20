#include "unlock_resolution.h"
#include "game.h"

#include <cstring>
#include <limits>

namespace coi {
bool applyUnlockResolution(BYTE* image) {
    if (!isSupportedGame(image))
        return false;

    // The D3D9 mode filter at RVAs 0x99B3E and 0x99B53 is the only reader
    // of these adjacent .rdata constants. The upper bound is a float
    // promoted to double. Keep the game's size and refresh checks intact.
    constexpr double originalMax = 1.78f;
    constexpr float originalMin = 1.33f;
    constexpr double unlockedMax = std::numeric_limits<double>::infinity();
    constexpr float unlockedMin = 0.0f;
    BYTE* upper = image + 0x2DEC98;
    BYTE* lower = upper + sizeof(originalMax);
    if (std::memcmp(upper, &originalMax, sizeof(originalMax)) != 0 ||
        std::memcmp(lower, &originalMin, sizeof(originalMin)) != 0)
        return false;

    constexpr SIZE_T length = sizeof(originalMax) + sizeof(originalMin);
    DWORD previous;
    if (!VirtualProtect(upper, length, PAGE_READWRITE, &previous))
        return false;
    std::memcpy(upper, &unlockedMax, sizeof(unlockedMax));
    std::memcpy(lower, &unlockedMin, sizeof(unlockedMin));
    DWORD unused;
    return VirtualProtect(upper, length, previous, &unused) != FALSE;
}
} // namespace coi
