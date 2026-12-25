#include "hud/hdr.hpp"
#include "test.hpp"

TEST(hdr_colours_follow_the_pq_curve) {
    CHECK_NEAR(hdr::pq(10000.0f), 1.0f, 1e-3f);
    CHECK_NEAR(hdr::pq(100.0f), 0.508f, 2e-3f);
    CHECK_EQ(hdr::convert(0xFF000000u, 150.0f) >> 24, 0xFFu);
    const auto white = hdr::convert(0x80FFFFFFu, 100.0f);
    CHECK_EQ(white >> 24, 0x80u); // alpha is kept
    CHECK_NEAR(static_cast<float>(white & 0xFF), 129.5f, 1.0f);
    CHECK_EQ(white & 0xFF, (white >> 8) & 0xFF); // and white stays neutral
}
