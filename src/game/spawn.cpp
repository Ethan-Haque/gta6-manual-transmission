#include "game/spawn.hpp"

#include "core/fault_guard.hpp"
#include "core/log.hpp"

#include <cstddef>

namespace spawn {
namespace {

constexpr const char* kSubmitPattern =
    "41 56 56 57 53 48 81 EC 68 08 00 00 C5 78 29 BC 24 50 08 00 00 C5 78 29 B4 24 40 08 00 00 C5 78 29 AC 24 30 08 00 00 "
    "C5 78 29 A4 24 20 08 00 00 C5 78 29 9C 24 10 08 00 00 C5 78 29 94 24 00 08 00 00 C5 78 29 8C 24 F0 07 00 00 "
    "C5 78 29 84 24 E0 07 00 00 C5 F8 29 BC 24 D0 07 00 00 C5 F8 29 B4 24 C0 07 00 00 48 89 CB 31 C9 4C 89 C6 48 89 D7 "
    "41 C7 00 00 00 00 00 E8 ?? ?? ?? ?? 84 C0 0F 84 ?? ?? ?? ?? 48 89 D9 31 D2 E8 ?? ?? ?? ?? 84 C0 0F 84 ?? ?? ?? ?? "
    "48 89 D9 31 D2 E8 ?? ?? ?? ?? 84 C0 0F 84 ?? ?? ?? ??";
constexpr std::int32_t kTaken = 5, kBusy = 1;
constexpr std::uint32_t kNoRequest = 0xFFFFFFFF;

struct alignas(16) Request {
    std::uint64_t model{};
    std::uint32_t random_type{}, reserved0{};
    void* variation{};
    std::uint32_t variation_hash{};
    std::int32_t region{-1};
    natives::Vec3 position{};
    float heading{}; // radians
    float ground_offset{};
    std::uint8_t flags[0x18]{};
    float tuning{};
    float placement_radius{3.0f};
    std::uint64_t reserved1{};
    std::uint32_t mod_capacity{9}, mod_count{};
    std::uint32_t* mods{};
    std::uint32_t inline_mods[9]{}, reserved2[3]{};
    natives::Vec3 rotation{};
    std::uint32_t script_hash{};
    std::int32_t source_index{-1};
    float extra_tuning{};
    std::uint32_t reserved3{};
};
static_assert(sizeof(Request) == 0xC0);
static_assert(offsetof(Request, position) == 0x20);
static_assert(offsetof(Request, flags) == 0x38);
static_assert(offsetof(Request, placement_radius) == 0x54);
static_assert(offsetof(Request, mods) == 0x68);
static_assert(offsetof(Request, rotation) == 0xA0);
static_assert(offsetof(Request, source_index) == 0xB4);

using Submit = std::uint32_t (MT_GAMECALL*)(Request*, const void* callbacks, std::int32_t* status);
Submit g_submit{};
bool g_looked{}, g_faulted{};

} // namespace

Answer vehicle(const memory::Image& image, std::uint64_t model, const natives::Vec3& position, float heading) {
    if (!g_looked) {
        g_looked = true;
        g_submit = reinterpret_cast<Submit>(memory::find_unique(image, kSubmitPattern));
        mtlog::writef("Vehicle create queue: %s.", g_submit ? "found by pattern" : "not found");
    }
    if (!g_submit || g_faulted || !model) return Answer::Unavailable;
    Request request;
    request.model = model;
    request.position = position;
    request.heading = heading;
    request.flags[0x3A - 0x38] = 1;
    request.flags[0x45 - 0x38] = 1;
    request.mods = request.inline_mods;
    alignas(16) const std::uintptr_t callbacks[12]{}; // none
    std::int32_t status = 0;
    std::uint32_t id = kNoRequest, code = 0;
    if (!fault_guard::guarded([&] { id = g_submit(&request, callbacks, &status); }, &code)) {
        g_faulted = true;
        mtlog::writef("Vehicle create queue faulted (0x%X); not used again.", code);
        return Answer::Unavailable;
    }
    if (status == kTaken && id != kNoRequest) return Answer::Taken;
    return status == kBusy && id == kNoRequest ? Answer::Busy : Answer::Refused;
}

} // namespace spawn
