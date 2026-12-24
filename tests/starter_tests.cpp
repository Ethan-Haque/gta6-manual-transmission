#include "test.hpp"

#include "trans/starter.hpp"

using trans::Starter;

TEST(starter_cranks_until_the_engine_idles) {
    Starter s;
    CHECK(s.update(0.0f, 650.0f, 0.1f) == Starter::Result::None);
    s.begin();
    for (int i = 0; i < 8; ++i) CHECK(s.update(0.0f, 650.0f, 0.1f) == Starter::Result::None);
    CHECK(s.cranking());
    CHECK(s.update(650.0f, 650.0f, 0.1f) == Starter::Result::Running);
    CHECK(!s.cranking());
}

TEST(starter_asks_again_and_gives_up_in_the_end) {
    Starter s;
    s.begin();
    int again = 0, gave_up = 0;
    for (int i = 0; i < 100; ++i) {
        const auto result = s.update(0.0f, 650.0f, 0.1f);
        again += result == Starter::Result::Again;
        gave_up += result == Starter::Result::GaveUp;
    }
    CHECK_EQ(again, 3);
    CHECK_EQ(gave_up, 1);
    CHECK(!s.cranking());
    s.begin(); // and starts afresh
    CHECK(s.cranking() && s.time() < 0.01f);
}
