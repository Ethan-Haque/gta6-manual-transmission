#include "test.hpp"

#include "trans/clutch.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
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

namespace {
// An engine and a car joined by a clutch. The game's clutch bites unevenly, so several strengths are tried.
struct Rig {
    float engine{}, wheels{}, throttle{};
    float strength{60000.0f}; // rpm/s the clutch pulls the engine at full engagement
    SlipClutch clutch;
    SlipConfig config{};
    float used{};

    void step(float pedal, float dt) {
        used = clutch.update({pedal, engine, wheels, 6000.0f, dt}, config);
        const float pull = used * strength * dt;
        engine += (throttle > 0.0f ? 9000.0f * throttle : -3000.0f) * dt;
        const float gap = engine - wheels;
        const float moved = std::min(std::fabs(gap) / 1.05f, pull);
        engine -= gap > 0.0f ? moved : -moved;
        wheels += (gap > 0.0f ? moved : -moved) * 0.05f; // the car is much heavier
        engine = std::clamp(engine, 1000.0f, 6000.0f);
    }

    // Seconds from letting go of the pedal until engine and wheels turn together.
    float release(float dt, float ramp = 0.3f) {
        for (float t = 0.0f; t < 5.0f; t += dt) {
            step(std::min(1.0f, t / ramp), dt);
            if (clutch.locked()) return t;
        }
        return 99.0f;
    }
};
}

TEST(mismatched_revs_take_time_to_meet) {
    for (const float strength : {30000.0f, 60000.0f, 90000.0f}) {
        for (const float dt : {1.0f / 40.0f, 1.0f / 150.0f}) {
            Rig down{2000.0f, 4000.0f, 0.0f, strength};
            down.config.sync_time = 0.3f;
            const float drag = down.release(dt);
            CHECK(drag > 0.12f);
            CHECK(drag < 0.6f); // includes the pedal's own travel
            Rig up{4500.0f, 2500.0f, 0.0f, strength};
            up.config.sync_time = 0.3f;
            const float drop = up.release(dt);
            CHECK(drop > 0.1f);
            CHECK(drop < 0.6f);
            Rig quick{2000.0f, 4000.0f, 0.0f, strength}; // the default
            const float caught = quick.release(dt);
            CHECK(caught > 0.1f); // still no snap
            CHECK(caught <= drag);
        }
    }
}

TEST(matched_revs_lock_as_the_pedal_comes_up) {
    Rig rig{4050.0f, 4000.0f, 0.2f};
    CHECK(rig.release(1.0f / 150.0f) < 0.2f);
}

TEST(full_throttle_launch_always_locks) {
    for (const float strength : {15000.0f, 30000.0f, 90000.0f}) {
        Rig rig{6000.0f, 50.0f, 1.0f, strength};
        CHECK(rig.release(1.0f / 150.0f) < 2.0f);
    }
}

TEST(locked_clutch_holds_until_the_pedal_is_pressed) {
    Rig rig{4000.0f, 4000.0f, 0.5f};
    rig.release(1.0f / 150.0f);
    for (int i = 0; i < 100; ++i) rig.step(1.0f, 1.0f / 150.0f);
    CHECK_NEAR(rig.used, 1.0f, 1e-6f);
    // Torque slipping it with the pedal up is the game's business.
    CHECK_NEAR(rig.clutch.update({1.0f, 5800.0f, 4500.0f, 6000.0f, 0.007f}, {}), 1.0f, 1e-6f);
    CHECK_NEAR(rig.clutch.update({0.0f, 4000.0f, 4000.0f, 6000.0f, 0.007f}, {}), 0.0f, 1e-6f);
    CHECK(!rig.clutch.locked());
    CHECK(rig.clutch.update({1.0f, 2000.0f, 5000.0f, 6000.0f, 0.007f}, {}) < 0.5f); // slips again
}

