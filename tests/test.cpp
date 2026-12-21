// The tests exercise APIs inside assert(), including in Release builds.
#ifdef NDEBUG
#undef NDEBUG
#endif
#define DIRECTINPUT_VERSION 0x0800
#include "../src/e3_demo.h"
#include "../src/game.h"
#include "../src/no_clip.h"
#include "../src/skip_intro.h"
#include "../src/unlock_resolution.h"
#include <dinput.h>

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <limits>
#include <vector>

using coi::E3Demo;

static void testConfig() {
    wchar_t file[MAX_PATH];
    const DWORD n = GetFullPathNameW(L"build\\test.ini", MAX_PATH, file, nullptr);
    assert(n && n < MAX_PATH);
    const wchar_t* values[] = {L"1", L"0", L"invalid", L"2", L"3", L"-1", nullptr};
    for (const auto value : values) {
        const bool enabled = value && value[0] == L'1';
        assert(WritePrivateProfileStringW(L"Fix", L"SkipIntro", value, file));
        assert(WritePrivateProfileStringW(L"Fix", L"UnlockResolution", L"0", file));
        assert(WritePrivateProfileStringW(L"Fix", L"E3Demo", L"0", file));
        assert(WritePrivateProfileStringW(L"Fix", L"NoClip", L"0", file));
        assert(coi::skipIntroEnabled(file) == enabled);
        assert(!coi::unlockResolutionEnabled(file));
        assert(coi::e3DemoMode(file) == E3Demo::Off);

        assert(WritePrivateProfileStringW(L"Fix", L"SkipIntro", L"0", file));
        assert(WritePrivateProfileStringW(L"Fix", L"UnlockResolution", value, file));
        assert(coi::unlockResolutionEnabled(file) == enabled);
        assert(!coi::skipIntroEnabled(file));
        assert(coi::e3DemoMode(file) == E3Demo::Off);

        assert(WritePrivateProfileStringW(L"Fix", L"UnlockResolution", L"0", file));
        assert(WritePrivateProfileStringW(L"Fix", L"E3Demo", value, file));
        const auto demo = enabled ? E3Demo::Castle :
            (value && value[0] == L'2' ? E3Demo::Toyland : E3Demo::Off);
        assert(coi::e3DemoMode(file) == demo);
        assert(!coi::noClipEnabled(file));
        assert(!coi::skipIntroEnabled(file));
        assert(!coi::unlockResolutionEnabled(file));

        assert(WritePrivateProfileStringW(L"Fix", L"NoClip", value, file));
        assert(coi::noClipEnabled(file) == enabled);
        assert(coi::e3DemoMode(file) == demo);
        assert(!coi::skipIntroEnabled(file));
        assert(!coi::unlockResolutionEnabled(file));
    }
    std::puts("PASS independent fix.ini options, disabled, invalid and missing values");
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

static void testPauseMenu(const BYTE* image) {
    // Exercise the copy call as the XML parser would, without a trailing NUL.
    DWORD relative;
    std::memcpy(&relative, image + 0x2913CB, sizeof(relative));
    using Copy = void* (__cdecl*)(char*, const void*, size_t);
    const auto copy = reinterpret_cast<Copy>(reinterpret_cast<DWORD>(image + 0x2913CF) + relative);
    constexpr char original[] =
        "<Entity Name=\"E3PauseMenuScene\">"
        "<Entity Name=\"1_PauseMenu_ResumeGame_E3_ignore\"></Entity>"
        "<Entity Name=\"6_PauseMenu_ExitToMainMenu_E3_ignore\">"
        "<Property Name=\"ScreenLayer\" Control=\"int\" Value=\"1\" />"
        "              <Property Name=\"PressedMsgString\" Control=\"HashString\" String=\"exittomainmenu\" />\r\n              "
        "<Property Name=\"ScreenLayer\" Control=\"int\" Value=\"1\" />"
        "</Entity></Entity>"
        "<Entity Name=\"Other_ignore\"><Property Name=\"ScreenLayer\" Control=\"int\" Value=\"1\" /></Entity>";
    constexpr char fixed[] =
        "<Entity Name=\"E3PauseMenuScene\">"
        "<Entity Name=\"1_PauseMenu_ResumeGame_E3\"       ></Entity>"
        "<Entity Name=\"2_PauseMenu_ExitToMainMenu_E3\"       >"
        "<Property Name=\"ScreenLayer\" Control=\"int\" Value=\"4\" />"
        "<Property Name=\"PressedMsgString\" Control=\"HashString\" String=\"loadscene=169804a4244b4ded9ebb6b5ab67b2876\" />  "
        "<Property Name=\"ScreenLayer\" Control=\"int\" Value=\"4\" />"
        "</Entity></Entity>"
        "<Entity Name=\"Other_ignore\"><Property Name=\"ScreenLayer\" Control=\"int\" Value=\"1\" /></Entity>";
    static_assert(sizeof(original) == sizeof(fixed));
    char output[sizeof(original)];
    constexpr auto size = sizeof(original) - 1;
    output[size] = '!';
    assert(copy(output, original, size) == output);
    assert(std::memcmp(output, fixed, size) == 0 && output[size] == '!');
    // An incomplete menu or the same button names under a different parent
    // must pass through the parser unchanged.
    const auto truncated = std::strstr(original, "</Entity></Entity>") - original;
    copy(output, original, truncated);
    assert(std::memcmp(output, original, truncated) == 0);
    char other[sizeof(original)];
    std::memcpy(other, original, sizeof(original));
    std::memcpy(std::strstr(other, "E3PauseMenuScene"), "PC", 2);
    copy(output, other, size);
    assert(std::memcmp(output, other, size) == 0);
    // A compacted XML document has no space for the longer scene command.
    // Reject the entire change, including button names and render layers.
    std::memcpy(other, original, sizeof(original));
    auto* action = std::strstr(other, "<Property Name=\"PressedMsgString\"");
    std::memmove(action - 14, action, sizeof(other) - (action - other));
    copy(output, other, size - 14);
    assert(std::memcmp(output, other, size - 14) == 0);
}

static void testE3Demo(HANDLE mapping, E3Demo demo, DWORD conflict = 0) {
    auto* image = static_cast<BYTE*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0));
    assert(image);
    constexpr char args[] = "\"C:\\Castle of Illusion\\COI.exe\" --render.framelimit=false --metagame.e3demo=false";
    constexpr DWORD start = 0x1000, end = 0x292000;

    if (conflict) {
        DWORD previous, unused;
        assert(VirtualProtect(image + conflict, 1, PAGE_READWRITE, &previous));
        image[conflict] ^= 1;
        assert(VirtualProtect(image + conflict, 1, previous, &unused));
    }
    std::vector<BYTE> expected(image + start, image + end);
    assert(!coi::isE3Demo(image));
    if (conflict || demo == E3Demo::Off) {
        assert(!coi::applyE3Demo(image, args, demo));
    } else {
        assert(coi::applyUnlockResolution(image));
        assert(coi::applyE3Demo(image, args, demo));
        const char* commandLine;
        std::memcpy(&commandLine, image + 0x1637, sizeof(commandLine));
        assert(!coi::applyE3Demo(image, "COI.exe", demo));
        assert(std::strcmp(commandLine,
            "\"C:\\Castle of Illusion\\COI.exe\" --metagame.e3demo=true"
            " --render.framelimit=false --metagame.e3demo=false") == 0);
        BYTE* call = expected.data() + (0x1636 - start);
        call[0] = 0xB8;
        std::memcpy(call + 1, &commandLine, sizeof(commandLine));
        call[5] = 0x90;
        // Check the actual scene strings selected by the E3 resolver, and
        // require the Castle mode to leave the original instructions intact.
        const DWORD base = coi::gameHeaders(image)->OptionalHeader.ImageBase;
        const bool toy = demo == E3Demo::Toyland;
        auto checkScene = [&](DWORD rva, const char* castle, const char* toyland) {
            assert(image[rva] == 0x68);
            DWORD address;
            std::memcpy(&address, image + rva + 1, sizeof(address));
            const DWORD offset = address - base;
            assert(offset <= coi::gameHeaders(image)->OptionalHeader.SizeOfImage - 33);
            assert(std::memcmp(image + offset, toy ? toyland : castle, 33) == 0);
            if (toy)
                std::memcpy(expected.data() + (rva + 1 - start), &address, sizeof(address));
        };
        checkScene(0x13AE05, "54ce9816d38742a438024627c286a523", "433ca1f191417464e9fbb5a2d69d1faf");
        checkScene(0x13AE0D, "9222819be8ce39e44ac561fcd82a3ff7", "2be8315e70dbdd54393d10a041d7b44b");
        checkScene(0x13AE2C, "fa14b15f69c74daf8d3ed7a90f7f6380", "9e651f1c0b34f5b4e8d015b7b75512fe");
        const DWORD resetAnim = base + 0x2DF9F4, pauseMenu = base + 0x2DFAD8;
        std::memcpy(expected.data() + (0xAA71C - start), &resetAnim, sizeof(resetAnim));
        std::memcpy(expected.data() + (0x133014 - start), &pauseMenu, sizeof(pauseMenu));
        std::memcpy(expected.data() + (0x133551 - start), &pauseMenu, sizeof(pauseMenu));
        std::memcpy(expected.data() + (0x2913CB - start), image + 0x2913CB, sizeof(DWORD));
        testPauseMenu(image);
        // The door countdown checks the per-transition Coming Soon flag.
        const BYTE doorCheck[] = {0x80, 0xBE, 0xAA, 0, 0, 0, 0};
        std::memcpy(expected.data() + (0x13B44A - start), doorCheck, sizeof(doorCheck));
        const BYTE patch[] = {
            0xC7, 0x41, 0x180 - 0x13C, 0xFF, 0xFF, 0xFF, 0xFF,
            0xC6, 0x46, 0x3C, 3
        };
        std::memcpy(expected.data() + (0x13C951 - start), patch, sizeof(patch));
        // State 3 dispatches directly to the update epilogue.
        assert(image[0x13D3E0 + 3] == 15);
        // The game will set its own flag only after parsing the command line.
        assert(!coi::isE3Demo(image));
        DWORD previous;
        assert(VirtualProtect(image + 0x64A058, 1, PAGE_READWRITE, &previous));
        image[0x64A058] = 1;
        assert(coi::isE3Demo(image));
    }
    assert(std::memcmp(image + start, expected.data(), expected.size()) == 0);
    MEMORY_BASIC_INFORMATION info{};
    assert(VirtualQuery(image + 0x1636, &info, sizeof(info)) && info.Protect == PAGE_EXECUTE_READ);
    assert(VirtualQuery(image + 0x13AE05, &info, sizeof(info)) && info.Protect == PAGE_EXECUTE_READ);
    assert(VirtualQuery(image + 0x13C951, &info, sizeof(info)) && info.Protect == PAGE_EXECUTE_READ);
    assert(VirtualQuery(image + 0x2913CA, &info, sizeof(info)) && info.Protect == PAGE_EXECUTE_READ);
    assert(UnmapViewOfFile(image));
    if (conflict)
        std::printf("PASS E3 demo conflict at 0x%lX leaves code untouched\n", conflict);
    else
        std::printf("PASS E3Demo=%d launch, scene routing, pause menu and code protection\n", static_cast<int>(demo));
}

