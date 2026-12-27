// The real hooks of the Windows version, on functions of this program instead of the game's.
#include "test.hpp"

#include "core/log.hpp"
#include "game/hooks.hpp"

#include <Windows.h>
#include <MinHook.h>

#include <array>
#include <cstring>

namespace mtlog { // the mod's log is not for tests
void write(std::string_view) {}
void writef(const char*, ...) {}
} // namespace mtlog

namespace {

using Fn = int (*)(int);
using Code = std::array<unsigned char, 16>;

// As machine code, so that the compiler can neither inline nor merge them: lea eax,[rcx+n]; nop x8; ret
struct Target {
    unsigned char* code;
    explicit Target(unsigned char n) {
        code = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        const unsigned char bytes[]{0x8D, 0x41, n, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0xC3};
        std::memcpy(code, bytes, sizeof(bytes));
        DWORD old{};
        VirtualProtect(code, 4096, PAGE_EXECUTE_READ, &old);
    }
    ~Target() { VirtualFree(code, 0, MEM_RELEASE); }
    Target(const Target&) = delete;
    int operator()(int x) const { return reinterpret_cast<Fn>(code)(x); }
    Code bytes() const { Code out; std::memcpy(out.data(), code, out.size()); return out; }
    std::uintptr_t address() const { return reinterpret_cast<std::uintptr_t>(code); }
};

Fn g_first{}, g_second{};
int first_hook(int x) { return g_first(x) + 100; }
int second_hook(int x) { return g_second(x) + 1000; }

int g_runner_calls{};
int runners_hook(int x) { ++g_runner_calls; return x + 1; } // stands for the runner's hook, which goes on to the function by itself

} // namespace

// Darner puts a near jump at the start of the script update before the mod is there.
TEST(a_hook_goes_in_front_of_somebodys_jump) {
    CHECK(MH_Initialize() == MH_OK);
    {
        const Target target(1);
        // The near jump leads to a far one close by, as the runner's own code is too far for it.
        unsigned char* const thunk = target.code + 64;
        DWORD old{};
        VirtualProtect(target.code, 4096, PAGE_READWRITE, &old);
        const unsigned char far_jump[]{0xFF, 0x25, 0, 0, 0, 0};
        std::memcpy(thunk, far_jump, sizeof(far_jump));
        const auto runners = reinterpret_cast<std::uintptr_t>(&runners_hook);
        std::memcpy(thunk + sizeof(far_jump), &runners, sizeof(runners));
        std::memset(target.code, 0x90, 12);
        const int distance = static_cast<int>(thunk - (target.code + 5));
        target.code[0] = 0xE9;
        std::memcpy(target.code + 1, &distance, sizeof(distance));
        VirtualProtect(target.code, 4096, PAGE_EXECUTE_READ, &old);
        const Code before = target.bytes();
        CHECK_EQ(target(1), 2);

        void* const hook = hooks::install("Ours", target.address(), &first_hook, &g_first);
        CHECK(hook);
        CHECK(hooks::queue(hook, true) && hooks::apply());
        g_runner_calls = 0;
        CHECK_EQ(target(1), 102);
        CHECK_EQ(g_runner_calls, 1); // the runner's still runs
        CHECK(hooks::disable(hook));
        hooks::remove(hook);
        CHECK(target.bytes() == before);
        CHECK_EQ(target(1), 2);
    }
    CHECK(MH_Uninitialize() == MH_OK);
}

TEST(hooks_switch_together_and_leave_no_trace) {
    CHECK(MH_Initialize() == MH_OK);
    {
        const Target first(1), second(2);
        const Code clean_first = first.bytes(), clean_second = second.bytes();
        void* const a = hooks::install("First", first.address(), &first_hook, &g_first);
        void* const b = hooks::install("Second", second.address(), &second_hook, &g_second);
        CHECK(a && b);
        CHECK(first.bytes() == clean_first && second.bytes() == clean_second); // only prepared

        for (int round = 0; round < 2; ++round) {
            CHECK(hooks::queue(a, true) && hooks::queue(b, true));
            CHECK_EQ(first(1), 2); // not yet
            CHECK(hooks::apply());
            CHECK_EQ(first(1), 102);
            CHECK_EQ(second(1), 1003);

            CHECK(hooks::queue(b, false));
            CHECK(hooks::apply());
            CHECK_EQ(first(1), 102); // one can go alone
            CHECK_EQ(second(1), 3);

            CHECK(hooks::queue(a, false));
            CHECK(hooks::apply());
            CHECK(first.bytes() == clean_first && second.bytes() == clean_second);
        }
        CHECK_EQ(g_first(1), 2); // a thread still inside a hook can go on to the game's function

        CHECK(hooks::disable(a)); // already off
        CHECK(hooks::disable(nullptr) && hooks::queue(nullptr, true));
        hooks::remove(a);
        hooks::remove(b);
        CHECK(!hooks::disable(a)); // unknown now
    }
    CHECK(MH_Uninitialize() == MH_OK);
}