TEST(slip_clutch_survives_bad_numbers) {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    SlipClutch clutch;
    CHECK_NEAR(clutch.update({nan, 1.0f, 1.0f, 6000.0f, 0.01f}, {}), 1.0f, 1e-6f);
    CHECK_NEAR(clutch.update({0.5f, nan, 1.0f, 6000.0f, 0.01f}, {}), 0.5f, 1e-6f);
    CHECK_NEAR(clutch.update({0.5f, 1.0f, 1.0f, 0.0f, 0.01f}, {}), 0.5f, 1e-6f);
    for (const float dt : {0.0f, -1.0f, nan}) {
        const float used = clutch.update({1.0f, 5000.0f, 1000.0f, 6000.0f, dt}, {});
        CHECK(used >= 0.0f);
        CHECK(used <= 1.0f);
    }
}

TEST(early_release_on_the_throttle_does_not_flare) {
    for (const float strength : {30000.0f, 60000.0f, 90000.0f}) {
        Rig rig{5500.0f, 4000.0f, 1.0f, strength};
        float top = 0.0f, t = 0.0f;
        for (; t < 1.0f && !rig.clutch.locked(); t += 0.008f) {
            rig.step(std::min(1.0f, 0.15f + t / 0.1f), 0.008f); // a clutch button let go
            top = std::max(top, rig.engine);
        }
        CHECK(top < 5900.0f);
        CHECK(t < 0.35f);
    }
}

TEST(flare_limit_only_holds_back_an_engine_above_the_wheels) {
    CHECK_NEAR(limit_flare(3000.0f, 3400.0f, 2000.0f, 100.0f), 3100.0f, 1e-3f);
    CHECK_NEAR(limit_flare(3000.0f, 2500.0f, 2000.0f, 100.0f), 2500.0f, 1e-3f);
    CHECK_NEAR(limit_flare(1500.0f, 1900.0f, 2000.0f, 100.0f), 1900.0f, 1e-3f); // catching up with the wheels
    CHECK_NEAR(limit_flare(1500.0f, 2400.0f, 2000.0f, 100.0f), 2100.0f, 1e-3f);
    CHECK_NEAR(limit_flare(3000.0f, 3400.0f, 2000.0f, 0.0f), 3400.0f, 1e-3f);
}

TEST(heavy_flywheel_only_resists_being_dragged_up) {
    CHECK_NEAR(dragged_up(2000.0f, 2300.0f, 5000.0f, 3.0f), 2100.0f, 1e-3f);
    CHECK_NEAR(dragged_up(2000.0f, 2300.0f, 5000.0f, 1.0f), 2300.0f, 1e-3f);
    CHECK_NEAR(dragged_up(5000.0f, 4700.0f, 3000.0f, 3.0f), 4700.0f, 1e-3f); // upshift
    CHECK_NEAR(dragged_up(5000.0f, 5100.0f, 3000.0f, 3.0f), 5100.0f, 1e-3f);
    CHECK_NEAR(dragged_up(2000.0f, 2300.0f, 5000.0f, std::numeric_limits<float>::quiet_NaN()), 2300.0f, 1e-3f);
}

// The numbers of a recorded car: at full engagement its clutch holds less than the engine makes.
TEST(weak_clutch_still_catches_at_full_throttle) {
    for (const float dt : {1.0f / 60.0f, 1.0f / 140.0f}) {
        SlipClutch clutch;
        float engine = 2200.0f, t = 0.0f, top = engine;
        const float wheels = 1790.0f;
        for (; t < 2.0f; t += dt) {
            const float used = clutch.update({std::min(1.0f, 0.15f + t / 0.1f), engine, wheels, 5200.0f, dt}, {});
            if (clutch.locked()) break;
            CHECK(used <= 2.5f);
            const float before = engine, gap = engine - wheels;
            const float limit = std::fabs(gap) * 0.13f / 9.5493f / dt + 370.0f;
            engine += (370.0f - std::copysign(std::min(used * 305.0f, limit), gap)) / 0.13f * 9.5493f * dt;
            engine = limit_flare(before, engine, wheels, (5200.0f - 850.0f) / 0.3f * dt);
            top = std::max(top, engine);
        }
        CHECK(t < 0.3f);
        std::printf("    %.0f steps/s: caught after %.2f s, revs 2200 -> %.0f\n", 1.0f / dt, t, top);
        CHECK(top < (dt < 0.01f ? 2900.0f : 3100.0f)); // the game runs about 140 steps/s; 60 only has to be sane
    }
}