// Exercise the replacement call with the same register/stack layout as
// PlayerComponent::Update, using two synthetic rigid bodies and a state stub.
static void __fastcall normalUpdate(BYTE* state, void*, float dt, BYTE* input) {
    assert(dt == 0.016f && input == state + 0x40);
    ++*state;
}

static void testFlight(BYTE* image) {
    using Dispatch = void (__fastcall*)(BYTE*, BYTE*, float, BYTE*);
    DWORD relative;
    std::memcpy(&relative, image + 0x11B266, sizeof(relative));
    const auto dispatch = reinterpret_cast<Dispatch>(reinterpret_cast<DWORD>(image + 0x11B26A) + relative);
    auto put = [](BYTE* base, size_t offset, auto value) {
        std::memcpy(base + offset, &value, sizeof(value));
    };
    BYTE player[0xC8]{}, vtable[0x74]{}, handle[12]{}, controller[0x40]{};
    BYTE physics[8]{}, wrappers[2][4]{}, bodies[2][0x150]{};
    BYTE manager[0x61]{}, samples[0x20]{}, packet[0x164]{}, renderer[0x374]{};
    DWORD old;
    assert(VirtualProtect(image + 0x362000, 4096, PAGE_READWRITE, &old));
    put(image, 0x362694, manager);
    put(image, 0x3625BC, renderer);
    put(renderer, 0x368, 1.0f);
    put(manager, 0x5C, samples);
    put(samples, 0x18, packet);
    put(samples, 0x1C, packet + sizeof(packet));
    put(vtable, 0x70, &normalUpdate);
    put(player, 0xC4, handle);
    put(handle, 8, controller);
    put(controller, 0x3C, physics);
    for (int i = 0; i < 2; ++i) {
        put(physics, 4 * i, wrappers[i]);
        put(wrappers[i], 0, bodies[i]);
    }
    bodies[0][0xD8] = 8;
    bodies[1][0xD8] = 4; // already ignores contacts
    auto tick = [&](bool f3, float x = 0, float y = 0, bool jump = false) {
        packet[0x54 + VK_F3] = f3 ? 0x80 : 0;
        put(player, 0x50, x);
        put(player, 0x54, y);
        player[0x59] = jump;
        const BYTE calls = player[0];
        dispatch(player, vtable, 0.016f, player + 0x40);
        return player[0] != calls;
    };
    auto checkSpeed = [&](float x, float y, float z) {
        for (const auto& body : bodies) {
            float v[4];
            std::memcpy(v, body + 0x140, sizeof(v));
            assert(std::abs(v[0] - x) < 0.001f && std::abs(v[1] - y) < 0.001f &&
                   std::abs(v[2] - z) < 0.001f && v[3] == 0);
        }
    };
    assert(tick(false, 1)); // starts in normal movement
    assert(bodies[0][0xD8] == 8);
    assert(!tick(true, 1));
    assert(bodies[0][0xD8] == 12 && bodies[1][0xD8] == 4);
    checkSpeed(6, 0, 0);
    assert(!tick(true, 1, -1)); // held F3 never repeats
    checkSpeed(4.24264f, -4.24264f, 0);
    assert(!tick(false, 0, 1, true));
    checkSpeed(0, 0, 6);
    put(renderer, 0x368, 0.0f);
    put(renderer, 0x370, -1.0f);
    assert(!tick(false, 0, -1, true));
    checkSpeed(-6, 0, 0);
    assert(!tick(false, 0.1f));
    checkSpeed(0, 0, 0);
    assert(!tick(false, 0, 1));
    checkSpeed(0, 6, 0);
    bodies[0][0xD8] |= 16;
    assert(tick(true) && tick(true));
    checkSpeed(0, 0, 0);
    assert(bodies[0][0xD8] == 24 && bodies[1][0xD8] == 4);
    assert(tick(false) && !tick(true));
    player[0xAC] = 15; // cutscene takes back control
    assert(tick(false) && tick(true));
    assert(bodies[0][0xD8] == 24);
    player[0xAC] = 0;
    assert(tick(true) && tick(false));
    assert(!tick(true, 1));
    BYTE replacement[0x150]{};
    put(replacement, 0x140, 2.0f);
    put(wrappers[1], 0, replacement);
    assert(tick(false)); // controller rebuilt, leave the new body alone
    float speed;
    std::memcpy(&speed, replacement + 0x140, sizeof(speed));
    assert(speed == 2.0f && replacement[0xD8] == 0 && bodies[0][0xD8] == 24);
    put(physics, 4, 0u);
    put(bodies[0], 0x140, 2.0f);
    assert(tick(true)); // no partial changes on a missing body
    std::memcpy(&speed, bodies[0] + 0x140, sizeof(speed));
    assert(speed == 2.0f && bodies[0][0xD8] == 24);
}

