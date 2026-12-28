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

// Recorded: a stronger effect moves the trigger, and with it the gas (0.36 read 0.13 to 0.31), while the car pulls away.
TEST(trigger_never_shakes_the_gas_while_pulling_away) {
    TriggerFeel t;
    const auto bite = t.update(car(0.4f, 2500.0f, 200.0f), 0.3f, 1.0f);
    const auto lug = t.update(car(0.6f, 700.0f, 200.0f), 0.3f, 1.0f);
    const auto worse = t.update(car(0.6f, 480.0f, 200.0f), 0.3f, 1.0f);
    CHECK_EQ(bite.amplitude, 1);
    CHECK(lug == bite && worse == bite);
    for (float pedal = 0.2f; pedal <= 1.0f; pedal += 0.1f)
        for (float rpm = 400.0f; rpm <= 6500.0f; rpm += 50.0f)
            CHECK(t.update(car(pedal, rpm, 200.0f), 0.3f, 1.0f).amplitude <= 1);
}

TEST(trigger_hints_at_the_limiter_only_right_at_it) {
    TriggerFeel t;
    CHECK(t.update(car(1.0f, 6800.0f, 6800.0f), 1.0f, 1.0f) == kFree); // 97 %, on the way up
    CHECK_EQ(t.update(car(1.0f, 6900.0f, 6900.0f), 1.0f, 1.0f).amplitude, 1); // the least there is
    CHECK_EQ(t.update(car(1.0f, 6800.0f, 6800.0f), 1.0f, 1.0f).amplitude, 1); // bouncing off it
    CHECK(t.update(car(1.0f, 6650.0f, 6650.0f), 1.0f, 1.0f) == kFree);
    CHECK(t.update(car(1.0f, 6950.0f, 6950.0f), 0.0f, 1.0f) == kFree); // off the gas
}

TEST(grip_is_lost_in_a_drift_and_not_by_pulling_away_hard) {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    // As recorded: wheelspin and speed in m/s.
    CHECK_NEAR(grip_lost(2.1f, 30.0f, 0.0f), 0.0f, 1e-6f);
    CHECK_NEAR(grip_lost(2.2f, 18.0f, 0.0f), 0.0f, 1e-6f);
    CHECK_NEAR(grip_lost(1.0f, 0.5f, 0.0f), 0.0f, 1e-6f); // starting to roll
    CHECK(grip_lost(16.2f, 15.1f, 0.06f) > 0.9f);
    CHECK(grip_lost(-1.1f, 16.0f, 1.0f) > 0.5f); // sideways, between two gears
    CHECK(grip_lost(7.8f, 17.7f, 0.0f) < grip_lost(12.0f, 17.7f, 0.0f));
    CHECK_NEAR(grip_lost(nan, 10.0f, 0.0f), 0.0f, 1e-6f);
}

TEST(trigger_tells_of_spinning_tyres_only_on_the_gas) {
    TriggerFeel t;
    const auto some = t.update(kCalm, 1.0f, 1.0f, 0.2f, 1.0f), much = t.update(kCalm, 1.0f, 1.0f, 1.0f, 1.0f);
    CHECK(some.amplitude >= 2 && much.amplitude > some.amplitude && much.amplitude <= 8);
    CHECK(t.update(kCalm, 0.0f, 1.0f, 1.0f, 1.0f) == kFree);
    CHECK(t.update(car(0.0f, 5000.0f, 1000.0f), 1.0f, 1.0f, 1.0f, 1.0f) == kFree); // clutch pressed
    CHECK(t.update(car(1.0f, 6900.0f, 6900.0f), 1.0f, 1.0f, 1.0f, 1.0f) == much);   // stronger than the limiter
    auto automatic = kCalm;
    automatic.in_gear = false; // the clutch is not the player's, the tyres are
    CHECK(t.update(automatic, 1.0f, 1.0f, 1.0f, 1.0f) == much);
}

TEST(tyres_have_a_strength_of_their_own) {
    TriggerFeel t;
    const auto limiter = car(1.0f, 6900.0f, 6900.0f), dying = car(0.6f, 450.0f, 200.0f);
    CHECK_EQ(t.update(kCalm, 1.0f, 1.0f, 1.0f, 0.3f).amplitude, 2); // a full drift, set low
    CHECK_EQ(t.update(kCalm, 1.0f, 0.1f, 1.0f, 0.3f).amplitude, 2); // whatever the other one is
    CHECK_EQ(t.update(dying, 0.3f, 1.0f, 1.0f, 1.0f).amplitude, 1); // an engine about to die comes first: no shaking then
    CHECK(t.update(kCalm, 1.0f, 1.0f, 1.0f, 0.0f) == kFree);
    CHECK_EQ(t.update(limiter, 1.0f, 1.0f, 1.0f, 0.0f).frequency, 45); // the rest is still told
    CHECK(t.update(kCalm, 1.0f, 0.0f, 1.0f, 1.0f) == kFree); // all of it is off
    CHECK(t.update(kCalm, 1.0f, 1.0f, 1.0f, std::numeric_limits<float>::quiet_NaN()) == kFree);
}

TEST(trigger_follows_the_setting_and_survives_bad_numbers) {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const auto dying = car(0.6f, 450.0f, 200.0f);
    TriggerFeel t;
    CHECK_EQ(t.update(dying, 0.3f, 1.0f).amplitude, 1);
    CHECK_EQ(t.update(dying, 0.3f, 0.01f).amplitude, 1); // weak, but not gone
    CHECK(t.update(dying, 0.3f, 0.0f) == kFree);
    CHECK(t.update(dying, 0.3f, nan) == kFree);
    CHECK(t.update(car(nan, nan, nan), nan, 1.0f) == kFree);
    CHECK(t.update(car(nan, 2500.0f, 200.0f), 0.3f, 1.0f) == kFree);
}
