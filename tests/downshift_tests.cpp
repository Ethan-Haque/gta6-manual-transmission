#include "test.hpp"

#include "trans/downshift.hpp"

#include <cstdio>
#include <limits>

using namespace trans;

namespace {

struct Shift {
    float time{99.0f};   // until engine and wheels turn together
    float after{99.0f};  // the same, from the pedal being fully up
    float impulse{};     // on the car: engagement x seconds, positive pushes
    float top{};         // highest revs
    float miss{};
    int judged{};
};

// Lets the clutch out like a released button, over 0.1 s.
Shift let_out(float engine, float wheels, float throttle, float dt, const DownshiftConfig& config = {}) {
    DownshiftEngine model;
    Shift s;
    float rpm = engine;
    for (float t = dt; t < 5.0f; t += dt) {
        const float pedal = std::min(1.0f, 0.15f + 0.85f * t / 0.1f);
        const auto out = model.update({pedal, throttle, rpm, wheels, 850.0f, 6400.0f, dt}, config);
        if (out.judged) { ++s.judged; s.miss = out.miss; }
        if (out.met) { s.time = t; s.after = t - 0.1f; break; }
        CHECK(out.active);
        CHECK(out.engagement >= 0.0f && out.engagement <= 2.5f);
        rpm = out.rpm;
        s.top = std::max(s.top, rpm);
        s.impulse += (rpm > wheels ? out.engagement : -out.engagement) * dt;
    }
    return s;
}

constexpr float kSteps[]{1.0f / 60.0f, 1.0f / 140.0f};

} // namespace

TEST(downshift_without_gas_is_dragged_up_and_brakes_the_car) {
    for (const float dt : kSteps) {
        const auto s = let_out(1500.0f, 3500.0f, 0.0f, dt);
        std::printf("    no gas: %.2f s, impulse %.3f\n", s.time, s.impulse);
        CHECK(s.time > 0.3f);
        CHECK(s.time < 0.6f);
        CHECK(s.impulse < -0.2f);
        CHECK_EQ(s.judged, 1);
        CHECK(s.miss < -kCleanMatch * 6400.0f);
        CHECK(let_out(850.0f, 6000.0f, 0.0f, dt).time < 1.2f); // even the worst miss ends
    }
}

TEST(matched_downshift_goes_in_at_once_without_a_jolt) {
    for (const float dt : kSteps) {
        const auto missed = let_out(1500.0f, 3500.0f, 0.0f, dt);
        for (const float engine : {3300.0f, 3500.0f, 3700.0f}) {
            const auto s = let_out(engine, 3500.0f, 0.0f, dt);
            CHECK(s.after < 0.1f);
            CHECK(std::fabs(s.impulse) * 5.0f < std::fabs(missed.impulse));
            CHECK(std::fabs(s.miss) < kCleanMatch * 6400.0f);
        }
    }
}

TEST(too_much_blip_pushes_the_car) {
    for (const float dt : kSteps) {
        const auto s = let_out(5000.0f, 3500.0f, 0.0f, dt);
        CHECK(s.impulse > 0.05f);
        CHECK(s.miss > kCleanMatch * 6400.0f);
        CHECK(s.time < 0.6f);
    }
}

TEST(too_many_revs_cost_as_much_as_too_few_but_a_near_match_is_forgiven) {
    const auto low = let_out(2000.0f, 3500.0f, 0.0f, kSteps[1]);
    const auto high = let_out(5000.0f, 3500.0f, 0.0f, kSteps[1]);
    CHECK(high.impulse > -0.7f * low.impulse);
    const auto near = let_out(3950.0f, 3500.0f, 0.0f, kSteps[1]); // within the good match
    CHECK(near.miss < kCleanMatch * 6400.0f);
    CHECK(near.impulse * 5.0f < high.impulse);
}

TEST(pulling_away_with_revs_is_not_judged) {
    CHECK_EQ(let_out(5300.0f, 950.0f, 0.7f, kSteps[1]).judged, 0);
}

