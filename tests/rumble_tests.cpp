#include "test.hpp"

#include "trans/rumble.hpp"

#include <limits>

using namespace trans;

namespace {
constexpr float kDt = 1.0f / 60.0f;
RumbleInput driving(float engagement, float rpm, float wheels) { return {engagement, 0.15f, rpm, wheels, 800.0f, 7000.0f, true, true}; }
bool silent(const Rumble& r) { return r.low <= 0.0f && r.high <= 0.0f; }
} // namespace

TEST(rumble_is_silent_while_nothing_slips) {
    RumbleMixer m;
    CHECK(silent(m.update(driving(1.0f, 3000.0f, 3000.0f), 1.0f, kDt)));
    CHECK(silent(m.update(driving(0.0f, 5000.0f, 1000.0f), 1.0f, kDt))); // clutch pressed
    auto neutral = driving(0.5f, 5000.0f, 1000.0f);
    neutral.in_gear = false;
    CHECK(silent(m.update(neutral, 1.0f, kDt)));
    CHECK(silent(m.update(driving(1.0f, 0.0f, 3000.0f), 1.0f, kDt))); // engine off
}

TEST(rumble_tells_the_bite_and_a_lugging_engine) {
    RumbleMixer m;
    const auto bite = m.update(driving(0.4f, 2000.0f, 200.0f), 1.0f, kDt);
    CHECK(bite.high > 0.08f && bite.low <= 0.0f);
    const auto lug = m.update(driving(0.6f, 650.0f, 200.0f), 1.0f, kDt);
    const auto worse = m.update(driving(0.6f, 500.0f, 200.0f), 1.0f, kDt);
    CHECK(lug.low > 0.0f);
    CHECK(worse.low > lug.low);
}

TEST(rumble_is_silent_while_the_car_creeps_below_idle) {
    RumbleMixer m;
    auto creeping = driving(1.0f, 560.0f, 560.0f);
    CHECK(m.update(creeping, 1.0f, kDt).low > 0.0f); // at the usual idle that is a struggle
    creeping.rest_rpm = 560.0f;
    CHECK(silent(m.update(creeping, 1.0f, kDt)));
    creeping.rpm = 460.0f;
    CHECK(m.update(creeping, 1.0f, kDt).low > 0.3f);
}

TEST(rumble_only_reports_missed_downshifts) {
    RumbleMixer m;
    const auto calm = driving(1.0f, 3000.0f, 3000.0f);
    m.missed_match(0.05f, 0.08f);
    CHECK(silent(m.update(calm, 1.0f, kDt)));
    m.missed_match(-0.15f, 0.08f);
    const auto small = m.update(calm, 1.0f, kDt);
    m.reset();
    m.missed_match(0.4f, 0.08f);
    const auto big = m.update(calm, 1.0f, kDt);
    CHECK(small.low > 0.0f);
    CHECK(big.low > small.low);
}

TEST(rumble_pulses_end_and_weaker_ones_do_not_cut_them_short) {
    RumbleMixer m;
    const auto calm = driving(1.0f, 3000.0f, 3000.0f);
    m.money_shift();
    m.stall();
    CHECK(m.update(calm, 1.0f, kDt).low > 0.9f);
    for (int i = 0; i < 40; ++i) m.update(calm, 1.0f, kDt);
    CHECK(silent(m.update(calm, 1.0f, kDt)));
}

TEST(rumble_follows_the_setting_and_survives_bad_numbers) {
    RumbleMixer m;
    m.money_shift();
    CHECK(silent(m.update({}, 0.0f, kDt)));
    m.reset();
    m.money_shift();
    CHECK_NEAR(m.update({}, 0.5f, kDt).low, 0.5f, 0.01f);
    m.reset();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    m.missed_match(nan, 0.08f);
    CHECK(silent(m.update(driving(nan, 3000.0f, 1000.0f), 1.0f, kDt)));
    m.stall();
    CHECK(silent(m.update({}, nan, kDt)));
}

TEST(rumble_tells_what_goes_in_softer_than_what_goes_wrong) {
    const auto calm = driving(1.0f, 3000.0f, 3000.0f);
    RumbleMixer gear, grind;
    gear.gear_in(1.0f, 1.0f); // more than any car has
    grind.grind(false);
    CHECK(gear.update(calm, 1.0f, kDt).high < grind.update(calm, 1.0f, kDt).high);
    for (int i = 0; i < 6; ++i) gear.update(calm, 1.0f, kDt);
    CHECK(silent(gear.update(calm, 1.0f, kDt))); // short
}

TEST(rumble_leaves_the_engine_to_the_game) {
    RumbleMixer m;
    auto car = driving(0.0f, 800.0f, 0.0f);
    CHECK(silent(m.update(car, 1.0f, kDt))); // idling with the clutch in
    car.in_gear = false;
    CHECK(silent(m.update(car, 1.0f, kDt)));
    CHECK(silent(m.update(driving(1.0f, 6900.0f, 6900.0f), 1.0f, kDt))); // near the limiter
}

TEST(rumble_is_silent_when_coasting_with_the_clutch_closed) {
    RumbleMixer m;
    auto car = driving(1.0f, 4104.0f, 4900.0f);
    CHECK(m.update(car, 1.0f, kDt).high > 0.0f);
    car.slipping = false; // recorded: the speeds differ for a second, and nothing slips
    CHECK(silent(m.update(car, 1.0f, kDt)));
}

TEST(rumble_gives_way_to_the_game_but_still_tells_mistakes) {
    RumbleMixer m;
    auto bite = driving(0.4f, 2000.0f, 200.0f), lug = driving(0.6f, 500.0f, 200.0f);
    bite.game_rumbling = lug.game_rumbling = true;
    CHECK(silent(m.update(bite, 1.0f, kDt)));
    CHECK(silent(m.update(lug, 1.0f, kDt)));
    m.stall();
    CHECK(m.update(bite, 1.0f, kDt).low > 0.7f);
}

TEST(rumble_hardly_tells_a_gentle_slip) {
    RumbleMixer m, refused;
    const float gentle = m.update(driving(0.5f, 1300.0f, 700.0f), 1.0f, kDt).high;
    const float full = m.update(driving(0.5f, 5000.0f, 700.0f), 1.0f, kDt).high;
    refused.grind(false);
    CHECK(gentle > 0.0f && gentle < 0.25f * full);
    CHECK(full < 0.5f * refused.update(driving(1.0f, 3000.0f, 3000.0f), 1.0f, kDt).high);
}
