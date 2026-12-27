#include "hud/look.hpp"
#include "hud/motion.hpp"
#include "test.hpp"

namespace {

motion::Marker shown_at(float revs, float dt) {
    motion::Marker m;
    for (float t = 0.0f; t < 0.5f; t += dt) m.update(revs, false, dt);
    return m;
}

} // namespace

TEST(marker_appears_where_it_belongs) {
    motion::Marker m = shown_at(0.3f, 0.016f);
    for (int i = 0; i < 60; ++i) m.update(-1.0f, false, 0.016f);
    CHECK_EQ(m.shown, 0.0f);
    m.update(0.8f, false, 0.016f); // not on its way from where it was
    CHECK_NEAR(m.place.at, 0.8f, 1e-5f);
    CHECK(m.shown > 0.0f && m.shown < 0.3f);
}

TEST(marker_glides_to_another_gear) {
    for (const float dt : {1.0f / 30.0f, 1.0f / 60.0f, 1.0f / 144.0f}) {
        auto m = shown_at(0.5f, dt);
        float before = m.place.at, time = 0.0f;
        while (time < 0.2f) {
            m.update(0.8f, false, dt);
            time += dt;
            CHECK(m.place.at >= before - 1e-5f); // never back
            CHECK(m.place.at - before < 0.3f * 14.0f * dt); // no jump
            CHECK(m.place.at < 0.8f + 1e-3f);    // nor past it
            before = m.place.at;
        }
        CHECK_NEAR(m.place.at, 0.8f, 0.01f);
    }
}

TEST(marker_moves_alike_at_every_frame_rate) {
    auto slow = shown_at(0.5f, 0.02f), fast = slow;
    for (int i = 0; i < 4; ++i) slow.update(0.8f, true, 0.02f);
    for (int i = 0; i < 16; ++i) fast.update(0.8f, true, 0.005f);
    CHECK_NEAR(slow.place.at, fast.place.at, 0.005f);
    CHECK_NEAR(slow.filled, fast.filled, 1e-3f);
}

TEST(marker_does_not_blink_when_the_target_is_gone_for_a_moment) {
    auto m = shown_at(0.5f, 0.016f);
    for (int i = 0; i < 40; ++i) {
        m.update(i % 5 == 0 ? 0.5f : -1.0f, false, 0.016f);
        CHECK_EQ(m.shown, 1.0f);
    }
    for (int i = 0; i < 30; ++i) m.update(-1.0f, false, 0.016f);
    CHECK_EQ(m.shown, 0.0f);
}

TEST(spring_survives_a_long_frame) {
    motion::Spring s;
    s.update(1.0f, 34.0f, 0.62f, 2.0f);
    CHECK_NEAR(s.at, 1.0f, 0.01f);
    float highest = 0.0f;
    s.put(0.0f);
    for (int i = 0; i < 60; ++i) { s.update(1.0f, 34.0f, 0.62f, 0.016f); highest = std::max(highest, s.at); }
    CHECK(highest > 1.02f && highest < 1.12f); // a needle swings a little
}

TEST(gauge_look_follows_the_vehicle) {
    using gauge::auto_look;
    // As logged in the game: class, highest revs, no reverse.
    CHECK(auto_look(1, 6700.0f, false) == GaugeLook::Modern);
    CHECK(auto_look(2, 6000.0f, false) == GaugeLook::Offroad);
    CHECK(auto_look(3, 7500.0f, false) == GaugeLook::Modern);
    CHECK(auto_look(6, 7100.0f, false) == GaugeLook::Sport);
    CHECK(auto_look(8, 6000.0f, true) == GaugeLook::Bike);
    CHECK(auto_look(11, 2600.0f, false) == GaugeLook::Truck);
    CHECK(auto_look(12, 6800.0f, false) == GaugeLook::Modern); // a van
    CHECK(auto_look(12, 3200.0f, false) == GaugeLook::Truck);  // and a diesel one
    CHECK(auto_look(20, 2200.0f, false) == GaugeLook::Truck);
    CHECK(auto_look(29, 6000.0f, false) == GaugeLook::Modern);
    // The gears tell how old it is.
    CHECK(auto_look(29, 5000.0f, false, 3) == GaugeLook::Eighties);
    CHECK(auto_look(29, 6000.0f, false, 4) == GaugeLook::Eighties);
    CHECK(auto_look(1, 6700.0f, false, 5) == GaugeLook::Nineties);
    CHECK(auto_look(12, 5500.0f, false, 5) == GaugeLook::Nineties);
    CHECK(auto_look(29, 6400.0f, false, 7) == GaugeLook::Modern);
    CHECK(auto_look(3, 7500.0f, false, 8) == GaugeLook::Modern);
    CHECK(auto_look(6, 7100.0f, false, 6) == GaugeLook::Sport);
    CHECK(auto_look(6, 6500.0f, false, 5) == GaugeLook::Nineties);
    // But a kind with its own gauge keeps it at any age.
    CHECK(auto_look(2, 5000.0f, false, 4) == GaugeLook::Offroad);
    CHECK(auto_look(4, 5500.0f, false, 4) == GaugeLook::Muscle);
    CHECK(auto_look(8, 6000.0f, true, 4) == GaugeLook::Bike);
    CHECK(auto_look(20, 3200.0f, false, 4) == GaugeLook::Truck);
    // Not driven yet.
    CHECK(auto_look(4, 6000.0f, false) == GaugeLook::Muscle);
    CHECK(auto_look(5, 6500.0f, false) == GaugeLook::Classic);
    CHECK(auto_look(7, 8700.0f, false) == GaugeLook::Sport);
    CHECK(auto_look(9, 5000.0f, false) == GaugeLook::Offroad);
    // Without the class the engine decides, and without both it is an ordinary car.
    CHECK(auto_look(-1, 6000.0f, true) == GaugeLook::Bike);
    CHECK(auto_look(-1, 2200.0f, false) == GaugeLook::Truck);
    CHECK(auto_look(-1, 7200.0f, false) == GaugeLook::Modern);
    CHECK(auto_look(-1, 8700.0f, false) == GaugeLook::Sport);
    CHECK(auto_look(-1, -1.0f, true) == GaugeLook::Modern);
    // Race and Minimal only when picked.
    for (int type = -1; type < 30; ++type)
        for (const float rpm : {-1.0f, 2200.0f, 6000.0f, 9000.0f}) {
            const auto look = auto_look(type, rpm, false);
            CHECK(look != GaugeLook::Race && look != GaugeLook::Minimal && look != GaugeLook::Auto);
        }
}

TEST(every_gauge_look_has_its_own_name) {
    for (int i = 0; i < kGaugeLooks; ++i) {
        const auto look = static_cast<GaugeLook>(i);
        CHECK(parse_config(std::string("[hud]\nstyle = ") + gauge_look_name(look) + "\n").hud.look == look);
    }
}
