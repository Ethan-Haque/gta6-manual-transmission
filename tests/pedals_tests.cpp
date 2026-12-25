#include "test.hpp"

#include <cmath>

#include "trans/gearbox.hpp"
#include "trans/pedals.hpp"

using namespace trans;

namespace {
PedalContext ctx(int gear, float engagement, float speed, bool stalled = false) {
    PedalContext c;
    c.gear = gear;
    c.engagement = engagement;
    c.speed = speed;
    c.stalled = stalled;
    return c;
}
} // namespace

TEST(neutral_gives_no_drive) {
    const auto r = route_pedals({1.0f, 0.0f}, ctx(kNeutral, 0.0f, 0.0f));
    CHECK_NEAR(r.game.throttle, 0.0f, 1e-6f);
    CHECK_NEAR(r.game.brake, 0.0f, 1e-6f);
    CHECK(!r.handbrake);
}

TEST(clutch_scales_drive) {
    CHECK_NEAR(route_pedals({1.0f, 0.0f}, ctx(1, 0.0f, 5.0f)).game.throttle, 0.0f, 1e-6f);  // clutch in
    CHECK_NEAR(route_pedals({1.0f, 0.0f}, ctx(1, 0.5f, 5.0f)).game.throttle, 0.5f, 1e-6f);  // slipping
    CHECK_NEAR(route_pedals({0.8f, 0.0f}, ctx(3, 1.0f, 20.0f)).game.throttle, 0.8f, 1e-6f); // engaged
}

TEST(stalled_engine_gives_no_drive) {
    CHECK_NEAR(route_pedals({1.0f, 0.0f}, ctx(1, 1.0f, 0.0f, true)).game.throttle, 0.0f, 1e-6f);
}

TEST(brake_while_moving_brakes) {
    const auto r = route_pedals({0.0f, 0.7f}, ctx(2, 1.0f, 10.0f));
    CHECK_NEAR(r.game.brake, 0.7f, 1e-6f);
    CHECK(!r.handbrake);
}

TEST(brake_at_standstill_holds_instead_of_reversing) {
    for (int gear : {kNeutral, 1, 3}) {
        const auto r = route_pedals({0.0f, 1.0f}, ctx(gear, 1.0f, 0.2f));
        CHECK_NEAR(r.game.brake, 0.0f, 1e-6f); // the game would start reversing on this
        CHECK(r.handbrake);
    }
}

TEST(brake_and_throttle_at_standstill_holds) {
    const auto r = route_pedals({1.0f, 1.0f}, ctx(1, 1.0f, 0.0f));
    CHECK(r.handbrake);
    CHECK_NEAR(r.game.throttle, 0.0f, 1e-6f);
    CHECK_NEAR(r.game.brake, 0.0f, 1e-6f);
}

TEST(reverse_gear_throttle_drives_backwards) {
    const auto r = route_pedals({1.0f, 0.0f}, ctx(kReverse, 1.0f, 0.0f));
    CHECK_NEAR(r.game.brake, 1.0f, 1e-6f); // the game's reverse input
    CHECK_NEAR(r.game.throttle, 0.0f, 1e-6f);
    CHECK(!r.handbrake);
    CHECK_NEAR(route_pedals({1.0f, 0.0f}, ctx(kReverse, 0.0f, 0.0f)).game.brake, 0.0f, 1e-6f); // clutch in
}

TEST(reverse_gear_brake_slows_then_holds) {
    auto r = route_pedals({0.0f, 0.6f}, ctx(kReverse, 1.0f, 4.0f));
    CHECK_NEAR(r.game.throttle, 0.6f, 1e-6f); // forward input brakes a reversing car
    CHECK(!r.handbrake);
    r = route_pedals({0.0f, 0.6f}, ctx(kReverse, 1.0f, 0.1f));
    CHECK(r.handbrake);
    CHECK_NEAR(r.game.throttle, 0.0f, 1e-6f); // never drives forward in R
}

TEST(open_clutch_revs_while_the_brake_holds_the_car) {
    auto context = ctx(kNeutral, 1.0f, 0.0f);
    context.free_engine = true;
    const auto r = route_pedals({0.8f, 1.0f}, context);
    CHECK(r.handbrake);
    CHECK_NEAR(r.game.throttle, 0.8f, 1e-6f);
    CHECK_NEAR(r.game.brake, 0.0f, 1e-6f);
}

TEST(burnout_needs_both_pedals_and_a_closed_clutch) {
    auto context = ctx(1, 1.0f, 0.2f);
    context.allow_burnout = true;
    auto r = route_pedals({1.0f, 1.0f}, context);
    CHECK(!r.handbrake);
    CHECK_NEAR(r.game.throttle, 1.0f, 1e-6f);
    CHECK_NEAR(r.game.brake, 1.0f, 1e-6f);
    r = route_pedals({0.1f, 1.0f}, context); // resting on the throttle: just hold
    CHECK(r.handbrake);
    CHECK_NEAR(r.game.brake, 0.0f, 1e-6f);
    context.stalled = true;
    CHECK(route_pedals({1.0f, 1.0f}, context).handbrake);
}

