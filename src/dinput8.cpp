#include "e3_demo.h"
#include "no_clip.h"
#include "skip_intro.h"
#include "unlock_resolution.h"

#include <xinput.h>
#include <cwchar>

namespace {
using CreateInput = HRESULT (WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);

int firstGamepad() {
    // Use the same XInput library as COI, without loading another version.
    const HMODULE xinput = GetModuleHandleW(L"xinput1_3.dll");
    if (!xinput)
        return -1;
    const auto getState = reinterpret_cast<decltype(&XInputGetState)>(
        GetProcAddress(xinput, "XInputGetState"));
    if (getState) {
        XINPUT_STATE state{};
        for (int slot = 0; slot < XUSER_MAX_COUNT; ++slot) {
            if (getState(slot, &state) == ERROR_SUCCESS)
                return slot;
        }
    }
    return -1;
}

bool getConfigPath(wchar_t (&path)[MAX_PATH]) {
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!length || length >= MAX_PATH)
        return false;
    wchar_t* name = std::wcsrchr(path, L'\\');
    if (!name || _wcsicmp(name + 1, L"COI.exe") != 0)
        return false;
    return wcscpy_s(name + 1, MAX_PATH - (name + 1 - path), L"fix.ini") == 0;
}

CreateInput initialize() {
    // Use an absolute path so the loader cannot resolve the proxy itself.
    wchar_t path[MAX_PATH];
    const UINT length = GetSystemDirectoryW(path, MAX_PATH);
    if (!length || length + ARRAYSIZE(L"\\dinput8.dll") > MAX_PATH)
        return nullptr;
    wcscat_s(path, L"\\dinput8.dll");
    const HMODULE systemInput = LoadLibraryW(path);
    if (!systemInput)
        return nullptr;
    const auto create = reinterpret_cast<CreateInput>(
        GetProcAddress(systemInput, "DirectInput8Create"));
    if (create && getConfigPath(path)) {
        auto* image = reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr));
        // Keep the demo's own Start prompt, including on manual demo launches.
        if (coi::skipIntroEnabled(path) && !coi::isE3Demo(image) &&
            !coi::applySkipIntro(image, firstGamepad())) {
            OutputDebugStringW(L"COI-Fix: SkipIntro could not be applied to this executable.\n");
        }
        if (coi::noClipEnabled(path) && !coi::applyNoClip(image))
            OutputDebugStringW(L"COI-Fix: NoClip could not be applied to this executable.\n");
    }
    return create;
}
} // namespace

// COI parses launch options and enumerates display modes before its first
// DirectInput8Create call.
BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        wchar_t path[MAX_PATH];
        if (getConfigPath(path)) {
            auto* image = reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr));
            const auto demo = coi::e3DemoMode(path);
            if (demo != coi::E3Demo::Off && !coi::applyE3Demo(image, GetCommandLineA(), demo))
                OutputDebugStringW(L"COI-Fix: E3Demo could not be applied to this executable.\n");
            if (coi::unlockResolutionEnabled(path) && !coi::applyUnlockResolution(image))
                OutputDebugStringW(L"COI-Fix: UnlockResolution could not be applied to this executable.\n");
        }
    }
    return TRUE;
}

// The game imports just this function and calls it before opening the
// front end. Initialize once here, outside the DLL loader lock.
extern "C" HRESULT WINAPI DirectInput8Create(HINSTANCE instance, DWORD version,
                                            REFIID iid, LPVOID* out, LPUNKNOWN outer) {
    static const CreateInput create = initialize();
    return create ? create(instance, version, iid, out, outer) : E_FAIL;
}
