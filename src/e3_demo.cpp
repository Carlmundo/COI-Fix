#include "e3_demo.h"
#include "game.h"
#include "patch.h"

#include <cstring>
#include <string_view>

namespace coi {
namespace {
using namespace std::literals;

// Replace a push of a relocated string pointer. The byte arrays must outlive
// the views used to validate and apply the edits.
struct RedirectString {
    char original[5] = {0x68};
    char replacement[5] = {0x68};

    RedirectString(DWORD from, DWORD to) {
        std::memcpy(original + 1, &from, sizeof(from));
        std::memcpy(replacement + 1, &to, sizeof(to));
    }

    Edit at(DWORD rva) const {
        return {rva, {original, sizeof(original)}, {replacement, sizeof(replacement)}};
    }
};

// The demo's two buttons have the editor suffix "_ignore", which excludes
// them from automatic layout and navigation. Edit only the parser's private
// XML copy. Keep the buffer size fixed, using the existing XML whitespace.
void* __cdecl copyDemoXml(char* dest, const void* source, size_t size) {
    std::memcpy(dest, source, size);
    const std::string_view xml(dest, size);
    constexpr auto menu = "<Entity Name=\"E3PauseMenuScene\""sv;
    constexpr auto resume = "<Entity Name=\"1_PauseMenu_ResumeGame_E3_ignore\""sv;
    constexpr auto exit = "<Entity Name=\"6_PauseMenu_ExitToMainMenu_E3_ignore\""sv;
    constexpr auto close = "</Entity>"sv;
    const auto root = xml.find(menu);
    if (root == xml.npos)
        return dest;
    const auto first = xml.find("<Entity "sv, root + menu.size());
    const auto firstEnd = xml.find(close, root);
    if (first >= firstEnd || xml.substr(first, resume.size()) != resume)
        return dest;
    const auto last = xml.find("<Entity "sv, first + resume.size());
    if (firstEnd >= last || last == xml.npos || xml.substr(last, exit.size()) != exit)
        return dest;
    const auto end = xml.find(close, firstEnd + close.size());
    if (end <= last || end == xml.npos ||
        xml.find(close, end + close.size()) >= xml.find("<Entity "sv, last + exit.size()))
        return dest;

    const auto button = xml.substr(last, end - last);
    // The retail exit dialog expects the retail pause menu. Use the same
    // title scene as the original demo's Back handler instead.
    constexpr auto action = "<Property Name=\"PressedMsgString\" Control=\"HashString\" String=\"exittomainmenu\" />"sv;
    constexpr auto toTitle = "<Property Name=\"PressedMsgString\" Control=\"HashString\" "
                             "String=\"loadscene=169804a4244b4ded9ebb6b5ab67b2876\" />"sv;
    const auto actionPos = button.find(action);
    if (actionPos == button.npos)
        return dest;
    const auto begin = button.find_last_not_of(" \r\n\t", actionPos - 1) + 1;
    const auto limit = button.find_first_not_of(" \r\n\t", actionPos + action.size());
    if (limit == button.npos || limit - begin < toTitle.size())
        return dest;

    constexpr auto fixedResume = "<Entity Name=\"1_PauseMenu_ResumeGame_E3\"       "sv;
    constexpr auto fixedExit = "<Entity Name=\"2_PauseMenu_ExitToMainMenu_E3\"       "sv;
    static_assert(fixedResume.size() == resume.size() && fixedExit.size() == exit.size());
    std::memcpy(dest + first, fixedResume.data(), fixedResume.size());
    std::memcpy(dest + last, fixedExit.data(), fixedExit.size());
    std::memcpy(dest + last + begin, toTitle.data(), toTitle.size());
    std::memset(dest + last + begin + toTitle.size(), ' ', limit - begin - toTitle.size());
    // Both the button and its label must be above the pause background.
    constexpr auto layer = "Name=\"ScreenLayer\" Control=\"int\" Value=\"1\""sv;
    for (auto pos = button.find(layer); pos != button.npos; pos = button.find(layer, pos + layer.size()))
        dest[last + pos + layer.size() - 2] = '4';
    return dest;
}
} // namespace

bool isE3Demo(const BYTE* image) {
    // MetaGameManager has parsed --metagame.e3demo before DirectInput8Create.
    return isSupportedGame(image) && image[0x64A058] != 0;
}

bool applyE3Demo(BYTE* image, const char* commandLine, E3Demo demo) {
    if ((demo != E3Demo::Castle && demo != E3Demo::Toyland) || !isSupportedGame(image) || !commandLine)
        return false;

    // COI uses the first value for each option. Insert ours immediately after
    // the (possibly quoted) executable name, keeping all other arguments intact.
    constexpr auto option = " --metagame.e3demo=true"sv;
    static char demoCommandLine[32768 + option.size()];
    const std::string_view args(commandLine);
    if (args.size() >= sizeof(demoCommandLine) - option.size())
        return false;
    size_t split = 0;
    bool quoted = false;
    for (; split < args.size(); ++split) {
        if (args[split] == '"')
            quoted = !quoted;
        else if (!quoted && (args[split] == ' ' || args[split] == '\t'))
            break;
    }

    // WinMain calls [GetCommandLineA] then passes EAX to the parser. Account
    // for the loader's relocation of the import address in the original call.
    const DWORD base = gameHeaders(image)->OptionalHeader.ImageBase;
    const DWORD commandLineImport = base + 0x2D512C;
    char original[] = "\xFF\x15\x00\x00\x00\x00";
    std::memcpy(original + 2, &commandLineImport, sizeof(commandLineImport));
    const auto address = reinterpret_cast<DWORD>(demoCommandLine);
    char replacement[] = "\xB8\x00\x00\x00\x00\x90"; // mov eax,buffer; nop
    std::memcpy(replacement + 1, &address, sizeof(address));

    // NextLevelComponent::Update tests the global E3 flag before counting
    // down [esi+54], but still waits for zero after the door fades to black.
    // Only the demo's "Coming Soon" transition uses a separate timer.
    const DWORD demoFlag = base + 0x64A058;
    char timerCheck[] = "\x80\x3D\x00\x00\x00\x00\x00\x75\x3B\xD9\x46\x54";
    std::memcpy(timerCheck + 2, &demoFlag, sizeof(demoFlag));

    // Both demos use the first hub door. Act 1 requests its own Act 2 on
    // completion, which the E3 resolver matches and redirects to the boss.
    // Both bosses already have native E3 timers and Coming Soon triggers.
    const bool toyland = demo == E3Demo::Toyland;
    const RedirectString act1(base + 0x2F4E5C, base + 0x2DFE68);
    const RedirectString act2(base + 0x2F4E80, base + 0x2DFE8C);
    const RedirectString boss(base + 0x2F4EA4, base + 0x2DFEB0);

    const RedirectString pauseName(base + 0x2DF958, base + 0x2DFAD8);
    const RedirectString pauseInput(base + 0x2DFA50, base + 0x2DF9F4);
    char copyXml[] = "\xE8\x00\x00\x00\x00";
    const DWORD relative = reinterpret_cast<DWORD>(&copyDemoXml) - reinterpret_cast<DWORD>(image + 0x2913CF);
    std::memcpy(copyXml + 1, &relative, sizeof(relative));
    const Edit edits[] = {
        {0x1636, {original, 6}, {replacement, 6}},
        {0x163C, "\x50\xE8\x2E\xD6\x00\x00"sv, {}}, // push eax; call parser
        // Use regular pause navigation instead of the E3 handler that
        // unconditionally resumes on Confirm. Recognize the demo menu on Back.
        pauseInput.at(0xAA71B),
        pauseName.at(0x133013),
        pauseName.at(0x133550),
        {0x2913CA, "\xE8\x75\xE3\xFF\xFF"sv, {copyXml, 5}}, // XMLDocument::Parse copy
        toyland ? act1.at(0x13AE05) : Edit{},
        toyland ? act2.at(0x13AE0D) : Edit{},
        toyland ? boss.at(0x13AE2C) : Edit{},
        // Skip the countdown only for the component's Coming Soon flag.
        {0x13B44A, {timerCheck, sizeof(timerCheck) - 1},
                   "\x80\xBE\xAA\x00\x00\x00\x00"sv}, // cmp byte ptr [esi+AA],0
        // Opening state 41 queues the castle every frame, restarting the
        // loader's three-frame countdown. Switch to idle after the first request.
        // ECX already points at ESP+13C, so the exception cleanup store can use
        // [ECX+44] instead of [ESP+180], leaving four bytes for the state change.
        {0x13C94A, "\x8D\x8C\x24\x3C\x01\x00\x00"sv, {}}, // lea ecx,[esp+13C]
        {0x13C951, "\xC7\x84\x24\x80\x01\x00\x00\xFF\xFF\xFF\xFF"sv,
                   "\xC7\x41\x44\xFF\xFF\xFF\xFF" // mov dword ptr [ecx+44],-1
                   "\xC6\x46\x3C\x03"sv},         // mov byte ptr [esi+3C],3
    };
    if (!patchCode(image, edits))
        return false;

    // Still in process attach, before WinMain. Only the game's parser sees
    // this buffer. The process command line and Steam settings are unchanged.
    std::memcpy(demoCommandLine, commandLine, split);
    std::memcpy(demoCommandLine + split, option.data(), option.size());
    std::memcpy(demoCommandLine + split + option.size(), commandLine + split,
                args.size() - split + 1);
    return true;
}
} // namespace coi