TEST(brake_never_drives_a_car_rolling_the_wrong_way) {
    auto context = ctx(kNeutral, 1.0f, 3.0f);
    context.forward = -3.0f; // rolling back down a hill
    auto r = route_pedals({0.0f, 1.0f}, context);
    CHECK(r.handbrake);
    CHECK_NEAR(r.game.brake, 0.0f, 1e-6f); // the game's reverse input
    CHECK(!route_pedals({0.0f, 0.0f}, context).handbrake); // off the brake it rolls

    context = ctx(kReverse, 1.0f, 3.0f);
    context.forward = 3.0f;
    r = route_pedals({0.0f, 0.7f}, context);
    CHECK_NEAR(r.game.brake, 0.7f, 1e-6f);
    CHECK_NEAR(r.game.throttle, 0.0f, 1e-6f);
}

TEST(reverse_shows_its_lights_before_the_throttle) {
    CHECK_NEAR(route_pedals({0.0f, 0.0f}, ctx(kReverse, 1.0f, 0.0f)).game.brake, kReverseTouch, 1e-6f);
    CHECK_NEAR(route_pedals({0.0f, 0.0f}, ctx(kReverse, 1.0f, 0.0f, true)).game.brake, 0.0f, 1e-6f); // stalled
    CHECK_NEAR(route_pedals({0.0f, 0.0f}, ctx(kNeutral, 1.0f, 0.0f)).game.brake, 0.0f, 1e-6f);
}

TEST(free_rolling_leaves_the_pedals_alone_except_in_reverse) {
    auto roll = [](int gear, float forward, float throttle, float brake = 0.0f) {
        auto c = ctx(gear, 1.0f, std::fabs(forward));
        c.forward = forward;
        c.free_roll = true;
        return route_pedals({throttle, brake}, c);
    };
    for (const int gear : {static_cast<int>(kNeutral), 1, 2}) {
        for (const float forward : {-3.0f, -0.5f, 0.0f, 0.5f, 3.0f}) {
            CHECK_NEAR(roll(gear, forward, 0.0f).game.brake, 0.0f, 1e-6f); // no reversing lamps
            CHECK_NEAR(roll(gear, forward, 0.0f).game.throttle, 0.0f, 1e-6f);
            CHECK_NEAR(roll(gear, forward, 0.8f).game.throttle, 0.8f, 1e-6f);
            CHECK(!roll(gear, forward, 0.0f).handbrake);
        }
    }
    CHECK_NEAR(roll(kReverse, 0.0f, 0.0f).game.brake, kReverseTouch, 1e-6f);
    CHECK_NEAR(roll(kReverse, -4.0f, 0.0f).game.brake, kReverseTouch, 1e-6f);
    CHECK_NEAR(roll(kReverse, 1.0f, 0.0f).game.brake, 0.0f, 1e-6f);
    CHECK_NEAR(roll(kReverse, 1.0f, 0.8f).game.brake, 0.8f, 1e-6f);
    CHECK(roll(kNeutral, 0.0f, 0.0f, 1.0f).handbrake); // the brake still holds
    CHECK(roll(kNeutral, -2.0f, 0.0f, 1.0f).handbrake);
}

TEST(a_car_at_rest_with_the_clutch_open_gets_no_pedal) {
    for (const int gear : {kReverse, kNeutral, 1}) {
        auto c = ctx(gear, 1.0f, 0.0f);
        c.free_engine = c.free_roll = c.free_revs = c.at_rest = true;
        const auto gas = route_pedals({1.0f, 0.0f}, c);
        CHECK_NEAR(gas.game.throttle, 0.0f, 1e-9f);
        CHECK_NEAR(gas.game.brake, 0.0f, 1e-9f);
        CHECK(!gas.handbrake);
        CHECK_NEAR(route_pedals({0.0f, 0.0f}, c).game.brake, 0.0f, 1e-9f); // no touch in R
        c.at_rest = false; // on a hill, held by the brake
        const auto both = route_pedals({1.0f, 1.0f}, c);
        CHECK_NEAR(both.game.throttle, 0.0f, 1e-9f);
        CHECK_NEAR(both.game.brake, 0.0f, 1e-9f);
        CHECK(both.handbrake);
    }
}

TEST(the_gas_reaches_the_game_when_it_is_needed) {
    auto c = ctx(1, 1.0f, 0.0f);
    c.free_engine = c.free_roll = c.free_revs = c.at_rest = true;
    auto bites = c;
    bites.free_engine = false;
    CHECK_NEAR(route_pedals({1.0f, 0.0f}, bites).game.throttle, 1.0f, 1e-6f);
    auto game_revs = c; // the game works the revs from its pedal
    game_revs.free_revs = false;
    CHECK_NEAR(route_pedals({1.0f, 0.0f}, game_revs).game.throttle, 1.0f, 1e-6f);
    auto rolling = c;
    rolling.at_rest = false;
    rolling.speed = rolling.forward = 5.0f;
    CHECK_NEAR(route_pedals({1.0f, 0.0f}, rolling).game.throttle, 1.0f, 1e-6f);
    CHECK_NEAR(route_pedals({0.0f, 1.0f}, rolling).game.brake, 1.0f, 1e-6f);
}
