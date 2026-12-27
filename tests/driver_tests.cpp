#include "test.hpp"

#include "dev/driver.hpp"
#include "dev/virtual_pad.hpp"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

using namespace dev;

namespace {
constexpr float kDt = 1.0f / 60.0f;

Script script(const char* text) {
    std::string error;
    auto s = parse_script(text, error);
    if (!s) std::printf("  %s\n", error.c_str());
    CHECK(s.has_value());
    return s.value_or(Script{});
}

bool wrong(const char* text) {
    std::string error;
    return !parse_script(text, error) && !error.empty();
}

// What the game makes of the stick: nothing near the middle.
float wheel(float stick) { return std::copysign(std::max(0.0f, std::fabs(stick) - kStickDead) / (1.0f - kStickDead), stick); }

// A car on a plane that turns as its wheel is turned.
void roll(CarState& car, float steer, float speed, float dt) {
    car.speed = std::fabs(speed);
    const float turn = steer * 0.5f * speed / 2.8f * dt / (1.0f + car.speed / 20.0f);
    const float c = std::cos(turn), s = std::sin(turn);
    const float x = car.ahead_x * c + car.ahead_y * s, y = car.ahead_y * c - car.ahead_x * s;
    car.ahead_x = x;
    car.ahead_y = y;
    car.x += x * speed * dt;
    car.y += y * speed * dt;
}
} // namespace

TEST(script_reads_everything) {
    const auto s = script(
        "; a comment\r\nname pull\nplace straight\ncard off\ndevice keyboard\nhold nothing\n"
        "step launch: gear 1, clutch out, gas 0.6 until rpm > 6000 and speed < 30 max 6\n"
        "step back: gear R, revs 3000, brake 0.5, steer -0.25, handbrake on max 1.5 # wait\n");
    CHECK_EQ(s.name, std::string("pull"));
    CHECK_EQ(s.place, std::string("straight"));
    CHECK(s.keyboard);
    CHECK(s.quiet);
    CHECK(s.steering == Steering::None);
    CHECK_EQ(s.steps.size(), std::size_t{2});
    const auto& launch = s.steps[0];
    CHECK_EQ(*launch.gear, 1);
    CHECK_EQ(*launch.clutch, false);
    CHECK(launch.gas == Gas::Fixed);
    CHECK_NEAR(launch.gas_value, 0.6f, 1e-6f);
    CHECK_EQ(launch.until.size(), std::size_t{2});
    CHECK(launch.until[1].quantity == Quantity::Speed && launch.until[1].compare == Compare::Below);
    CHECK_NEAR(launch.max, 6.0f, 1e-6f);
    const auto& back = s.steps[1];
    CHECK_EQ(*back.gear, -1);
    CHECK(back.gas == Gas::Revs);
    CHECK_NEAR(*back.steer, -0.25f, 1e-6f);
    CHECK_EQ(*back.handbrake, true);
    CHECK(back.until.empty());
}

TEST(script_refuses_what_it_does_not_understand) {
    CHECK(wrong(""));
    CHECK(wrong("place straight"));
    CHECK(wrong("step a: gas 1"));                      // no longest time
    CHECK(wrong("step a: gas 2 max 1"));
    CHECK(wrong("step a: gas nan max 1"));
    CHECK(wrong("step a: gas 1, max 1"));               // an empty action
    CHECK(wrong("step a: up, down max 1"));
    CHECK(wrong("step a: gas 1 until rpm >= 3 max 1"));
    CHECK(wrong("step a: gas 1 max 500"));
    CHECK(wrong("place ../secret\nstep a: gas 1 max 1"));
    std::string error;
    CHECK(!parse_script("name a\nstep b: fly 1 max 1", error));
    CHECK(error.starts_with("line 2:"));
}

TEST(revs_can_be_a_share_of_the_engine) {
    Driver driver;
    CarState car;
    car.max_rpm = 8000;
    driver.start(script("step a: revs 50% until rpm > 45% max 5"), {}, car);
    car.rpm = 3500;
    CHECK(driver.update(kDt, car).gas > 0.0f);
    CHECK(driver.running());
    car.rpm = 3700;
    driver.update(kDt, car);
    CHECK(driver.state() == Driver::State::Finished);
    CHECK(wrong("step a: gas 1 until speed > 45% max 5"));
}

