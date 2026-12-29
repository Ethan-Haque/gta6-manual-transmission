// The real pad hook on a make-believe game in Tequila's native mode: Tequila reads the pad itself, and asks the controller
// library it has for mods only while the game's import of GameInputCreate is not its own function.
#include "test.hpp"

#include "game/game_state.hpp"
#include "game/pad_hook.hpp"
#include "input/input.hpp"
#include "input/wheel.hpp"

#include <Windows.h>

#include <algorithm>
#include <cstring>
#include <optional>
#include <set>
#include <string_view>
#include <vector>

// What the hook asks the system and the rest of the mod.
namespace {
std::set<int> g_keys;
} // namespace
namespace mtlog {
void write(std::string_view) {}
void writef(const char*, ...) {}
} // namespace mtlog
namespace game_state { bool paused() noexcept { return false; } }
namespace input {
bool game_has_focus() noexcept { return true; }
bool key_down(int key) noexcept { return g_keys.contains(key); }
} // namespace input
namespace wheel { std::uint16_t claimed_echo_buttons() noexcept { return 0; } }

namespace {

constexpr std::uint32_t kA = 0x0004, kB = 0x0008;
struct PadState { std::uint32_t buttons; float left, right, lx, ly, rx, ry; };
struct Object { void** table; };

// --- the library: every reading is an object of its own, as in Tequila ---
PadState g_pad{};
void* g_reading_table[25]{};
void* g_input_table[22]{};
Object g_library{g_input_table};
int g_readings{}, g_states_read{};

std::uintptr_t none(void*) { return 0; }
unsigned long release(void* reading) { --g_readings; delete static_cast<Object*>(reading); return 0; }
bool pad_state(void*, PadState* out) { ++g_states_read; *out = g_pad; return true; }
long current_reading(void*, std::uint32_t, void*, void** out) { ++g_readings; *out = new Object{g_reading_table}; return 0; }
long create(void** out) { *out = &g_library; return 0; }

// --- the game: its getter, the jump to the import and the import, where they really are ---
constexpr std::uint32_t kGetter = 0x059258A0, kGlobal = 0x09AB15E8, kThunk = 0x05F3FED0, kImport = 0x06793F10;

std::uintptr_t make_game() {
    auto* const base = static_cast<unsigned char*>(VirtualAlloc(nullptr, 0x0B06D000, MEM_RESERVE, PAGE_NOACCESS));
    if (!base) return 0;
    for (const auto rva : {kGetter, kThunk}) if (!VirtualAlloc(base + rva, 256, MEM_COMMIT, PAGE_EXECUTE_READWRITE)) return 0;
    for (const auto rva : {kGlobal, kImport}) if (!VirtualAlloc(base + rva, 8, MEM_COMMIT, PAGE_READWRITE)) return 0;
    const auto put = [&](std::uint32_t rva, std::initializer_list<unsigned char> code) { std::copy(code.begin(), code.end(), base + rva); };
    // An instruction that ends in the distance to `target`.
    const auto put_to = [&](std::uint32_t rva, std::initializer_list<unsigned char> code, std::uint32_t target) {
        put(rva, code);
        const auto after = rva + static_cast<std::uint32_t>(code.size());
        const auto distance = static_cast<std::int32_t>(target - (after + 4));
        std::memcpy(base + after, &distance, 4);
    };
    put(kGetter, {0x56, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0x05, 0x3C, 0xBD, 0x18, 0x04, 0xEB, 0x0E}); // as in the game; jmp +0x1C
    put_to(kGetter + 0x1C, {0x48, 0x8D, 0x0D}, kGlobal);                                                 // lea rcx, [global]
    put_to(kGetter + 0x23, {0xE8}, kThunk);
    put_to(kGetter + 0x28, {0x48, 0x8B, 0x05}, kGlobal);                                                 // mov rax, [global]
    put(kGetter + 0x2F, {0x48, 0x83, 0xC4, 0x30, 0x5E, 0xC3});                                           // add rsp, 30h; pop rsi; ret
    put_to(kThunk, {0xFF, 0x25}, kImport);
    *reinterpret_cast<void**>(base + kImport) = reinterpret_cast<void*>(&create);
    return reinterpret_cast<std::uintptr_t>(base);
}

void*& import(std::uintptr_t game) { return *reinterpret_cast<void**>(game + kImport); }

// external_readings(): what the mod makes of the pad, if it has anything to say.
std::optional<PadState> mods_pad(std::uintptr_t game) {
    if (import(game) == reinterpret_cast<void*>(&create)) return {};
    Object* library{};
    reinterpret_cast<long (*)(void**)>(import(game))(reinterpret_cast<void**>(&library));
    void* reading{};
    const auto hr = reinterpret_cast<long (*)(void*, std::uint32_t, void*, void**)>(library->table[4])(library, 0x40000, nullptr, &reading);
    if (hr != 0 || !reading) return {};
    auto** const table = static_cast<Object*>(reading)->table;
    PadState pad{};
    const bool ok = reinterpret_cast<bool (*)(void*, PadState*)>(table[22])(reading, &pad);
    reinterpret_cast<unsigned long (*)(void*)>(table[2])(reading);
    return ok ? std::optional(pad) : std::nullopt;
}

void tick(bool driving, bool keyboard) {
    trans::PedalContext context;
    context.gear = 1;
    context.engagement = 1.0f; // clutch closed
    context.speed = context.forward = 10.0f;
    pad_hook::Hidden hidden;
    hidden.buttons = 0x2000; // B
    pad_hook::set_keyboard(keyboard);
    pad_hook::set_routing(driving, context, hidden);
}

bool install(std::uintptr_t game) {
    const auto began = GetTickCount64();
    while (!pad_hook::install(game, kGetter, kGlobal) && GetTickCount64() - began < 15000) Sleep(50);
    return pad_hook::installed();
}

} // namespace

