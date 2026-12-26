#include "test.hpp"

#include "trans/car_catalog.hpp"
#include "trans/gear_set.hpp"

#include <limits>

using namespace trans;

namespace {
CarFacts facts(int type, float rpm, float torque, int gears) { return {0, type, rpm, torque, gears, false}; }
} // namespace

TEST(the_catalogue_is_sorted_and_every_car_can_be_found) {
    std::size_t count = 0;
    const auto* list = cars(count);
    CHECK(count > 150);
    for (std::size_t i = 0; i < count; ++i) {
        if (i > 0) CHECK(list[i - 1].model < list[i].model); // also: none twice
        CHECK(find_car(list[i].model) == &list[i]);
        CHECK(list[i].kind != Kind::Electric);
        CHECK(list[i].redline == 0 || (list[i].redline >= 3000 && list[i].redline <= 12000 && list[i].redline % 100 == 0));
        CHECK(list[i].gears == 0 || real_steps(list[i].kind, list[i].gears));
    }
    CHECK(!find_car(0));
    CHECK(!find_car(1));
    CHECK(!find_car(~0ull));
}

TEST(known_cars_are_like_the_real_ones) {
    auto futo = facts(6, 7100.0f, 147.0f, 5);
    futo.model = 0x4C4015FEB328AF2C;
    CHECK(character_of(futo).kind == Kind::LightClassic);
    CHECK_EQ(character_of(futo).gears, 5);
    CHECK(character_of(futo).known);
    auto gauntlet = facts(4, 5250.0f, 457.0f, 3);
    gauntlet.model = 0x89A0FB6C8537830E;
    CHECK(character_of(gauntlet).kind == Kind::OldMuscle);
    CHECK_EQ(character_of(gauntlet).gears, 4);
}

TEST(the_numbers_decide_for_unknown_cars) {
    CHECK(character_of(facts(0, 6200.0f, 180.0f, 5)).kind == Kind::Economy);
    CHECK(character_of(facts(1, 4800.0f, 268.0f, 4)).kind == Kind::OldSedan);
    CHECK(character_of(facts(4, 5250.0f, 457.0f, 3)).kind == Kind::OldMuscle);
    CHECK(character_of(facts(7, 8500.0f, 475.0f, 7)).kind == Kind::Supercar);
    CHECK(character_of(facts(8, 13750.0f, 55.0f, 6)).kind == Kind::Superbike);
    CHECK(character_of(facts(8, 6000.0f, 97.0f, 4)).kind == Kind::Cruiser);
    CHECK(character_of(facts(20, 2200.0f, 1868.0f, 6)).kind == Kind::Truck);
    CHECK(character_of(facts(29, 3200.0f, 700.0f, 6)).kind == Kind::Truck); // a diesel, whatever it is called
    CHECK(character_of(facts(-1, 0.0f, 0.0f, 0)).kind == Kind::Economy);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK(character_of(facts(-1, nan, nan, 0)).kind == Kind::Economy);
}

TEST(one_gear_is_never_shifted) {
    auto car = facts(6, 6500.0f, 43.0f, 1);
    car.model = 0x4C4015FEB328AF2C; // also for a known car
    CHECK(character_of(car).kind == Kind::Electric);
    CHECK_EQ(character_of(car).gears, 0);
}

TEST(old_levers_are_slower_than_new_ones) {
    CHECK(character(Kind::Superbike).lever < character(Kind::Sports).lever);
    CHECK(character(Kind::Sports).lever < character(Kind::OldMuscle).lever);
    CHECK(character(Kind::OldMuscle).lever < character(Kind::Truck).lever);
}
