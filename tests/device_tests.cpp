#include "test.hpp"

#include "config.hpp"
#include "input/device.hpp"

TEST(the_last_device_used_counts) {
    input::DeviceInUse d;
    CHECK(!d.update(false, false, 1000));
    CHECK(d.update(true, true, 1100));   // W also arrives as a trigger
    CHECK(d.update(false, true, 1300));  // and a little longer than the key
    CHECK(d.update(false, false, 5000)); // hands off: no change
    CHECK(!d.update(false, true, 5100));
}

TEST(each_device_keeps_its_own_feel) {
    Config c = default_config();
    c.flywheel = 3.5f;
    c.launch_assist = false;
    c.gearbox.auto_clutch = false;
    use_device(c, true);
    CHECK_NEAR(c.flywheel, Config{}.flywheel, 1e-6f);
    CHECK(c.launch_assist);
    c.gearbox.auto_clutch = true;
    c.clutch_button_time = 0.3f;

    const Config saved = parse_config(serialize_config(c)); // saved while on the keyboard
    CHECK(!saved.keyboard_active);
    CHECK_NEAR(saved.flywheel, 3.5f, 1e-6f);
    CHECK(!saved.launch_assist && !saved.gearbox.auto_clutch);
    CHECK(saved.other_feel.launch_assist && saved.other_feel.auto_clutch);
    CHECK_NEAR(saved.other_feel.clutch_button_time, 0.3f, 1e-6f);

    use_device(c, true); // no change
    CHECK(c.gearbox.auto_clutch);
    use_device(c, false);
    CHECK(feel_of(c, false) == feel_of(saved, false));
    CHECK(feel_of(c, true) == feel_of(saved, true));
}

TEST(files_without_a_keyboard_feel_use_the_same_for_both) {
    const auto c = parse_config("[engine]\nflywheel = 2.5\n[gearbox]\nstalling = false\n");
    CHECK_NEAR(feel_of(c, true).flywheel, 2.5f, 1e-6f);
    CHECK(!feel_of(c, true).stalling);
}
