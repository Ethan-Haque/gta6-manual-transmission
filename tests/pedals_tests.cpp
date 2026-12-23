#include "test.hpp"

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
