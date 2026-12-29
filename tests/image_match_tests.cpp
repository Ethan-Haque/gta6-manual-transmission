#include "test.hpp"

#include "core/image_match.hpp"

namespace {
constexpr std::uint32_t kStamp = 0x6AF783D4, kSize = 0x0B06D000;
bool matches(std::uint32_t stamp, std::uint32_t size) { return memory::is_game_image(stamp, size, kStamp, kSize); }
} // namespace

TEST(the_game_is_known_by_its_header) {
    CHECK(matches(kStamp, kSize));
    CHECK(!matches(kStamp + 1, kSize));
}

TEST(the_game_may_be_mapped_with_more_behind_it) {
    CHECK(matches(kStamp, 0x0B073000)); // Tequila 0.7.2, native mode
    CHECK(!matches(kStamp + 1, 0x0B073000));
    CHECK(!matches(kStamp, kSize - 0x1000));
    CHECK(!matches(kStamp, kSize + 0x02000000));
    CHECK(!matches(kStamp, 0));
    CHECK(!matches(kStamp, 0xFFFFFFFF));
}