TEST(every_script_in_the_folder_is_understood) {
    int count = 0;
    for (const auto& file : std::filesystem::directory_iterator(MT_DRIVE_SCRIPTS)) {
        std::ifstream in(file.path());
        std::stringstream text;
        text << in.rdbuf();
        std::string error;
        const auto s = parse_script(text.str(), error);
        if (!s) std::printf("  %s, %s\n", file.path().filename().string().c_str(), error.c_str());
        CHECK(s && s->name == file.path().stem().string());
        ++count;
    }
    CHECK(count > 5);
}

TEST(path_needs_two_good_points) {
    CHECK_EQ(parse_path("0 0 10\n5.5 -2 12\n").size(), std::size_t{2});
    CHECK(parse_path("0 0 10\n").empty());
    CHECK(parse_path("0 0 10\n5 x 12\n").empty());
}

TEST(driver_steps_on_conditions_and_time) {
    Driver driver;
    CarState car;
    driver.start(script("step a: gas 0.5, clutch in until rpm > 3000 max 2\nstep b: gas 0, up max 0.5"), {}, car);
    auto c = driver.update(kDt, car);
    CHECK_NEAR(c.gas, 0.5f, 1e-6f);
    CHECK(c.clutch && !c.up);
    car.rpm = 3100;
    c = driver.update(kDt, car);
    CHECK_EQ(driver.step(), 1);
    CHECK(c.up && c.clutch); // the pedal stays as it was
    CHECK_NEAR(c.gas, 0.0f, 1e-6f);
    for (int i = 0; i < 10; ++i) c = driver.update(kDt, car);
    CHECK(!c.up); // only a tap
    for (int i = 0; i < 40; ++i) c = driver.update(kDt, car);
    CHECK(driver.state() == Driver::State::Finished);
    CHECK(!c.clutch); // everything let go
}

TEST(driver_fails_when_a_condition_is_not_met_in_time) {
    Driver driver;
    CarState car;
    driver.start(script("step a: gas 1 until speed > 20 max 1\nstep b: gas 1 max 1"), {}, car);
    Controls c;
    for (int i = 0; i < 70; ++i) c = driver.update(kDt, car);
    CHECK(driver.state() == Driver::State::Failed);
    CHECK_EQ(std::string(driver.step_name()), std::string("a"));
    CHECK_NEAR(c.gas, 0.0f, 1e-6f);
}

TEST(driver_shifts_until_the_gear_is_in) {
    Driver driver;
    CarState car;
    car.gear = 0;
    driver.start(script("step a: clutch in, gear 3 until gear = 3 max 5"), {}, car);
    bool before = false;
    int presses = 0;
    for (int i = 0; i < 300 && driver.running(); ++i) {
        const auto c = driver.update(kDt, car);
        if (c.up && !before) { ++presses; ++car.gear; }
        before = c.up;
        CHECK(!c.down);
    }
    CHECK(driver.state() == Driver::State::Finished);
    CHECK_EQ(presses, 3);
}

TEST(driver_holds_a_line_forwards_and_backwards) {
    for (const bool reverse : {false, true}) {
        Driver driver;
        CarState car;
        car.placed = true;
        car.gear = reverse ? -1 : 1;
        car.ahead_x = 0.6f; car.ahead_y = 0.8f;
        driver.start(script("step a: gas 1 max 60"), {}, car);
        car.x += 0.8f; car.y -= 0.6f; // 1 m to the right of the line
        for (int i = 0; i < 1200; ++i) roll(car, wheel(driver.update(kDt, car).steer), reverse ? -4.0f : 15.0f, kDt);
        CHECK_NEAR(car.x * 0.8f - car.y * 0.6f, 0.0f, 0.1f);
        CHECK_NEAR(car.ahead_x * 0.6f + car.ahead_y * 0.8f, 1.0f, 0.01f);
    }
}

TEST(driver_follows_a_path_to_its_end) {
    std::vector<PathPoint> path;
    for (int i = 0; i <= 157; ++i) path.push_back({60.0f - 60.0f * std::cos(i * 0.01f), 60.0f * std::sin(i * 0.01f), 10.0f});
    Driver driver;
    CarState car;
    car.placed = true;
    car.gear = 2;
    driver.start(script("follow bend\nstep a: speed path until done > 0.98 max 20"), path, car);
    float worst = 0.0f;
    while (driver.running()) {
        roll(car, wheel(driver.update(kDt, car).steer), 10.0f, kDt);
        worst = std::max(worst, std::fabs(std::hypot(car.x - 60.0f, car.y) - 60.0f));
    }
    CHECK(driver.state() == Driver::State::Finished);
    CHECK(worst < 1.5f);
}

