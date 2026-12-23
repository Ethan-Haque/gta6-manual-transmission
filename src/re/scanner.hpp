#pragma once

#include "core/field_spec.hpp"

#include <cstdint>
#include <string>
#include <vector>

// Cheat-Engine-style value scanner over copies of the player vehicle's memory: the entity
// object and every ECS component. Pure logic over byte buffers; the game side only fills
// snapshots. Used to find the gear, RPM and clutch fields (see docs/reverse-engineering.md).
namespace re {

struct Region {
    bool entity{true};
    std::uint32_t component{};
    std::uintptr_t address{};
    std::vector<std::uint8_t> bytes;
};
using Snapshot = std::vector<Region>;

enum class Filter { Changed, Unchanged, Increased, Decreased, Equal, Between };

struct Candidate {
    std::uint32_t region{}; // index into the scanner's region keys
    std::uint32_t offset{};
    double previous{};
};

class Scanner {
public:
    // New scan: every aligned value of `type` in the snapshot becomes a candidate
    // (non-finite floats are skipped).
    void start(const Snapshot& snapshot, ValueType type);
    // Keeps the candidates whose value in `snapshot` passes the filter, then records
    // that value as the new "previous". Regions missing from the snapshot drop out.
    void apply(const Snapshot& snapshot, Filter filter, double a = 0.0, double b = 0.0,
               double epsilon = 0.001);
    void clear();

    [[nodiscard]] bool active() const noexcept { return active_; }
    [[nodiscard]] ValueType type() const noexcept { return type_; }
    [[nodiscard]] std::size_t count() const noexcept { return candidates_.size(); }
    [[nodiscard]] const std::vector<Candidate>& candidates() const noexcept { return candidates_; }
    // The value of a candidate in `snapshot`; false if its region is not there.
    bool read(const Snapshot& snapshot, const Candidate& candidate, double& value) const;
    [[nodiscard]] FieldSpec spec(const Candidate& candidate) const;

private:
    struct Key {
        bool entity;
        std::uint32_t component;
        bool operator==(const Key&) const = default;
    };
    const Region* find(const Snapshot& snapshot, std::uint32_t region) const;

    bool active_{};
    ValueType type_{ValueType::F32};
    std::vector<Key> keys_;
    std::vector<Candidate> candidates_;
};

} // namespace re
