// The real pad hook on a make-believe game and the controller library that Darner has for mods: the game has no
// GameInput of its own, the pad rests while the keyboard is used, and pad and keys go through the library's tables.
#include "test.hpp"

#include "core/log.hpp"
#include "game/game_state.hpp"
#include "game/pad_hook.hpp"
#include "input/input.hpp"
#include "input/wheel.hpp"

#include <Windows.h>

#include <algorithm>
#include <cstring>
#include <set>
#include <vector>

// What the hook asks the system and the rest of the mod.
namespace {
std::set<int> g_keys;
bool g_paused{};
} // namespace
namespace mtlog {
void write(std::string_view) {}
void writef(const char*, ...) {}
} // namespace mtlog
namespace game_state { bool paused() noexcept { return g_paused; } }
namespace input {
bool game_has_focus() noexcept { return true; }
bool key_down(int key) noexcept { return g_keys.contains(key); }
} // namespace input
namespace wheel { std::uint16_t claimed_echo_buttons() noexcept { return 0; } }

namespace {

struct PadState { std::uint32_t buttons; float left, right, lx, ly, rx, ry; };
struct KeyState { std::uint32_t scan, code; std::uint8_t key; bool dead; };
struct Object { void** table; };

// --- the library: one object of each kind is enough ---
PadState g_pad{};
void* g_reading_table[25]{};
void* g_input_table[22]{};
Object g_pad_reading{g_reading_table}, g_key_reading{g_reading_table}, g_library{g_input_table};
int g_made{};

std::uintptr_t none(void*) { return 0; }
unsigned long release(void*) { return 1; }
bool pad_state(void* reading, PadState* out) { if (reading != &g_pad_reading) return false; *out = g_pad; return true; }
std::uint32_t key_count(void* reading) { return reading == &g_key_reading ? static_cast<std::uint32_t>(g_keys.size()) : 0; }
std::uint32_t key_state(void* reading, std::uint32_t room, KeyState* out) {
    std::uint32_t n = 0;
    if (reading == &g_key_reading) for (const int key : g_keys) if (n < room) out[n++] = {0, 0, static_cast<std::uint8_t>(key), false};
    return n;
}
long current_reading(void*, std::uint32_t kinds, void*, void** out) {
    *out = kinds & 0x10 ? &g_key_reading : &g_pad_reading;
    return 0;
}

// What Darner does in a frame: whatever comes out of the tables is the game's.
PadState games_pad() {
    PadState pad{};
    reinterpret_cast<bool (*)(void*, PadState*)>(g_reading_table[22])(&g_pad_reading, &pad);
    return pad;
}
std::set<int> games_keys() {
    const auto count = reinterpret_cast<std::uint32_t (*)(void*)>(g_reading_table[14])(&g_key_reading);
    std::vector<KeyState> keys(count);
    const auto got = reinterpret_cast<std::uint32_t (*)(void*, std::uint32_t, KeyState*)>(g_reading_table[15])(&g_key_reading, count, keys.data());
    std::set<int> out;
    for (std::uint32_t i = 0; i < got; ++i) out.insert(keys[i].key);
    return out;
}

// --- the game: only its getter, at the real distance from where it keeps the object ---
constexpr std::uint32_t kGetter = 0x059258A0, kGlobal = 0x09AB15E8;
void* make_library() { ++g_made; return &g_library; }

std::uintptr_t make_game() {
    auto* const base = static_cast<unsigned char*>(VirtualAlloc(nullptr, 0x0B06D000, MEM_RESERVE, PAGE_NOACCESS));
    auto* const code = static_cast<unsigned char*>(VirtualAlloc(base + kGetter, 4096, MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    auto* const global = VirtualAlloc(base + kGlobal, 8, MEM_COMMIT, PAGE_READWRITE);
    if (!base || !code || !global) return 0;
    // push rsi; sub rsp,30h; mov rax,[global]; then only: mov rax,make_library; call rax; mov rcx,global; mov [rcx],rax; add rsp,30h; pop rsi; ret
    const unsigned char start[]{0x56, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0x05, 0x3C, 0xBD, 0x18, 0x04, 0x48, 0xB8};
    const unsigned char call[]{0xFF, 0xD0, 0x48, 0xB9}, end[]{0x48, 0x89, 0x01, 0x48, 0x83, 0xC4, 0x30, 0x5E, 0xC3};
    auto* at = base + kGetter;
    const auto put = [&at](const void* from, std::size_t size) { std::memcpy(at, from, size); at += size; };
    void* const maker = reinterpret_cast<void*>(&make_library);
    void* const place = base + kGlobal;
    put(start, sizeof(start)); put(&maker, 8); put(call, sizeof(call)); put(&place, 8); put(end, sizeof(end));
    return reinterpret_cast<std::uintptr_t>(base);
}

pad_hook::Hidden shift_keys() {
    pad_hook::Hidden hidden;
    hidden.own_keys.set('E');
    hidden.own_keys.set('Q');
    hidden.buttons = 0x2000; // B
    return hidden;
}

// A frame of the game with the mod's tick.
void frame(bool keyboard) {
    trans::PedalContext context;
    context.gear = 1;
    context.engagement = 1.0f; // clutch closed
    context.speed = context.forward = 10.0f;
    pad_hook::set_keyboard(keyboard);
    pad_hook::set_routing(true, context, shift_keys());
    games_pad();
}

} // namespace

TEST(the_mod_works_with_darners_controller_library) {
    std::fill(std::begin(g_reading_table), std::end(g_reading_table), reinterpret_cast<void*>(&none));
    std::fill(std::begin(g_input_table), std::end(g_input_table), reinterpret_cast<void*>(&none));
    g_reading_table[2] = reinterpret_cast<void*>(&release);
    g_reading_table[14] = reinterpret_cast<void*>(&key_count);
    g_reading_table[15] = reinterpret_cast<void*>(&key_state);
    g_reading_table[22] = reinterpret_cast<void*>(&pad_state);
    g_input_table[4] = reinterpret_cast<void*>(&current_reading);
    const std::vector<void*> clean(std::begin(g_reading_table), std::end(g_reading_table));
    const auto game = make_game();
    CHECK(game != 0);
    if (!game) return;

    // The game gets time to make its own first.
    CHECK(!pad_hook::install(game, kGetter, kGlobal));
    CHECK_EQ(g_made, 0);
    const auto began = GetTickCount64();
    while (!pad_hook::install(game, kGetter, kGlobal) && GetTickCount64() - began < 15000) Sleep(50);
    CHECK(pad_hook::installed());
    CHECK_EQ(g_made, 1);
    CHECK(GetTickCount64() - began >= 4500);

    // A controller.
    g_pad = {0x0008 | 0x0004, 0.0f, 1.0f}; // B and A
    frame(false);
    CHECK_EQ(games_pad().buttons, 0x0004u); // B is the mod's
    CHECK_NEAR(games_pad().right, 1.0f, 0.001f);
    CHECK_NEAR(pad_hook::player_throttle(), 1.0f, 0.001f);
    CHECK(pad_hook::keys_become_buttons() && !pad_hook::key_pedals());

    // The keyboard: the pad rests, and after a moment of W the mod knows.
    g_pad = {};
    g_keys = {'W', 'E'};
    CHECK(games_keys() == g_keys);
    for (int i = 0; i < 40; ++i) { frame(true); Sleep(10); }
    CHECK(!pad_hook::keys_become_buttons() && pad_hook::key_pedals());
    CHECK_NEAR(pad_hook::player_throttle(), 1.0f, 0.001f); // the resting pad does not overwrite it
    frame(true);

    // Shift keys are the mod's, W stays the game's.
    g_keys = {'W'};
    CHECK(games_keys() == (std::set<int>{'W'}));
    g_keys = {'W', 'E', 'F'};
    CHECK(games_keys() == (std::set<int>{'W', 'F'}));
    g_keys = {'S'};
    frame(true);
    CHECK_NEAR(pad_hook::player_brake(), 1.0f, 0.001f);
    CHECK_NEAR(pad_hook::player_throttle(), 0.0f, 0.001f);

    // The menu has the arrows, but not in the pause menu.
    g_keys = {};
    games_keys();
    pad_hook::set_captured(0x000F);
    g_keys = {VK_UP};
    CHECK(games_keys().empty());
    g_keys = {};
    games_keys();
    g_paused = true;
    g_keys = {VK_UP, 'E'};
    CHECK(games_keys() == g_keys);
    g_paused = false;
    g_keys = {};

    // Everything goes back.
    CHECK(pad_hook::uninstall());
    CHECK(std::equal(clean.begin(), clean.end(), g_reading_table));
}