TEST(clutch_is_never_stronger_than_the_games_when_pulling_away_or_locked) {
    SlipClutch clutch;
    for (int i = 0; i < 200; ++i) CHECK(clutch.update({1.0f, 4000.0f, 300.0f, 6000.0f, 0.008f}, {}) <= 1.0f);
    clutch.release();
    for (int i = 0; i < 200; ++i) clutch.update({1.0f, 4000.0f, 3000.0f, 6000.0f, 0.008f}, {});
    CHECK(!clutch.locked());
    CHECK_NEAR(clutch.update({1.0f, 4000.0f, 3000.0f, 6000.0f, 0.008f, true}, {}), 1.0f, 1e-6f);
    CHECK(clutch.locked()); // the game knows best
}

TEST(dead_engine_drags_harder_in_higher_gears) {
    CHECK_NEAR(dead_engine_clutch(1.0f), kDeadEngineGrip, 1e-6f);
    CHECK_NEAR(dead_engine_clutch(0.0f), 0.0f, 1e-6f); // pedal pressed: nothing drags
    CHECK_NEAR(dead_engine_clutch(1.0f, 2.0f), 2.0f * kDeadEngineGrip, 1e-6f);
    CHECK_NEAR(dead_engine_clutch(1.0f, 9.0f), kDeadEngineMost, 1e-6f);
    CHECK_NEAR(dead_engine_clutch(0.1f, 9.0f), 0.1f, 1e-6f);
    CHECK_NEAR(dead_engine_clutch(1.0f, std::numeric_limits<float>::quiet_NaN()), kDeadEngineGrip, 1e-6f);
}

TEST(a_stalled_car_rolls_out_and_is_then_held) {
    DeadHold hold;
    float speed = 0.8f, t = 0.0f;
    for (; !hold.update(1.0f, speed, 0.01f); t += 0.01f) speed -= 2.4f * 0.01f; // the lurch of a supercar
    CHECK(t > 0.2f);
    CHECK(t < 0.4f);
    CHECK(speed < 0.15f);
    CHECK(hold.update(1.0f, 0.6f, 0.01f));  // does not flicker
    CHECK(!hold.update(0.0f, 0.0f, 0.01f)); // clutch in: it may roll
    CHECK(hold.update(1.0f, 0.0f, 0.01f));
    CHECK(!hold.update(1.0f, 1.2f, 0.01f)); // pushed
    CHECK(!hold.update(1.0f, 0.9f, 0.01f));
}

TEST(a_stalled_car_does_not_glide_on) {
    DeadHold hold;
    float t = 0.0f;
    for (; t < 3.0f && !hold.update(1.0f, 0.5f, 0.01f); t += 0.01f) {}
    CHECK(t > 0.5f);
    CHECK(t < 1.0f);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK(!hold.update(1.0f, nan, 0.01f));
    CHECK(!hold.update(nan, 0.0f, 0.01f));
}

// Recorded in a drift in 4th: 6390 rpm, 25 below the wheels, and the game still slipped it.
TEST(met_speeds_keep_the_grip_until_the_game_holds_the_clutch) {
    SlipClutch clutch;
    const auto step = [&](float engine, bool slipping) {
        return clutch.update({1.0f, engine, 5000.0f, 7100.0f, 0.007f, !slipping, slipping}, {});
    };
    for (int i = 0; i < 20; ++i) step(6500.0f, true);
    // More than the engine makes, but not much: at 2.5 every upshift was a free boost.
    for (int i = 0; i < 20; ++i) CHECK(step(5050.0f, true) > 1.2f && step(5050.0f, true) < 1.4f);
    CHECK(clutch.joined());
    CHECK(!clutch.locked()); // no rev matching yet
    CHECK_NEAR(step(5000.0f, false), 1.0f, 1e-6f);
    CHECK(clutch.locked());
    CHECK_NEAR(step(5500.0f, true), 1.0f, 1e-6f); // later on it is the game's business
    clutch.meet(); // another model hands over
    CHECK(step(5050.0f, true) > 1.2f);
    clutch.lock(); // matched for the player
    CHECK(clutch.locked());
}

