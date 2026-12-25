#include "menu/lesson.hpp"
#include "test.hpp"

namespace {

// In gear the clutch follows the pedal; in neutral it is always open, so there the tests say what the pedal does.
struct Lesson : menu::Lesson {
    Tip update(float dt, Car car, const Config& c) {
        if (car.gear != 0) car.pedal = 1.0f - car.engagement;
        return menu::Lesson::update(dt, car, c);
    }
};

Lesson::Car neutral(float pedal, float speed = 0.0f) {
    Lesson::Car car{0, 0.0f, speed};
    car.pedal = pedal;
    return car;
}

Config keyboard() { Config c = default_config(); use_device(c, true); return c; }

bool has(const Lesson::Tip& t, const char* part) { return t.title.find(part) != std::string::npos; }
bool all(const Lesson::Tip& t) { return !t.lines.empty() && t.done == static_cast<int>(t.lines.size()); }

constexpr Lesson::Car kDriving{1, 1.0f, 3.0f, true, 0.5f};

// Has pulled away, and seen that it worked.
Lesson driving(const Config& c) {
    Lesson l;
    CHECK(all(l.update(0.1f, kDriving, c)));
    CHECK(has(l.update(2.0f, kDriving, c), "SHIFT UP"));
    return l;
}

} // namespace

TEST(lesson_list_stays_while_it_is_worked_through) {
    const Config c = keyboard();
    Lesson l;
    const auto first = l.update(0.1f, {}, c);
    CHECK(first.title == "LESSON  1 / 4   PULL AWAY");
    CHECK(first.lines == (std::vector<std::string>{"Hold [LSHIFT]", "Press [E] or [WHEEL_UP] for 1st gear", "Give some gas: [W]",
        "Stay on the gas, let go of [LSHIFT]"}));
    CHECK_EQ(first.done, 0);
    CHECK_EQ(l.update(0.1f, neutral(0.0f), c).done, 0); // the clutch is open in neutral, but nobody holds it
    int done = 0;
    for (const auto& car : {neutral(1.0f), Lesson::Car{1, 0.0f}, Lesson::Car{1, 0.0f, 0.0f, true, 0.5f}, kDriving}) {
        const auto tip = l.update(0.1f, car, c);
        CHECK_EQ(tip.done, ++done);
        CHECK(tip.lines == first.lines);
    }
}

TEST(lesson_shows_what_worked_before_the_next_step) {
    const Config c = keyboard();
    Lesson l;
    CHECK(all(l.update(0.1f, kDriving, c)));
    for (int i = 0; i < 18; ++i) { // the player shifts on meanwhile
        const auto tip = l.update(0.1f, {2, i % 2 ? 0.0f : 1.0f, 8.0f}, c);
        CHECK(has(tip, "PULL AWAY") && all(tip));
    }
    auto tip = l.update(0.3f, {2, 1.0f, 8.0f, true, 0.5f}, c);
    CHECK(tip.title == "LESSON  2 / 4   SHIFT UP");
    CHECK_EQ(tip.done, 1); // from the gear it is in now
    CHECK_EQ(l.update(0.1f, {2, 0.0f, 8.0f}, c).done, 2);
    CHECK_EQ(l.update(0.1f, {3, 0.0f, 8.0f}, c).done, 3);
    CHECK(all(l.update(0.1f, {3, 1.0f, 8.0f}, c)));
    tip = l.update(2.0f, {3, 1.0f, 8.0f, true, 0.5f}, c);
    CHECK(has(tip, "SHIFT DOWN"));
    CHECK_EQ(tip.done, 0);
    CHECK_EQ(l.update(0.1f, {3, 1.0f, 8.0f}, c).done, 1);
    CHECK_EQ(l.update(0.1f, {2, 0.0f, 8.0f}, c).done, 3);
    Lesson::Car matched{2, 0.0f, 8.0f, true, 0.5f};
    matched.matched = true;
    CHECK_EQ(l.update(0.1f, matched, c).done, 4);
    CHECK_EQ(l.update(0.1f, {2, 0.0f, 8.0f}, c).done, 4); // the revs may fall again
    CHECK(all(l.update(0.1f, {2, 1.0f, 8.0f}, c)));
    tip = l.update(2.0f, {2, 1.0f, 8.0f}, c);
    CHECK(tip.title == "LESSON  4 / 4   STOP");
    CHECK_EQ(l.update(0.1f, {2, 0.0f, 5.0f}, c).done, 1);
    tip = l.update(0.1f, {2, 0.0f, 0.0f}, c);
    CHECK_EQ(tip.done, 2);
    CHECK(tip.lines[2] == "Press [Z] for neutral (N)");
    CHECK_EQ(l.update(0.1f, neutral(1.0f), c).done, 3);
    CHECK(all(l.update(0.1f, neutral(0.0f), c)));
    tip = l.update(2.0f, neutral(0.0f), c);
    CHECK(tip.lines == std::vector<std::string>{"[F4]   Menu of this mod"});
    CHECK(tip.menu_told && !tip.finished);
    CHECK(l.update(15.0f, {}, c).finished);
}

