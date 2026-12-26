#include "dev/memory_dump.hpp"

#include "core/memory.hpp"
#include "game/drivetrain.hpp"
#include "game/physics_hook.hpp"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <unordered_set>
#include <vector>

namespace dev {
namespace {

constexpr std::size_t kPiece = 0x100;                   // read at a time: one unmapped page does not lose the rest
constexpr std::size_t kNear = 0x1000, kFar = 0x400;     // bytes copied one and two pointers away
constexpr std::size_t kMost = 64u * 1024 * 1024;

struct Part {
    std::string key; // the way there: c16, or c16+18 for what the pointer at 0x18 in it points at
    std::uintptr_t address{};
    std::vector<std::uint8_t> bytes;
};

std::vector<std::uint8_t> copy(std::uintptr_t address, std::size_t size) {
    std::vector<std::uint8_t> bytes(size);
    std::size_t good = 0;
    while (good < size && memory::read(address + good, bytes.data() + good, kPiece)) good += kPiece;
    bytes.resize(good);
    return bytes;
}

} // namespace

std::size_t dump_car(std::uintptr_t vehicle_object, const GameAddresses& addresses, const std::filesystem::path& path) {
    if (!vehicle_object) return 0;
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    std::unordered_set<std::uintptr_t> seen;
    std::size_t total = 0;
    // A line of text, then the bytes.
    const auto write = [&](const Part& part) {
        char head[160];
        std::snprintf(head, sizeof(head), "%s %llX %zu\n", part.key.c_str(), static_cast<unsigned long long>(part.address), part.bytes.size());
        out << head;
        out.write(reinterpret_cast<const char*>(part.bytes.data()), static_cast<std::streamsize>(part.bytes.size()));
        total += part.bytes.size();
    };
    const auto follow = [&](const Part& from, std::size_t size) {
        std::vector<Part> found;
        for (std::size_t at = 0; at + 8 <= from.bytes.size() && total < kMost; at += 8) {
            std::uint64_t value{};
            std::memcpy(&value, from.bytes.data() + at, sizeof(value));
            if (value < 0x10000 || value > 0x7FFFFFFFFFFF || value % 8 != 0 || !seen.insert(static_cast<std::uintptr_t>(value)).second) continue;
            char offset[24];
            std::snprintf(offset, sizeof(offset), "+%zX", at);
            Part part{from.key + offset, static_cast<std::uintptr_t>(value), copy(static_cast<std::uintptr_t>(value), size)};
            if (part.bytes.empty()) continue;
            write(part);
            found.push_back(std::move(part));
        }
        return found;
    };

    std::vector<Part> roots;
    // The engine first: the likeliest place, and the cap may leave out the last ones.
    if (const auto simulation = physics_hook::simulation()) roots.push_back({"sim", simulation, copy(simulation, 0x2000)});
    for (auto& region : drivetrain::snapshot(vehicle_object, addresses))
        roots.push_back({region.entity ? "e" : "c" + std::to_string(region.component), region.address, std::move(region.bytes)});
    for (const auto& root : roots) {
        seen.insert(root.address);
        write(root);
    }
    std::vector<Part> near;
    for (const auto& root : roots)
        for (auto& part : follow(root, kNear))
            if (root.key == "sim" || root.key == "e" || root.key == "c16") near.push_back(std::move(part));
    for (const auto& part : near) follow(part, kFar);
    out.close();
    return out ? total : 0;
}

} // namespace dev
