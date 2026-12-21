#include "no_clip.h"
#include "game.h"
#include "patch.h"

#include <cmath>
#include <cstring>
#include <string_view>

namespace coi {
namespace {
using namespace std::literals;

template<class T>
T& field(BYTE* object, size_t offset) {
    return *reinterpret_cast<T*>(object + offset);
}

BYTE* game;

bool togglePressed() {
    // Use COI's most recent DirectInput sample, including its focus handling.
    static bool f3Down;
    auto* input = field<BYTE*>(game, 0x362694);
    auto* samples = input ? field<BYTE*>(input, 0x5C) : nullptr;
    if (!samples)
        return false;
    auto* end = field<BYTE*>(samples, 0x1C);
    if (end == field<BYTE*>(samples, 0x18))
        return false;
    const BYTE* keyboard = end - 0x164 + 0x54;
    const bool down = (keyboard[VK_F3] & 0x80) != 0;
    const bool pressed = down && !f3Down;
    f3Down = down;
    return pressed && !input[0x60];
}

struct Velocity {
    float x, y, z, w;
};

Velocity flightVelocity(BYTE* input) {
    const float x = field<float>(input, 0x10);
    const float y = field<float>(input, 0x14);
    const bool depth = input[0x19] != 0; // Jump held
    const float length = std::sqrt(x * x + y * y);
    if (length < 0.3f)
        return {};

    // Project camera right onto the ground plane, as for COI's 3D controls.
    // Up normally changes height. With Jump it moves into the screen.
    auto* renderer = field<BYTE*>(game, 0x3625BC);
    if (!renderer)
        return {};
    float rx = field<float>(renderer, 0x368);
    float rz = field<float>(renderer, 0x370);
    const float horizontal = std::sqrt(rx * rx + rz * rz);
    if (horizontal < 0.001f)
        return {};
    rx /= horizontal;
    rz /= horizontal;
    const float speed = 6.0f / (length > 1.0f ? length : 1.0f);
    const float forward = depth ? y : 0.0f;
    return {speed * (x * rx - forward * rz), depth ? 0.0f : speed * y,
            speed * (x * rz + forward * rx), 0.0f};
}

struct Flight {
    BYTE* bodies[2];
    bool changed[2];
};

bool updateFlight(BYTE* player, BYTE* input) {
    static Flight flight{};
    const bool active = flight.bodies[0] != nullptr;
    const bool pressed = togglePressed();
    if (!active && !pressed)
        return false;

    // Death, respawn, level start, cutscenes and hit reactions own movement.
    const bool playable = field<DWORD>(player, 0xAC) < 12 && !game[0x65D8D1];
    bool fly = playable && (active != pressed);
    auto* handle = field<BYTE*>(player, 0xC4);
    auto* controller = handle ? field<BYTE*>(handle, 8) : nullptr;
    auto* physics = controller ? field<BYTE*>(controller, 0x3C) : nullptr;
    BYTE* bodies[2]{};
    for (int i = 0; i < 2; ++i) {
        auto* wrapper = physics ? field<BYTE*>(physics, i * sizeof(BYTE*)) : nullptr;
        bodies[i] = wrapper ? field<BYTE*>(wrapper, 0) : nullptr;
        if (!bodies[i] || (active && bodies[i] != flight.bodies[i]))
            fly = false;
    }

    // Both rigid bodies have zero native gravity. The state tick normally
    // supplies fall speed and steering. Leave other collision flags intact.
    constexpr DWORD noContactResponse = 4;
    const Velocity velocity = fly ? flightVelocity(input) : Velocity{};
    for (int i = 0; i < 2; ++i) {
        auto* body = bodies[i];
        if (fly) {
            flight.bodies[i] = body;
            auto& flags = field<DWORD>(body, 0xD8);
            if (!(flags & noContactResponse)) {
                flags |= noContactResponse;
                flight.changed[i] = true;
            }
        } else {
            // Only restore live bodies that we controlled. A scene change
            // can replace the player without another tick on the old one.
            if (!body || body != flight.bodies[i])
                continue;
            if (flight.changed[i])
                field<DWORD>(body, 0xD8) &= ~noContactResponse;
        }
        std::memcpy(body + 0x140, &velocity, sizeof(velocity));
    }
    if (!fly)
        flight = {};
    return fly;
}

// PlayerComponent::Update has already filtered the input. ECX is the
// current state and EDX is its vtable. The original __thiscall and this
// __fastcall both pop the same two stack arguments.
void __fastcall updateState(BYTE* state, BYTE* vtable, float dt, BYTE* input) {
    if (updateFlight(input - 0x40, input))
        return;
    using Update = void (__thiscall*)(BYTE*, float, BYTE*);
    field<Update>(vtable, 0x70)(state, dt, input);
}
} // namespace

bool applyNoClip(BYTE* image) {
    if (!isSupportedGame(image))
        return false;
    char call[] = "\xE8\x00\x00\x00\x00";
    const DWORD relative = reinterpret_cast<DWORD>(&updateState) - reinterpret_cast<DWORD>(image + 0x11B26A);
    std::memcpy(call + 1, &relative, sizeof(relative));
    const Edit edits[] = {
        {0x11B0DB, "\x8D\x7E\x40"sv, {}}, // lea edi,[esi+40h] (player input)
        {0x11B25C, "\x8B\x10\x57\x51\x8B\xC8\xD9\x1C\x24"sv, {}}, // vtable, input, dt, state
        {0x11B265, "\x8B\x42\x70\xFF\xD0"sv, {call, 5}}, // mov eax,[edx+70h]; call eax
    };
    game = image;
    return patchCode(image, edits);
}
} // namespace coi
