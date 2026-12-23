#include "game/drivetrain.hpp"

#include "core/memory.hpp"
#include "game/entity.hpp"

#include <algorithm>

namespace drivetrain {

std::uintptr_t address_of(std::uintptr_t vehicle_object, const FieldSpec& spec) noexcept {
    if (!vehicle_object) return 0;
    const auto base = spec.entity ? vehicle_object : entity::component(vehicle_object, spec.component);
    return base ? base + spec.offset : 0;
}

std::optional<double> read(std::uintptr_t vehicle_object, const FieldSpec& spec) noexcept {
    const auto address = address_of(vehicle_object, spec);
    std::uint8_t bytes[4]{};
    if (!address || !memory::read(address, bytes, value_size(spec.type))) return std::nullopt;
    return decode_value(spec.type, bytes);
}

bool write(std::uintptr_t vehicle_object, const FieldSpec& spec, double value) noexcept {
    const auto address = address_of(vehicle_object, spec);
    std::uint8_t bytes[4]{};
    encode_value(spec.type, value, bytes);
    return address && memory::write(address, bytes, value_size(spec.type));
}

re::Snapshot snapshot(std::uintptr_t vehicle_object, const GameAddresses& addresses) {
    re::Snapshot snapshot;
    if (!vehicle_object) return snapshot;

    auto copy = [&](bool is_entity, std::uint32_t type, std::uintptr_t address, std::size_t size) {
        re::Region region{is_entity, type, address, std::vector<std::uint8_t>(size)};
        // Read page-sized pieces so one unmapped page does not lose the whole region.
        std::size_t good = 0;
        for (std::size_t offset = 0; offset < size; offset += 0x100) {
            const auto piece = (std::min)(std::size_t{0x100}, size - offset);
            if (!memory::read(address + offset, region.bytes.data() + offset, piece)) break;
            good = offset + piece;
        }
        region.bytes.resize(good);
        if (!region.bytes.empty()) snapshot.push_back(std::move(region));
    };

    copy(true, 0, vehicle_object, addresses.scan_entity_bytes);
    const auto types = entity::component_type_count();
    for (std::uint32_t type = 0; type < types; ++type) {
        const auto component = entity::component(vehicle_object, type);
        if (!component) continue;
        const auto stride = entity::component_stride(type);
        const auto size = static_cast<std::size_t>((std::min<std::uint64_t>)(stride ? stride : 0x100, addresses.scan_component_bytes));
        copy(false, type, component, size);
    }
    return snapshot;
}

} // namespace drivetrain