TEST(gas_while_the_clutch_comes_in_sends_the_revs_over_but_it_still_catches) {
    for (const float dt : kSteps) {
        for (const float engine : {2500.0f, 3500.0f, 4500.0f}) {
            const auto s = let_out(engine, 3500.0f, 1.0f, dt);
            std::printf("    gas from %.0f: up to %.0f, caught after %.2f s\n", engine, s.top, s.time);
            CHECK(s.top > 3800.0f);
            CHECK(s.after < 0.8f);
        }
    }
}

TEST(a_late_blip_softens_a_missed_downshift) {
    const auto none = let_out(1500.0f, 3500.0f, 0.0f, kSteps[1]);
    const auto some = let_out(1500.0f, 3500.0f, 0.5f, kSteps[1]);
    CHECK(std::fabs(some.impulse) < std::fabs(none.impulse));
}

TEST(downshift_settings_do_what_they_say) {
    DownshiftConfig slow, soft;
    slow.time = 0.8f;
    soft.kick = 1.0f;
    const auto normal = let_out(1500.0f, 3500.0f, 0.0f, kSteps[1]);
    CHECK(let_out(1500.0f, 3500.0f, 0.0f, kSteps[1], slow).time > normal.time + 0.05f);
    CHECK_NEAR(let_out(1500.0f, 3500.0f, 0.0f, kSteps[1], soft).impulse, normal.impulse / 2.5f, 0.01f);
}

TEST(too_low_a_gear_for_the_speed_ends_at_the_limiter) {
    CHECK(let_out(3000.0f, 6900.0f, 0.0f, kSteps[1]).time < 1.0f); // a little over is forgiven
    DownshiftConfig config;
    config.stalling = false;
    const auto s = let_out(3000.0f, 8000.0f, 0.0f, kSteps[1], config); // far over, but the engine cannot die
    CHECK(s.time < 1.5f);
    CHECK(s.top <= 6400.0f);
}

TEST(pressing_the_clutch_again_frees_the_engine) {
    DownshiftEngine model;
    for (int i = 0; i < 10; ++i) CHECK(model.update({0.7f, 0.0f, 1500.0f, 3500.0f, 850.0f, 6400.0f, 0.007f}, {}).active);
    const auto out = model.update({0.0f, 0.0f, 1500.0f, 3500.0f, 850.0f, 6400.0f, 0.007f}, {});
    CHECK(!out.active);
    CHECK(!out.met);
    // Taken over anew, at the revs the pedal has made meanwhile.
    CHECK(model.update({0.3f, 0.0f, 3000.0f, 3500.0f, 850.0f, 6400.0f, 0.007f}, {}).rpm >= 3000.0f);
}

TEST(downshift_survives_bad_numbers) {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    DownshiftEngine model;
    CHECK(!model.update({nan, 0.0f, 1500.0f, 3500.0f, 850.0f, 6400.0f, 0.007f}, {}).active);
    CHECK(!model.update({1.0f, 0.0f, nan, 3500.0f, 850.0f, 6400.0f, 0.007f}, {}).active);
    CHECK(!model.update({1.0f, 0.0f, 1500.0f, 3500.0f, 850.0f, 6400.0f, nan}, {}).active);
    CHECK(!model.update({1.0f, 0.0f, 1500.0f, 3500.0f, 0.0f, 0.0f, 0.007f}, {}).active);
    const auto out = model.update({1.0f, 0.0f, 1500.0f, 3500.0f, 850.0f, 6400.0f, 0.0f}, {});
    CHECK(std::isfinite(out.engagement) && std::isfinite(out.rpm));
}

TEST(money_shift_locks_the_wheels_and_kills_the_engine) {
    for (const float dt : kSteps) {
        DownshiftEngine model;
        int shifts = 0;
        float locked = 0.0f, t = dt;
        bool died = false;
        for (; t < 2.0f && !died; t += dt) {
            const float pedal = std::min(1.0f, 0.15f + 0.85f * t / 0.1f);
            // The locked wheels stop asking for revs, which must not end it.
            const auto out = model.update({pedal, 1.0f, 3000.0f, shifts ? 0.0f : 9000.0f, 850.0f, 6400.0f, dt}, {});
            CHECK(out.active);
            CHECK(!out.met);
            shifts += out.money_shift;
            died = out.died;
            if (out.engagement > 2.0f) locked += dt;
        }
        CHECK(died);
        CHECK_EQ(shifts, 1);
        CHECK(locked > 0.2f);
        CHECK(t > 0.3f && t < 0.6f);
    }
}