TEST(met_speeds_when_pulling_away_keep_the_games_strength) {
    SlipClutch clutch;
    clutch.meet();
    CHECK_NEAR(clutch.update({1.0f, 1000.0f, 990.0f, 7100.0f, 0.007f, false, true}, {}), 1.0f, 1e-6f);
    CHECK(clutch.locked());
    CHECK(clutch.update({1.0f, 3000.0f, 2990.0f, 7100.0f, 0.007f, false, true}, {}) > 1.2f); // and on, once it rolls
    CHECK(!clutch.locked());
}

// The '85 Futo in second at full gas, after a launch or a slide has handed over with the speeds together: recorded, the engine then got
// away to 7000 rpm and stayed there for up to 9 s, with wheels at 2000 that were allowed 15 % more than the road.
TEST(an_engine_that_gets_away_after_the_speeds_have_met_is_caught_again) {
    for (const float slide : {0.0f, 1.0f})
        for (const float dt : {1.0f / 60.0f, 1.0f / 140.0f}) {
            constexpr float kPeak = 355.0f, kInertia = 0.23f, kWheelInertia = 0.05f, kRpm = 9.5493f, kMax = 7100.0f;
            SlipClutch clutch;
            clutch.meet();
            float engine = 7000.0f, wheels = 2000.0f, road = 1750.0f, t = 0.0f;
            for (; t < 5.0f && engine - wheels > 0.03f * kMax; t += dt) {
                const float used = clutch.update({1.0f, engine, wheels, kMax, dt, false, true, road, slide}, {});
                const float torque = used * kFullClutch * kPeak;
                engine = std::min(engine + (330.0f - torque) / kInertia * kRpm * dt, 7000.0f);
                // The tyres push back harder up to 15 % slip, and then a little less.
                const float slip = (wheels - road) / road;
                const float tyres = 330.0f * std::clamp(slip / 0.15f, -1.0f, 1.0f) * (slip > 0.15f ? 0.8f : 1.0f);
                wheels = std::clamp(wheels + (torque - tyres) / kWheelInertia * kRpm * dt, road, std::max(engine, road));
                road += 250.0f * dt;
            }
            std::printf("    slide %.0f, %.0f steps/s: caught after %.2f s\n", slide, 1.0f / dt, t);
            CHECK(t < 1.5f);
        }
}

TEST(an_engine_that_is_still_being_started_barely_turns) {
    CHECK(barely_turns(0.0f, 800.0f));
    CHECK(barely_turns(std::numeric_limits<float>::quiet_NaN(), 800.0f));
    CHECK(!barely_turns(780.0f, 800.0f));
}

// The '85 sedan in third at full gas: 268 Nm, wheels at 1700 rpm. The game's engine step feels an engagement of 1 at most.
TEST(engine_feels_all_of_a_clutch_stronger_than_the_games) {
    const auto caught_after = [](bool felt) {
        SlipClutch clutch;
        const float peak = 268.0f, inertia = 0.15f, dt = 1.0f / 140.0f, wheels = 1700.0f;
        float engine = 3570.0f, t = 0.0f;
        for (; t < 2.0f; t += dt) {
            const float used = clutch.update({1.0f, engine, wheels, 4800.0f, dt}, {});
            if (clutch.joined()) break;
            float speed = engine / 9.5493f;
            speed += (240.0f - std::min(used, 1.0f) * kFullClutch * peak) / inertia * dt;
            if (felt) speed = held_back(speed, wheels / 9.5493f, used, peak, inertia, dt);
            engine = std::min(speed * 9.5493f, 4720.0f);
        }
        return t;
    };
    CHECK(caught_after(false) > 1.9f); // as recorded
    CHECK(caught_after(true) < 0.4f);
}

TEST(held_back_never_passes_the_wheels_and_leaves_a_normal_clutch_alone) {
    CHECK_NEAR(held_back(300.0f, 200.0f, 1.0f, 268.0f, 0.15f, 0.007f), 300.0f, 1e-3f);
    CHECK_NEAR(held_back(300.0f, 299.0f, 2.5f, 268.0f, 0.15f, 0.007f), 299.0f, 1e-3f);
    CHECK_NEAR(held_back(150.0f, 200.0f, 2.5f, 268.0f, 0.15f, 0.007f), 150.0f, 1e-3f); // dragged up: not its business
    CHECK_NEAR(held_back(300.0f, 200.0f, 2.5f, 268.0f, 0.0f, 0.007f), 300.0f, 1e-3f);
}
