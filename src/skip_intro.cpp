#include "skip_intro.h"
#include "game.h"
#include "patch.h"

#include <string_view>

namespace coi {
using namespace std::literals;

bool applySkipIntro(BYTE* image, int gamepad) {
    // A real Start press still goes through the game's device selection.
    // On idle input the keyboard path already selects player zero. For a
    // pad, keep the default pad prompts and supply its slot in the space
    // formerly used by the Start sound. Both jumps resume at profile open.
    char selectPad[] = "\xEB\x2D"                         // jmp 13C01D
                       "\xC7\x44\x24\x1C\x00\x00\x00\x00" // mov [esp+1C], slot
                       "\xEB\x23";                        // jmp 13C01D
    selectPad[6] = static_cast<char>(gamepad);
    const Edit edits[] = {
        // Start at the profile selection step (state 1) on either entry.
        {0x13BDB4, "\xC7\x46\x3C\x2A\x00\x00\x00"sv, "\xC7\x46\x3C\x01\x00\x00\x00"sv},
        {0x13BDC7, "\xC7\x46\x3C\x00\x00\x00\x00"sv, "\xC7\x46\x3C\x01\x00\x00\x00"sv},
        // Skip title art and button activation. Keep the profile spinner.
        {0x13BE5D, "\xB9\x01\x00\x00\x00"sv, "\xE9\x29\x01\x00\x00"sv}, // -> 13BF8B
        // Accept idle input and omit the Start sound. Still open the profile.
        {0x13BFCE, "\x75\x5F"sv, gamepad >= 0 ? "\x75\x20"sv : "\x90\x90"sv},
        {0x13BFEE, "\x8B\x8E\x44\x01\x00\x00\x8B\x96\x48\x01\x00\x00"sv,
            gamepad >= 0 ? std::string_view(selectPad, sizeof(selectPad) - 1) : "\xEB\x2D"sv},
        // Only after profile loading and Continue detection have finished,
        // take both save paths to state 6 (MenuBackground + menu controller).
        {0x13C9C5, "\x74\x34"sv, "\xEB\x34"sv},
        {0x13C9FB, "\xC7\x46\x3C\x1E\x00\x00\x00"sv, "\xC7\x46\x3C\x06\x00\x00\x00"sv},
    };

    return isSupportedGame(image) && patchCode(image, edits);
}
} // namespace coi
