#include "re/scanner.hpp"

#include <cmath>

namespace re {
namespace {
bool usable(ValueType type, double value) {
    return type != ValueType::F32 || std::isfinite(value);
}
} // namespace

void Scanner::clear() {
    active_ = false;
    keys_.clear();
    candidates_.clear();
}

void Scanner::start(const Snapshot& snapshot, ValueType type) {
    clear();
    active_ = true;
    type_ = type;
    const std::size_t size = value_size(type);
    for (const auto& region : snapshot) {
        const auto index = static_cast<std::uint32_t>(keys_.size());
        keys_.push_back({region.entity, region.component});
        if (region.bytes.size() < size) continue;
        for (std::size_t offset = 0; offset + size <= region.bytes.size(); offset += size) {
            const double value = decode_value(type, region.bytes.data() + offset);
            if (!usable(type, value)) continue;
            candidates_.push_back({index, static_cast<std::uint32_t>(offset), value});
        }
    }
}

const Region* Scanner::find(const Snapshot& snapshot, std::uint32_t region) const {
    if (region >= keys_.size()) return nullptr;
    const auto& key = keys_[region];
    for (const auto& r : snapshot) {
        if (r.entity == key.entity && (r.entity || r.component == key.component)) return &r;
    }
    return nullptr;
}

bool Scanner::read(const Snapshot& snapshot, const Candidate& candidate, double& value) const {
    const auto* region = find(snapshot, candidate.region);
    const std::size_t size = value_size(type_);
    if (!region || candidate.offset + size > region->bytes.size()) return false;
    value = decode_value(type_, region->bytes.data() + candidate.offset);
    return true;
}

void Scanner::apply(const Snapshot& snapshot, Filter filter, double a, double b, double epsilon) {
    if (!active_) return;
    std::vector<Candidate> kept;
    kept.reserve(candidates_.size());
    for (const auto& candidate : candidates_) {
        double value{};
        if (!read(snapshot, candidate, value) || !usable(type_, value)) continue;
        const double previous = candidate.previous;
        bool keep = false;
        switch (filter) {
        case Filter::Changed: keep = std::fabs(value - previous) > epsilon; break;
        case Filter::Unchanged: keep = std::fabs(value - previous) <= epsilon; break;
        case Filter::Increased: keep = value > previous + epsilon; break;
        case Filter::Decreased: keep = value < previous - epsilon; break;
        case Filter::Equal: keep = std::fabs(value - a) <= epsilon; break;
        case Filter::Between: keep = value >= a - epsilon && value <= b + epsilon; break;
        }
        if (keep) kept.push_back({candidate.region, candidate.offset, value});
    }
    candidates_.swap(kept);
}

FieldSpec Scanner::spec(const Candidate& candidate) const {
    FieldSpec spec;
    spec.type = type_;
    spec.offset = candidate.offset;
    if (candidate.region < keys_.size()) {
        spec.entity = keys_[candidate.region].entity;
        spec.component = keys_[candidate.region].component;
    }
    return spec;
}

} // namespace re
