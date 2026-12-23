#include "test.hpp"

#include "trans/clutch.hpp"

#include <limits>

using namespace trans;

TEST(pedal_up_leaves_the_games_clutch_alone) {
    const auto c = limit_clutch({0.4f, 0.6f, 1.0f}, 1.0f);
    CHECK_NEAR(c.raw, 0.4f, 1e-6f);
    CHECK_NEAR(c.smooth, 0.6f, 1e-6f);
    CHECK_NEAR(c.target, 1.0f, 1e-6f);
    CHECK_NEAR(limit_clutch({0.4f, 0.6f, 1.0f}, std::numeric_limits<float>::quiet_NaN()).smooth, 0.6f, 1e-6f);
}

TEST(pedal_down_opens_the_clutch_fully) {
    const auto c = limit_clutch({1.0f, 1.0f, 1.0f}, 0.0f);
    CHECK_NEAR(c.raw, 0.0f, 1e-6f);
    CHECK_NEAR(c.smooth, 0.0f, 1e-6f);
    CHECK_NEAR(c.target, 0.0f, 1e-6f);
    CHECK_NEAR(limit_clutch({1.0f, 1.0f, 1.0f}, -3.0f).smooth, 0.0f, 1e-6f);
}

TEST(half_pedal_caps_but_never_closes_the_clutch) {
    CHECK_NEAR(limit_clutch({1.0f, 1.0f, 1.0f}, 0.5f).smooth, 0.5f, 1e-6f);
    const auto open = limit_clutch({0.1f, 0.2f, 0.0f}, 0.5f); // the game holds it further open
    CHECK_NEAR(open.raw, 0.1f, 1e-6f);
    CHECK_NEAR(open.smooth, 0.2f, 1e-6f);
    CHECK_NEAR(open.target, 0.2f, 1e-6f);
}

TEST(direct_clutch_follows_the_pedal_whatever_the_game_wants) {
    const auto closed = direct_clutch({0.1f, 0.2f, 0.0f}, 1.0f); // the game was slipping it
    CHECK_NEAR(closed.raw, 1.0f, 1e-6f);
    CHECK_NEAR(closed.smooth, 1.0f, 1e-6f);
    CHECK_NEAR(closed.target, 1.0f, 1e-6f);
    CHECK_NEAR(direct_clutch({1.0f, 1.0f, 1.0f}, 0.0f).smooth, 0.0f, 1e-6f);
    CHECK_NEAR(direct_clutch({0.4f, 0.6f, 1.0f}, 7.0f).smooth, 1.0f, 1e-6f);
    CHECK_NEAR(direct_clutch({0.4f, 0.6f, 1.0f}, std::numeric_limits<float>::quiet_NaN()).smooth, 0.6f, 1e-6f);
}
