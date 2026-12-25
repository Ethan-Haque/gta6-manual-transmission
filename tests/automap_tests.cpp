#include "test.hpp"

#include "re/automap.hpp"

#include <algorithm>
#include <cstring>
#include <random>

namespace {

// A simulated car on an automatic 5-speed box, with the real fields in component 5 and decoys
// scattered through the entity object.
struct SimCar {
    static constexpr float kBands[6] = {0, 10, 18, 26, 34, 44}; // top speed per gear, m/s
    int gear = 1, next_gear = 1;
    float shift_timer = -1.0f; // >=0 while shifting
    float speed = 0.0f, rpm = 0.2f, clutch = 1.0f;
    std::uint8_t frame_counter = 0;
    std::mt19937 rng{1234};

    float brake_input = 0.0f;
    void step(float dt, float throttle, float brake) {
        brake_input = brake;
        // Automatic box: up at rpm 0.9, down when the lower gear would be under 0.75.
        if (shift_timer < 0.0f) {
            if (gear < 5 && speed > 1.0f && rpm > 0.9f) { next_gear = gear + 1; shift_timer = 0.0f; }
            else if (gear > 1 && speed < kBands[gear - 1] * 0.55f) { next_gear = gear - 1; shift_timer = 0.0f; }
        }
        if (shift_timer >= 0.0f) {
            shift_timer += dt;
            clutch = shift_timer < 0.4f ? 0.2f : 1.0f;
            if (shift_timer >= 0.2f) gear = next_gear;
            if (shift_timer >= 0.4f) shift_timer = -1.0f;
        }
        const float accel = shift_timer >= 0.0f ? 0.0f : throttle * 3.0f;
        speed = std::max(0.0f, speed + (accel - brake * 6.0f - 0.2f) * dt);
        const float wheel = speed / kBands[gear];
        const float free = 0.2f + 0.8f * throttle;
        rpm = std::clamp(speed < 0.5f ? free : std::max(0.2f, wheel * clutch + free * (1 - clutch) * 0.3f), 0.0f, 1.0f);
        ++frame_counter;
    }

    re::Snapshot snapshot(float throttle) {
        re::Region entity{true, 0, 0x1000, std::vector<std::uint8_t>(256)};
        re::Region comp{false, 5, 0x2000, std::vector<std::uint8_t>(256)};
        auto f32 = [](re::Region& r, std::size_t off, float v) { std::memcpy(r.bytes.data() + off, &v, 4); };
        comp.bytes[0x10] = static_cast<std::uint8_t>(gear);
        comp.bytes[0x11] = static_cast<std::uint8_t>(next_gear);
        f32(comp, 0x20, rpm);
        f32(comp, 0x24, clutch);
        // the car's throttle, cut while shifting; braking is stored as -1, as in GTA 6
        f32(comp, 0x28, brake_input > 0.0f ? -1.0f : shift_timer >= 0.0f ? 0.0f : throttle);
        // decoys
        entity.bytes[0x00] = frame_counter;                     // counter
        entity.bytes[0x01] = 3;                                 // constant
        entity.bytes[0x50] = static_cast<std::uint8_t>(gear);   // a display copy of the gear
        entity.bytes[0x51] = static_cast<std::uint8_t>(std::uniform_int_distribution<int>(0, 2)(rng));
        f32(entity, 0x40, throttle);                            // throttle input copy
        f32(entity, 0x44, std::uniform_real_distribution<float>(0, 1)(rng)); // noise
        f32(entity, 0x48, speed);                               // speed, leaves the 0..1.6 range
        f32(entity, 0x4C, 1.0f);                                // constant 1.0 (clutch look-alike)
        return {entity, comp};
    }
};

void drive(SimCar& car, re::Automapper& map, float& t, float seconds, float throttle, float brake) {
    constexpr float dt = 1.0f / 30.0f;
    for (float end = t + seconds; t < end; t += dt) {
        car.step(dt, throttle, brake);
        map.sample(car.snapshot(throttle), t, car.speed, throttle);
    }
}

} // namespace

