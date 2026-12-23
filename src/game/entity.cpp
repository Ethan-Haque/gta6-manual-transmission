#include "game/entity.hpp"

#include "core/fault_guard.hpp"
#include "core/log.hpp"

#include <limits>

namespace entity {
namespace {

// The vehicle GUID resolver: resolves the GUID, then checks the Vehicle type id 0xF820AAA9.
constexpr const char* kVehicleResolverPattern =
    "56 48 83 EC 20 E8 ?? ?? ?? ?? 48 85 C0 74 1E 48 89 C6 48 8B 00 BA A9 AA 20 F8 "
    "48 89 F1 FF 50 08 84 C0 74 09 48 89 F0 48 83 C4 20 5E C3 31 F6 EB F3";

memory::Image g_image;
GameAddresses g_addresses;
std::uintptr_t g_resolver{};

} // namespace

bool initialize(const memory::Image& image, const GameAddresses& addresses) {
    g_image = image;
    g_addresses = addresses;
    g_resolver = memory::find_unique(image, kVehicleResolverPattern);
    if (g_resolver) {
        mtlog::writef("Vehicle resolver found by pattern at RVA 0x%llX.",
            static_cast<unsigned long long>(g_resolver - image.base));
    } else if (memory::executable(image.base + addresses.vehicle_resolver_rva)) {
        g_resolver = image.base + addresses.vehicle_resolver_rva;
        mtlog::write("Vehicle resolver pattern not found; using the configured RVA.");
    }
    const auto types = component_type_count();
    mtlog::writef("ECS component types: %u.", types);
    return g_resolver != 0;
}

bool ready() noexcept { return g_resolver != 0; }

std::uintptr_t resolve_vehicle(natives::Guid vehicle) noexcept {
    if (!g_resolver || !vehicle.valid()) return 0;
    std::uintptr_t object{};
    fault_guard::guarded([&] {
        object = reinterpret_cast<std::uintptr_t (*)(const natives::Guid*)>(g_resolver)(&vehicle);
    });
    return object;
}

std::uint32_t component_type_count() noexcept {
    std::uint32_t count{};
    if (!g_image.base || !memory::read(g_image.base + g_addresses.component_count_rva, count) ||
        count > 256) return 0;
    return count;
}

std::uint64_t component_stride(std::uint32_t type) noexcept {
    std::uintptr_t data_table{};
    std::uint64_t stride{};
    if (type >= component_type_count() ||
        !memory::read(g_image.base + g_addresses.component_data_table_rva, data_table) || !data_table ||
        !memory::read(data_table + static_cast<std::uintptr_t>(type) * 16 + 8, stride)) return 0;
    return stride <= 0x100000 ? stride : 0;
}

std::uintptr_t component(std::uintptr_t vehicle_object, std::uint32_t type) noexcept {
    const auto base = g_image.base;
    std::uint32_t handle{};
    std::uintptr_t index_table{}, data_table{};
    const std::uint32_t count = component_type_count();
    if (!vehicle_object || !count || type >= count ||
        !memory::read(vehicle_object + g_addresses.entity_handle_offset, handle) ||
        (handle & 0x3E0000) != 0x40000 ||
        !memory::read(base + g_addresses.component_index_table_rva, index_table) || !index_table ||
        !memory::read(base + g_addresses.component_data_table_rva, data_table) || !data_table) return 0;

    const std::uint64_t row = static_cast<std::uint64_t>(type) + static_cast<std::uint64_t>(count) * (handle & 0x1FFFF);
    std::uint16_t index{};
    if (!memory::read(index_table + static_cast<std::uintptr_t>(row * sizeof(index)), index) || index == 0xFFFF) return 0;

    const auto record = data_table + static_cast<std::uintptr_t>(type) * 16;
    std::uintptr_t page{};
    std::uint64_t stride{};
    if (!memory::read(record, page) || !memory::read(record + 8, stride) || !page || stride == 0 ||
        stride > 0x100000) return 0;
    return page + static_cast<std::uintptr_t>(index * stride);
}

} // namespace entity