TEST(pressing_the_clutch_in_time_saves_a_money_shift) {
    DownshiftEngine model;
    for (int i = 0; i < 20; ++i) CHECK(!model.update({1.0f, 0.0f, 3000.0f, 9000.0f, 850.0f, 6400.0f, 0.007f}, {}).died);
    CHECK(model.locking());
    const auto out = model.update({0.0f, 0.0f, 3000.0f, 9000.0f, 850.0f, 6400.0f, 0.007f}, {});
    CHECK(!out.active && !out.died);
    CHECK(!model.locking());
}

TEST(upshifts_are_judged_once_when_the_clutch_is_halfway_in) {
    UpshiftJudge judge;
    CHECK(!judge.update(1.0f, 0.15f, 5000.0f, 4000.0f, 850.0f)); // no upshift
    judge.arm();
    CHECK(!judge.update(0.4f, 0.15f, 5000.0f, 4000.0f, 850.0f));
    const auto miss = judge.update(0.7f, 0.15f, 5000.0f, 4000.0f, 850.0f);
    CHECK(miss && std::fabs(*miss - 1000.0f) < 0.1f);
    CHECK(!judge.update(1.0f, 0.15f, 5000.0f, 4000.0f, 850.0f));
    judge.arm();
    CHECK(!judge.update(1.0f, 0.15f, 3000.0f, 900.0f, 850.0f)); // pulling away in second
}

TEST(a_gear_counts_once_the_pedal_is_up_even_if_the_clutch_slips) {
    CHECK(gear_taken(true, false, 0.7f, 3000.0f, 4800.0f));
    CHECK(gear_taken(false, true, 1.0f, 2500.0f, 4800.0f)); // third at full gas, engine at 4700
    CHECK(!gear_taken(false, true, 0.5f, 2500.0f, 4800.0f));
    CHECK(!gear_taken(false, false, 1.0f, 2500.0f, 4800.0f)); // a launch or downshift still under way
    CHECK(!gear_taken(true, true, 1.0f, 6400.0f, 4800.0f)); // a money shift
}

// Recorded in the '85 Futo, second to first at 5.7 m/s and full gas: 6200 to 7070 rpm for 0.6 s, with wheels at 2100, until the player gave up.
TEST(full_gas_into_a_lower_gear_catches_by_spinning_the_wheels) {
    const auto caught = [](float throttle, float engine, float dt) {
        DownshiftConfig config;
        config.time = 0.55f;
        config.kick = 3.5f;
        DownshiftEngine model;
        float rpm = engine, wheels = 1870.0f;
        const float road = 1870.0f;
        for (float t = 0.0f; t < 3.0f; t += dt) {
            const auto out = model.update({std::min(1.0f, 0.15f + 0.85f * t / 0.1f), throttle, rpm, wheels, 800.0f, 7100.0f, dt, road, wheels}, config);
            if (out.met) return t - 0.1f;
            if (!out.active) continue;
            rpm = out.rpm;
            const float tyres = 200.0f * std::clamp((wheels - road) / (0.12f * road), -1.0f, 1.0f);
            const float push = std::copysign(out.engagement * 0.85f * 362.0f, rpm - wheels);
            wheels = std::clamp(wheels + (push - tyres) / 0.05f * 9.5493f * dt, 0.0f, std::max(rpm, road));
        }
        return 99.0f;
    };
    for (const float dt : kSteps) {
        const float full = caught(1.0f, 6300.0f, dt), none = caught(0.0f, 6300.0f, dt);
        std::printf("    full gas: %.2f s after the pedal, none: %.2f s\n", full, none);
        CHECK(full < 0.35f);
        CHECK(none < 0.6f);
    }
}