TEST(automap_finds_fields_in_a_simulated_drive) {
    SimCar car;
    re::Automapper map;
    map.start(car.snapshot(0));
    float t = 0;
    drive(car, map, t, 3, 0, 0);    // idle (no revving in place: that is a burnout in GTA 6)
    for (int lap = 0; lap < 2; ++lap) {
        drive(car, map, t, 14, 1, 0); // accelerate up through the box
        drive(car, map, t, 4, 0.3f, 0);
        drive(car, map, t, 8, 0, 0.6f); // brake to a stop
        drive(car, map, t, 2, 0, 0);
    }
    const auto r = map.result();
    std::printf("    sim: gear changes so far -> gear candidates alive %zu, rpm %zu, clutch %zu\n",
        r.progress.gear_candidates, r.progress.rpm_candidates, r.progress.clutch_candidates);
    CHECK(r.gear.has_value());
    if (r.gear) {
        const auto g = format_field_spec(r.gear->spec);
        CHECK(g == "c5+0x10:u8"); // the copy beside next_gear wins over the display copy
        CHECK(r.gear->score >= 0.7f);
    }
    CHECK(r.next_gear.has_value() && format_field_spec(r.next_gear->spec) == "c5+0x11:u8");
    // The real gear and its display copy are indistinguishable: both must be written.
    CHECK_EQ(r.gear_copies.size(), 1u);
    if (r.gear && r.gear_copies.size() == 1) {
        const auto both = format_field_spec(r.gear->spec) + " " + format_field_spec(r.gear_copies[0]);
        CHECK(both == "c5+0x10:u8 e+0x50:u8" || both == "e+0x50:u8 c5+0x10:u8");
    }
    CHECK(r.rpm.has_value() && format_field_spec(r.rpm->spec) == "c5+0x20:f32");
    CHECK(r.clutch.has_value() && format_field_spec(r.clutch->spec) == "c5+0x24:f32");
    CHECK(r.highest_gear_seen >= 4);
    // The input copy at e+0x40 matches the throttle exactly too; the car's own field wins
    // because it sits next to the gear.
    if (r.throttle) std::printf("    throttle pick %s score %.2f\n", format_field_spec(r.throttle->spec).c_str(), r.throttle->score);
    else std::printf("    throttle: none\n");
    CHECK(r.throttle.has_value() && format_field_spec(r.throttle->spec) == "c5+0x28:f32");
    CHECK(!r.clutch_inverted);
    CHECK(r.ready_to_apply);
    if (r.gear) std::printf("    gear %s score %.2f, changes %d, top seen %d\n",
        format_field_spec(r.gear->spec).c_str(), r.gear->score, r.gear->changes, r.highest_gear_seen);
}

TEST(automap_is_not_ready_without_driving) {
    SimCar car;
    re::Automapper map;
    map.start(car.snapshot(0));
    float t = 0;
    drive(car, map, t, 10, 0, 0);
    const auto r = map.result();
    CHECK(!r.gear.has_value());
    CHECK(!r.ready_to_apply);
    CHECK_EQ(r.progress.samples, 300u);
}

TEST(automap_finds_an_inverted_clutch) {
    SimCar car;
    re::Automapper map;
    auto snap = [&](float throttle) {
        auto s = car.snapshot(throttle);
        const float inverted = 1.0f - car.clutch; // 0 engaged, 0.8 during shifts
        std::memcpy(s[1].bytes.data() + 0x24, &inverted, 4);
        return s;
    };
    map.start(snap(0));
    constexpr float dt = 1.0f / 30.0f;
    float t = 0;
    auto run = [&](float seconds, float throttle, float brake) {
        for (float end = t + seconds; t < end; t += dt) {
            car.step(dt, throttle, brake);
            map.sample(snap(throttle), t, car.speed, throttle);
        }
    };
    run(3, 0, 0);
    for (int lap = 0; lap < 2; ++lap) { run(14, 1, 0); run(4, 0.3f, 0); run(8, 0, 0.6f); run(2, 0, 0); }
    const auto r = map.result();
    CHECK(r.clutch.has_value() && format_field_spec(r.clutch->spec) == "c5+0x24:f32");
    CHECK(r.clutch_inverted);
    CHECK(r.next_gear.has_value());
    if (r.next_gear) CHECK(!map.summarize_region(r.next_gear->spec).empty());
}

TEST(automap_does_not_call_a_slipping_clutch_the_rpm) {
    // GTA 6's box slips the clutch at idle (~0.3), which looks like an idling RPM. No real RPM
    // is present here, so nothing may be reported as one.
    SimCar car;
    re::Automapper map;
    auto snap = [&](float throttle) {
        auto s = car.snapshot(throttle);
        const float clutch = car.speed < 1.0f ? 0.3f : car.clutch, none = 0.0f;
        std::memcpy(s[1].bytes.data() + 0x24, &clutch, 4);
        std::memcpy(s[1].bytes.data() + 0x20, &none, 4);
        return s;
    };
    map.start(snap(0));
    constexpr float dt = 1.0f / 30.0f;
    float t = 0;
    auto run = [&](float seconds, float throttle, float brake) {
        for (float end = t + seconds; t < end; t += dt) {
            car.step(dt, throttle, brake);
            map.sample(snap(throttle), t, car.speed, throttle);
        }
    };
    run(3, 0, 0);
    for (int lap = 0; lap < 2; ++lap) { run(14, 1, 0); run(4, 0.3f, 0); run(8, 0, 0.6f); run(2, 0, 0); }
    const auto r = map.result();
    if (r.rpm) std::printf("    rpm pick %s score %.2f\n", format_field_spec(r.rpm->spec).c_str(), r.rpm->score);
    CHECK(!r.rpm.has_value() || format_field_spec(r.rpm->spec) != "c5+0x24:f32");
}
