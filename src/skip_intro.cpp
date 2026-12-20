#include "skip_intro.h"

#include <cstring>
#include <iterator>
#include <string_view>

namespace coi {
namespace {
using namespace std::literals;

struct Edit {
    DWORD rva;
    std::string_view original;
    std::string_view replacement;
};

// OpeningSequenceComponent::Update, Steam build 326337 (32-bit).
bool patchOpeningSequence(BYTE* image, int gamepad) {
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

    // Validate the entire change before writing. All sites are in .text
    // and contain no addresses that the Windows loader relocates.
    for (const auto& edit : edits) {
        if (std::memcmp(image + edit.rva, edit.original.data(), edit.original.size()) != 0)
            return false;
    }

    BYTE* start = image + edits[0].rva;
    const auto& last = edits[std::size(edits) - 1];
    const SIZE_T length = last.rva + last.original.size() - edits[0].rva;
    DWORD previous;
    if (!VirtualProtect(start, length, PAGE_EXECUTE_READWRITE, &previous))
        return false;
    for (const auto& edit : edits)
        std::memcpy(image + edit.rva, edit.replacement.data(), edit.replacement.size());
    DWORD unused;
    const BOOL restored = VirtualProtect(start, length, previous, &unused);
    return FlushInstructionCache(GetCurrentProcess(), start, length) && restored;
}
} // namespace

bool applySkipIntro(BYTE* image, int gamepad) {
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(image + dos->e_lfanew);
    if (nt->FileHeader.Machine != IMAGE_FILE_MACHINE_I386 ||
        nt->FileHeader.TimeDateStamp != 0x5246FA94 ||
        nt->OptionalHeader.SizeOfImage != 0x6E1000 ||
        nt->OptionalHeader.AddressOfEntryPoint != 0x28FC80)
        return false;
    return patchOpeningSequence(image, gamepad);
}
} // namespace coi