static void testNoClip(HANDLE mapping, DWORD conflict = 0) {
    auto* image = static_cast<BYTE*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0));
    assert(image);
    constexpr DWORD page = 0x11B000;
    if (conflict) {
        DWORD old, unused;
        assert(VirtualProtect(image + conflict, 1, PAGE_READWRITE, &old));
        image[conflict] ^= 1;
        assert(VirtualProtect(image + conflict, 1, old, &unused));
    }
    std::vector<BYTE> expected(image + page, image + page + 4096);
    if (conflict) {
        assert(!coi::applyNoClip(image));
    } else {
        assert(coi::applyE3Demo(image, "COI.exe", E3Demo::Toyland));
        assert(coi::applyNoClip(image));
        assert(!coi::applyNoClip(image));
        expected[0x265] = 0xE8;
        std::memcpy(expected.data() + 0x266, image + 0x11B266, 4);
        testFlight(image);
    }
    assert(std::memcmp(image + page, expected.data(), expected.size()) == 0);
    MEMORY_BASIC_INFORMATION info{};
    assert(VirtualQuery(image + page, &info, sizeof(info)) && info.Protect == PAGE_EXECUTE_READ);
    assert(UnmapViewOfFile(image));
    if (conflict)
        std::printf("PASS NoClip conflict at 0x%lX leaves code untouched\n", conflict);
    else
        std::puts("PASS NoClip F3 toggle, camera-relative flight, collision restoration and E3 compatibility");
}