TEST(driver_needs_a_path_to_follow_one) {
    Driver driver;
    CarState car;
    car.placed = true;
    driver.start(script("follow bend\nstep a: gas 1 max 1"), {}, car);
    CHECK(driver.state() == Driver::State::Failed);
}

TEST(driver_holds_a_speed) {
    Driver driver;
    CarState car;
    driver.start(script("step a: speed 20 max 100"), {}, car);
    float speed = 0.0f;
    for (int i = 0; i < 60 * 40; ++i) {
        car.speed = speed;
        const auto c = driver.update(kDt, car);
        speed = std::max(0.0f, speed + (c.gas * 5.0f - c.brake * 9.0f - 0.05f * speed) * kDt);
    }
    CHECK_NEAR(speed, 20.0f, 0.7f);
}

TEST(virtual_pad_replaces_the_real_one_until_it_is_touched) {
    VirtualPad pad;
    PadValues real;
    CHECK(!pad.apply(real, 0));
    pad.set({4, 0.1f, 0.9f, -0.5f}, 1000);
    CHECK(pad.apply(real, 1010));
    CHECK_EQ(real.buttons, 4u);
    CHECK_NEAR(real.stick, -0.5f, 1e-6f);
    PadValues resting{0, 0.0f, 0.05f, 0.1f}; // sticks are never quite still
    CHECK(pad.apply(resting, 1020));
    PadValues player{0, 0.0f, 0.0f, 0.8f};
    CHECK(!pad.apply(player, 1030));
    CHECK_NEAR(player.stick, 0.8f, 1e-6f);
    CHECK(pad.touched());
    PadValues after{};
    pad.set({4, 0, 1, 0}, 1040);
    CHECK(!pad.apply(after, 1041)); // not taken back
    pad.release();
    pad.set({4, 0, 1, 0}, 2000);
    CHECK(pad.apply(after, 2001)); // a new run
}

TEST(virtual_pad_lets_go_when_the_tick_stands_still) {
    VirtualPad pad;
    pad.set({4, 0.0f, 1.0f, 1.0f}, 1000);
    PadValues real;
    CHECK(pad.apply(real, 1000 + VirtualPad::kStaleMs + 1));
    CHECK_EQ(real.buttons, 0u);
    CHECK_NEAR(real.right, 0.0f, 1e-6f);
}

TEST(a_car_that_pulls_to_one_side_is_kept_in_its_lane_despite_the_dead_zone) {
    Driver driver;
    CarState car;
    car.placed = true;
    car.gear = 1;
    driver.start(script("step go: gas 1 max 60"), {}, car);
    float farthest = 0.0f;
    for (int i = 0; i < 1500; ++i) {
        roll(car, wheel(driver.update(kDt, car).steer) + 0.01f, 25.0f, kDt); // 0.01: the pull
        farthest = std::max(farthest, std::fabs(car.x));
    }
    CHECK(farthest < 0.5f);
}

TEST(a_crash_ends_the_drive_at_once) {
    Driver d;
    CarState car;
    car.speed = 14.8f;
    d.start(script("step pull: gas 1 max 5\n"), {}, car);
    d.update(kDt, car);
    CHECK(d.running());
    car.speed = 2.9f; // as recorded when a car stood in the lane
    const auto c = d.update(kDt, car);
    CHECK(d.state() == Driver::State::Crashed);
    CHECK_EQ(c.gas, 0.0f);
}

TEST(hard_braking_and_a_slow_frame_are_no_crash) {
    CHECK(!hit_something(20.0f, 20.0f - 12.0f * kDt, kDt)); // tyres
    CHECK(!hit_something(20.0f, 18.5f, 0.1f));              // the same through a hitch
    CHECK(hit_something(10.0f, 3.6f, kDt));
}

TEST(a_rev_match_can_be_missed_on_purpose) {
    std::string error;
    const auto script = dev::parse_script("name a\nstep one: gas match max 1\nstep two: gas match 88% max 1\n", error);
    CHECK(script.has_value());
    if (!script) return;
    CHECK(script->steps[1].gas == dev::Gas::Match);
    CHECK_NEAR(script->steps[0].gas_value, 1.0f, 1e-6f);
    CHECK_NEAR(script->steps[1].gas_value, 0.88f, 1e-6f);
    CHECK(!dev::parse_script("name a\nstep one: gas match 0.9 max 1\n", error));
    CHECK(!dev::parse_script("name a\nstep one: gas match 400% max 1\n", error));
}
