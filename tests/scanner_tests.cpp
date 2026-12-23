#include "test.hpp"

#include "re/scanner.hpp"

#include <cstring>

namespace {
re::Region region(bool entity, std::uint32_t component, std::size_t size) {
    return re::Region{entity, component, 0x1000, std::vector<std::uint8_t>(size)};
}
void put_f32(re::Region& r, std::size_t offset, float v) { std::memcpy(r.bytes.data() + offset, &v, 4); }
} // namespace

TEST(scanner_narrows_to_a_changing_float) {
    re::Snapshot snap{region(true, 0, 64), region(false, 18, 32)};
    put_f32(snap[1], 8, 0.2f); // "rpm" at idle
    re::Scanner s;
    s.start(snap, ValueType::F32);
    CHECK_EQ(s.count(), 16u + 8u);

    put_f32(snap[1], 8, 0.8f); // revved
    s.apply(snap, re::Filter::Increased);
    CHECK_EQ(s.count(), 1u);
    const auto spec = s.spec(s.candidates()[0]);
    CHECK(!spec.entity);
    CHECK_EQ(spec.component, 18u);
    CHECK_EQ(spec.offset, 8u);

    put_f32(snap[1], 8, 0.21f);
    s.apply(snap, re::Filter::Decreased);
    CHECK_EQ(s.count(), 1u);
    s.apply(snap, re::Filter::Between, 0.1, 0.3);
    CHECK_EQ(s.count(), 1u);
}

TEST(scanner_equal_and_unchanged_for_bytes) {
    re::Snapshot snap{region(true, 0, 16)};
    snap[0].bytes[5] = 1; // gear 1
    re::Scanner s;
    s.start(snap, ValueType::U8);
    s.apply(snap, re::Filter::Equal, 1);
    CHECK_EQ(s.count(), 1u);
    snap[0].bytes[5] = 2;
    snap[0].bytes[6] = 2;
    s.apply(snap, re::Filter::Equal, 2);
    CHECK_EQ(s.count(), 1u);
    s.apply(snap, re::Filter::Unchanged);
    CHECK_EQ(s.count(), 1u);
    double value{};
    CHECK(s.read(snap, s.candidates()[0], value));
    CHECK_NEAR(value, 2.0, 1e-9);
}

TEST(scanner_drops_candidates_from_missing_regions) {
    re::Snapshot snap{region(true, 0, 8), region(false, 3, 8)};
    re::Scanner s;
    s.start(snap, ValueType::I32);
    CHECK_EQ(s.count(), 4u);
    re::Snapshot later{region(false, 3, 8)}; // the entity region is gone
    s.apply(later, re::Filter::Unchanged);
    CHECK_EQ(s.count(), 2u);
}

TEST(scanner_skips_nan_floats) {
    re::Snapshot snap{region(true, 0, 8)};
    const std::uint32_t nan_bits = 0x7FC00000;
    std::memcpy(snap[0].bytes.data(), &nan_bits, 4);
    re::Scanner s;
    s.start(snap, ValueType::F32);
    CHECK_EQ(s.count(), 1u);
}
