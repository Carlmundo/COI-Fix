// The tests exercise APIs inside assert(), including in Release builds.
#ifdef NDEBUG
#undef NDEBUG
#endif
#define DIRECTINPUT_VERSION 0x0800
#include "../src/skip_intro.h"
#include <dinput.h>

#include <cassert>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <vector>

static void testConfig() {
    wchar_t file[MAX_PATH];
    const DWORD n = GetFullPathNameW(L"build\\test.ini", MAX_PATH, file, nullptr);
    assert(n && n < MAX_PATH);
    for (const auto value : {L"1", L"0", L"invalid", L"2", static_cast<const wchar_t*>(nullptr)}) {
        assert(WritePrivateProfileStringW(L"Fix", L"SkipIntro", value, file));
        assert(coi::skipIntroEnabled(file) == (value && value[0] == L'1'));
    }
    std::puts("PASS fix.ini enabled, disabled, invalid and missing values");
}

static void testInput(const wchar_t* dllPath) {
    HMODULE proxy = LoadLibraryW(dllPath);
    assert(proxy);
    auto create = reinterpret_cast<decltype(&DirectInput8Create)>(
        GetProcAddress(proxy, "DirectInput8Create"));
    assert(create);
    for (int i = 0; i < 2; ++i) {
        IDirectInput8W* input = nullptr;
        const HRESULT hr = create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION,
            IID_IDirectInput8W, reinterpret_cast<void**>(&input), nullptr);
        assert(SUCCEEDED(hr) && input);
        input->Release();
    }
    FreeLibrary(proxy);
    std::puts("PASS system DirectInput forwarding");
}

static void testImage(HANDLE mapping, int gamepad) {
    // Map a private image for each run. No game code is executed.
    auto* image = static_cast<BYTE*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0));
    assert(image);
    constexpr DWORD start = 0x13B000;
    constexpr DWORD end = 0x13D000;
    std::vector<BYTE> expected(image + start, image + end);
    auto at = [&](DWORD rva) { return expected.data() + (rva - start); };
    *at(0x13BDB7) = *at(0x13BDCA) = 1;
    *at(0x13BE5D) = 0xE9;
    const LONG relative = 0x13BF8B - (0x13BE5D + 5);
    std::memcpy(at(0x13BE5E), &relative, sizeof(relative));
    *at(0x13BFCE) = gamepad >= 0 ? 0x75 : 0x90;
    *at(0x13BFCF) = gamepad >= 0 ? 0x13BFF0 - 0x13BFD0 : 0x90;
    *at(0x13BFEE) = 0xEB;
    *at(0x13BFEF) = 0x13C01D - 0x13BFF0;
    if (gamepad >= 0) {
        std::memcpy(at(0x13BFF0), "\xC7\x44\x24\x1C", 4);
        std::memcpy(at(0x13BFF4), &gamepad, sizeof(gamepad));
        *at(0x13BFF8) = 0xEB;
        *at(0x13BFF9) = 0x13C01D - 0x13BFFA;
    }
    *at(0x13C9C5) = 0xEB;
    *at(0x13C9FE) = 6;
    assert(coi::applySkipIntro(image, gamepad));
    assert(std::memcmp(image + start, expected.data(), expected.size()) == 0);
    MEMORY_BASIC_INFORMATION info{};
    assert(VirtualQuery(image + start, &info, sizeof(info)) && info.Protect == PAGE_EXECUTE_READ);
    assert(UnmapViewOfFile(image));
    if (gamepad >= 0)
        std::printf("PASS gamepad slot %d\n", gamepad);
    else
        std::puts("PASS keyboard path");
}

static void testConflict(HANDLE mapping) {
    auto* image = static_cast<BYTE*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0));
    assert(image);
    DWORD old;
    assert(VirtualProtect(image + 0x13C9FE, 1, PAGE_READWRITE, &old));
    image[0x13C9FE] = 0;
    const std::vector<BYTE> before(image + 0x13B000, image + 0x13D000);
    assert(!coi::applySkipIntro(image, -1));
    assert(std::memcmp(image + 0x13B000, before.data(), before.size()) == 0);
    assert(UnmapViewOfFile(image));
    std::puts("PASS conflict at last edit leaves all sites untouched");
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 2 || argc > 3 || !*argv[1]) {
        std::puts("Usage: test.exe \"path to COI.exe\" [\"path to dinput8.dll\"]");
        return 1;
    }
    testConfig();
    testInput(argc == 3 ? argv[2] : L".\\bin\\dinput8.dll");
    HANDLE file = CreateFileW(argv[1], GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        std::fwprintf(stderr, L"Cannot open %ls (Windows error %lu)\n", argv[1], GetLastError());
        return 1;
    }
    HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY | SEC_IMAGE, 0, 0, nullptr);
    assert(mapping);
    for (int slot = -1; slot < 4; ++slot)
        testImage(mapping, slot);
    testConflict(mapping);
    CloseHandle(mapping);
    CloseHandle(file);
}
