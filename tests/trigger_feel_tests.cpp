#include "test.hpp"

#include "trans/trigger_feel.hpp"

#include <limits>

using namespace trans;

namespace {
RumbleInput car(float engagement, float rpm, float wheels) { return {engagement, 0.15f, rpm, wheels, 800.0f, 7000.0f, true, true}; }
const RumbleInput kCalm = car(1.0f, 3000.0f, 3000.0f);
constexpr TriggerEffect kFree{};
} // namespace

TEST(trigger_is_free_while_there_is_nothing_to_tell) {
    TriggerFeel t;
    CHECK(t.update(kCalm, 1.0f, 1.0f) == kFree);
    CHECK(t.update(car(0.0f, 5000.0f, 1000.0f), 0.5f, 1.0f) == kFree); // clutch pressed
    CHECK(t.update(car(1.0f, 0.0f, 3000.0f), 0.5f, 1.0f) == kFree);    // engine off
    auto neutral = car(0.5f, 500.0f, 1000.0f);
    neutral.in_gear = false;
    CHECK(t.update(neutral, 0.5f, 1.0f) == kFree);
    auto closed = car(1.0f, 4104.0f, 4900.0f);
    closed.slipping = false;
    CHECK(t.update(closed, 0.0f, 1.0f) == kFree);
}

TEST(trigger_tells_the_bite_and_shudders_harder_near_a_stall) {
    TriggerFeel t;
    const auto bite = t.update(car(0.4f, 2500.0f, 200.0f), 0.3f, 1.0f);
    const auto lug = t.update(car(0.6f, 700.0f, 200.0f), 0.3f, 1.0f);
    const auto worse = t.update(car(0.6f, 480.0f, 200.0f), 0.3f, 1.0f);
    CHECK(bite.amplitude > 0 && bite.amplitude <= 2);
    CHECK(lug.amplitude > bite.amplitude && worse.amplitude > lug.amplitude);
    CHECK(lug.frequency < bite.frequency);
}

TEST(trigger_hints_at_the_limiter_only_right_at_it) {
    TriggerFeel t;
    CHECK(t.update(car(1.0f, 6800.0f, 6800.0f), 1.0f, 1.0f) == kFree); // 97 %, on the way up
    CHECK_EQ(t.update(car(1.0f, 6900.0f, 6900.0f), 1.0f, 1.0f).amplitude, 1); // the least there is
    CHECK_EQ(t.update(car(1.0f, 6800.0f, 6800.0f), 1.0f, 1.0f).amplitude, 1); // bouncing off it
    CHECK(t.update(car(1.0f, 6650.0f, 6650.0f), 1.0f, 1.0f) == kFree);
    CHECK(t.update(car(1.0f, 6950.0f, 6950.0f), 0.0f, 1.0f) == kFree); // off the gas
}

TEST(trigger_follows_the_setting_and_survives_bad_numbers) {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const auto dying = car(0.6f, 450.0f, 200.0f);
    TriggerFeel t;
    CHECK_EQ(t.update(dying, 0.3f, 1.0f).amplitude, 7);
    CHECK_EQ(t.update(dying, 0.3f, 0.5f).amplitude, 4);
    CHECK_EQ(t.update(dying, 0.3f, 0.01f).amplitude, 1); // weak, but not gone
    CHECK(t.update(dying, 0.3f, 0.0f) == kFree);
    CHECK(t.update(dying, 0.3f, nan) == kFree);
    CHECK(t.update(car(nan, nan, nan), nan, 1.0f) == kFree);
    CHECK(t.update(car(nan, 2500.0f, 200.0f), 0.3f, 1.0f) == kFree);
}
