#include "test.hpp"

#include "trans/not_driven.hpp"

using namespace trans;

TEST(planes_helicopters_and_boats_are_left_to_the_game) {
    for (const int type : {14, 15, 16}) CHECK(left_to_game(type));
}

TEST(everything_on_land_and_the_unknown_is_not) {
    CHECK(!left_to_game(-1));
    for (int type = 0; type <= 13; ++type) CHECK(!left_to_game(type));
    for (const int type : {17, 18, 20, 28, 29}) CHECK(!left_to_game(type));
}