TEST(the_mod_reaches_the_game_in_tequilas_native_mode) {
    std::fill(std::begin(g_reading_table), std::end(g_reading_table), reinterpret_cast<void*>(&none));
    std::fill(std::begin(g_input_table), std::end(g_input_table), reinterpret_cast<void*>(&none));
    g_reading_table[2] = reinterpret_cast<void*>(&release);
    g_reading_table[22] = reinterpret_cast<void*>(&pad_state);
    g_input_table[4] = reinterpret_cast<void*>(&current_reading);
    const std::vector<void*> readings(std::begin(g_reading_table), std::end(g_reading_table));
    const std::vector<void*> inputs(std::begin(g_input_table), std::end(g_input_table));
    const auto game = make_game();
    CHECK(game != 0);
    if (!game) return;

    pad_hook::answer_through_import();
    CHECK(install(game));
    CHECK(import(game) != reinterpret_cast<void*>(&create));

    // On foot nothing is changed, so Tequila goes on with its own pad, keyboard and mouse. The mod still sees the pad.
    tick(false, false);
    g_pad = {kB, 0.0f, 0.5f, 0.3f};
    CHECK(!mods_pad(game));
    CHECK_EQ(pad_hook::latest().buttons, 0x2000);

    // At the wheel: B is the mod's, A, the pedals and the stick stay.
    tick(true, false);
    g_pad = {kA | kB, 0.0f, 1.0f, 0.3f};
    g_states_read = 0;
    const auto driven = mods_pad(game);
    CHECK(driven.has_value());
    if (driven) {
        CHECK_EQ(driven->buttons, kA);
        CHECK_NEAR(driven->right, 1.0f, 0.001f);
        CHECK_NEAR(driven->lx, 0.3f, 0.001f);
    }
    CHECK_EQ(g_states_read, 2); // the runner's, and the one that is changed: not once more for the answer
    CHECK_NEAR(pad_hook::player_throttle(), 1.0f, 0.001f);

    // Pedals change too: with the clutch pressed the gas is not the game's.
    pad_hook::set_override(true, 0.25f);
    g_pad = {0, 0.0f, 1.0f};
    const auto pressed = mods_pad(game);
    CHECK(pressed && pressed->right == 0.25f);
    // The keyboard: the pad rests, and an answer would take Tequila's keys from the game.
    tick(true, true);
    g_pad = {};
    CHECK(!mods_pad(game));
    pad_hook::set_override(false, 0.0f);

    g_keys = {'W'};
    for (int i = 0; i < 40; ++i) { tick(true, true); CHECK(!mods_pad(game)); Sleep(10); }
    CHECK(pad_hook::key_pedals());
    CHECK_NEAR(pad_hook::player_throttle(), 1.0f, 0.001f);
    // Back to the controller, with no word from the tick yet.
    g_keys = {};
    g_pad = {kB, 0.0f, 0.0f};
    const auto again = mods_pad(game);
    CHECK(again && again->buttons == 0);

    // Everything goes back, and no reading is left over.
    CHECK(pad_hook::uninstall());
    CHECK(import(game) == reinterpret_cast<void*>(&create));
    CHECK(std::equal(readings.begin(), readings.end(), g_reading_table));
    CHECK(std::equal(inputs.begin(), inputs.end(), g_input_table));
    CHECK(!mods_pad(game));
    CHECK_EQ(g_readings, 0);

    // Other code behind the getter: the import stays, the rest of the hook works.
    *reinterpret_cast<unsigned char*>(game + kThunk) = 0xCC;
    CHECK(install(game));
    CHECK(import(game) == reinterpret_cast<void*>(&create));
    CHECK(std::equal(inputs.begin(), inputs.end(), g_input_table));
    CHECK(pad_hook::uninstall());
}