TEST(lesson_starts_a_dead_engine_first) {
    const Config c = keyboard();
    Lesson l;
    auto tip = l.update(0.1f, {0, 0.0f, 0.0f, false}, c);
    CHECK(has(tip, "ENGINE OFF"));
    CHECK(tip.lines == std::vector<std::string>{"Press [X]"}); // in neutral
    tip = l.update(0.1f, {1, 1.0f, 0.0f, false}, c);
    CHECK(tip.lines.size() == 2 && tip.done == 0);
    CHECK_EQ(l.update(0.1f, {1, 0.0f, 0.0f, false}, c).done, 1);
    CHECK(l.update(0.1f, {1, 0.0f, 0.0f, true, 0.0f, true}, c).lines[0] == "Starting...");
    CHECK_EQ(l.update(0.1f, {1, 0.0f}, c).done, 2); // on with pulling away
    // Also while a completed step is shown.
    CHECK(all(l.update(0.1f, kDriving, c)));
    CHECK(has(l.update(0.1f, {1, 1.0f, 0.0f, false}, c), "ENGINE OFF"));
}

TEST(lesson_goes_back_to_shifting_up_when_there_is_nothing_below) {
    const Config c = keyboard();
    Lesson l = driving(c);
    CHECK(all(l.update(0.1f, {2, 1.0f, 8.0f}, c)));
    CHECK(has(l.update(2.0f, {1, 1.0f, 3.0f}, c), "SHIFT UP")); // stopped and pulled away again
}

TEST(lesson_without_a_clutch_or_stalling_is_shorter) {
    Config c = keyboard();
    c.gearbox.stalling = false;
    for (int i = 0; i < 2; ++i) {
        Lesson l;
        auto tip = l.update(0.1f, {1, 1.0f, 0.0f, true, 0.5f}, c);
        CHECK(has(tip, "1 / 3") && !all(tip)); // not moving yet
        CHECK(all(l.update(0.1f, kDriving, c)));
        CHECK(has(l.update(2.0f, kDriving, c), "SHIFT UP"));
        tip = l.update(0.1f, {2, 1.0f, 8.0f}, c);
        CHECK(all(tip));
        if (c.gearbox.auto_clutch) for (const auto& line : tip.lines) CHECK(line.find("LSHIFT") == std::string::npos);
        CHECK(has(l.update(2.0f, {2, 1.0f, 8.0f}, c), "SHIFT DOWN"));
        CHECK(all(l.update(0.1f, {1, 1.0f, 5.0f}, c)));
        CHECK(has(l.update(2.0f, {1, 1.0f, 5.0f}, c), "DONE"));
        c.gearbox.auto_clutch = true;
    }
}

TEST(lesson_gives_up_when_it_is_ignored) {
    const Config c = keyboard();
    Lesson l;
    CHECK(!l.update(55.0f, {}, c).finished);
    const auto over = l.update(6.0f, {}, c);
    CHECK(over.finished && over.lines.empty() && !over.menu_told);
    l.restart();
    CHECK(has(l.update(0.1f, {}, c), "1 / 4"));
}

TEST(lesson_names_the_players_own_keys) {
    Config c = default_config(); // the controller
    Lesson l;
    CHECK(l.update(0.1f, {}, c).lines[0] == "Hold [PAD_LB]");
    c.bindings.clutch = keys::parse_list("C");
    CHECK(l.update(0.1f, {}, c).lines[0] == "Hold [C]"); // nothing on the controller
}

TEST(lesson_has_the_weapon_wheel_on_a_controller) {
    const Config c = default_config();
    Lesson l;
    CHECK(has(l.update(0.1f, {}, c), "1 / 5"));
    for (const auto& car : {kDriving, Lesson::Car{2, 1.0f, 8.0f}, Lesson::Car{1, 1.0f, 5.0f}, neutral(0.0f)}) {
        CHECK(all(l.update(0.1f, car, c)));
        l.update(2.0f, car, c);
    }
    Lesson::Car car{1, 0.0f, 0.0f};
    auto tip = l.update(0.1f, car, c); // the clutch is still held: that is no weapon wheel
    CHECK(tip.title == "LESSON  5 / 5   WEAPON WHEEL" && tip.done == 0);
    CHECK(tip.lines[0] == "Hold [PAD_BACK]");
    car.layer = true;
    CHECK_EQ(l.update(0.1f, car, c).done, 1);
    car.weapons = true;
    CHECK_EQ(l.update(0.3f, car, c).done, 1);
    car.weapons = false; // a tap puts the weapon away instead
    CHECK_EQ(l.update(0.1f, car, c).done, 1);
    car.weapons = true;
    CHECK_EQ(l.update(0.3f, car, c).done, 1);
    CHECK(all(l.update(0.3f, car, c)));
    tip = l.update(2.0f, {}, c);
    CHECK(tip.info && tip.menu_told);
    CHECK(tip.lines.size() == 3 && tip.lines.back() == "[PAD_BACK] + [PAD_Y]   Menu of this mod");
}

TEST(lesson_shifts_down_to_neutral_without_a_button_for_it) {
    const Config c = default_config(); // the controller has none
    Lesson l;
    for (const auto& car : {kDriving, Lesson::Car{2, 1.0f, 8.0f}, Lesson::Car{1, 1.0f, 5.0f}}) {
        l.update(0.1f, car, c);
        l.update(2.0f, car, c);
    }
    auto tip = l.update(0.1f, {1, 0.0f, 0.0f}, c);
    CHECK(has(tip, "STOP") && tip.done == 2);
    CHECK(tip.lines[2] == "Press [PAD_X] until the gauge shows N");
    tip = l.update(0.1f, {-1, 0.0f, 0.0f}, c); // one too many
    CHECK(tip.done == 2 && tip.lines[2] == "Press [PAD_B] for neutral (N)");
    CHECK(all(l.update(0.1f, neutral(0.0f), c)));
}
