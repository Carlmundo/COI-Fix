#pragma once

#include <windows.h>
#include <cstring>
#include <string_view>

namespace coi {
// The views borrow their bytes until patchCode returns. An empty replacement
// validates the original bytes without writing to that site.
struct Edit {
    DWORD rva;
    std::string_view original;
    std::string_view replacement;
};

template <size_t N>
bool patchCode(BYTE* image, const Edit (&edits)[N]) {
    // Validate all sites and get write access before changing any code.
    for (const auto& edit : edits) {
        if (!edit.original.empty() &&
            std::memcmp(image + edit.rva, edit.original.data(), edit.original.size()) != 0)
            return false;
    }

    DWORD previous[N];
    size_t count = 0;
    for (; count < N; ++count) {
        const auto& edit = edits[count];
        if (!edit.replacement.empty() && !VirtualProtect(image + edit.rva,
                edit.replacement.size(), PAGE_EXECUTE_READWRITE, &previous[count]))
            break;
    }
    bool success = count == N;
    if (success) {
        for (const auto& edit : edits) {
            if (!edit.replacement.empty())
                std::memcpy(image + edit.rva, edit.replacement.data(), edit.replacement.size());
        }
    }
    // Several edits can share a page. Undo the protection changes in reverse.
    while (count) {
        const auto& edit = edits[--count];
        if (edit.replacement.empty())
            continue;
        DWORD unused;
        if (!VirtualProtect(image + edit.rva, edit.replacement.size(), previous[count], &unused))
            success = false;
        if (!FlushInstructionCache(GetCurrentProcess(), image + edit.rva, edit.replacement.size()))
            success = false;
    }
    return success;
}
} // namespace coi