static void testResolution(HANDLE mapping) {
    auto* image = static_cast<BYTE*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0));
    assert(image);
    BYTE* page = image + 0x2DE000;
    std::vector<BYTE> expected(page, page + 0x1000);
    const double upper = std::numeric_limits<double>::infinity();
    const float lower = 0.0f;
    std::memcpy(expected.data() + 0xC98, &upper, sizeof(upper));
    std::memcpy(expected.data() + 0xCA0, &lower, sizeof(lower));

    assert(coi::applyUnlockResolution(image));
    assert(coi::applySkipIntro(image, -1));
    assert(std::memcmp(page, expected.data(), expected.size()) == 0);
    MEMORY_BASIC_INFORMATION info{};
    assert(VirtualQuery(page, &info, sizeof(info)) && info.Protect == PAGE_READONLY);
    assert(UnmapViewOfFile(image));
    std::puts("PASS aspect limits, read-only protection and SkipIntro compatibility");
}

static void testResolutionConflict(HANDLE mapping, DWORD rva) {
    auto* image = static_cast<BYTE*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0));
    assert(image);
    DWORD old;
    assert(VirtualProtect(image + rva, 1, PAGE_READWRITE, &old));
    image[rva] ^= 1;
    const std::vector<BYTE> before(image + 0x2DE000, image + 0x2DF000);
    assert(!coi::applyUnlockResolution(image));
    assert(std::memcmp(image + 0x2DE000, before.data(), before.size()) == 0);
    assert(UnmapViewOfFile(image));
    std::printf("PASS conflict at 0x%lX leaves both aspect limits untouched\n", rva);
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
    testE3Demo(mapping, E3Demo::Off);
    testE3Demo(mapping, E3Demo::Castle);
    testE3Demo(mapping, E3Demo::Toyland);
    testE3Demo(mapping, E3Demo::Castle, 0xAA71C);    // demo input handler
    testE3Demo(mapping, E3Demo::Toyland, 0x133014); // pause input
    testE3Demo(mapping, E3Demo::Castle, 0x133551);  // pause Back action
    testE3Demo(mapping, E3Demo::Toyland, 0x2913CB); // XML copy call
    testE3Demo(mapping, E3Demo::Toyland, 0x13AE05); // Act 1 push opcode
    testE3Demo(mapping, E3Demo::Toyland, 0x13AE0E); // Act 2 comparison
    testE3Demo(mapping, E3Demo::Toyland, 0x13AE30); // boss address
    testE3Demo(mapping, E3Demo::Castle, 0x1638);   // GetCommandLineA import address
    testE3Demo(mapping, E3Demo::Castle, 0x163E);   // parser call
    testE3Demo(mapping, E3Demo::Castle, 0x13B44C); // relocated E3 flag
    testE3Demo(mapping, E3Demo::Castle, 0x13B451); // branch around the door countdown
    testE3Demo(mapping, E3Demo::Castle, 0x13B455); // timer field displacement
    testE3Demo(mapping, E3Demo::Castle, 0x13C94D); // ECX base displacement
    testE3Demo(mapping, E3Demo::Toyland, 0x13C95B); // last byte of the replaced store
    testResolution(mapping);
    testResolutionConflict(mapping, 0x2DEC98);
    testResolutionConflict(mapping, 0x2DECA0);
    testNoClip(mapping, 0x11B0DD);
    testNoClip(mapping, 0x11B25E);
    testNoClip(mapping, 0x11B269);
    testNoClip(mapping);
    CloseHandle(mapping);
    CloseHandle(file);
}
