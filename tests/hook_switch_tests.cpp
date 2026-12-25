#include "test.hpp"

#include "game/hook_switch.hpp"

TEST(hooks_go_in_at_once_and_out_after_a_moment) {
    hooks::Switch hook;
    CHECK(!hook.update(false, 1.0f)); // already out
    CHECK(hook.update(true, 0.01f) == std::optional(true));
    CHECK(!hook.update(true, 0.01f));
    CHECK(!hook.update(false, 0.3f));
    CHECK(hook.update(false, 0.3f) == std::optional(false));
    CHECK(!hook.update(false, 1.0f));
}

TEST(hooks_stay_in_when_switched_off_and_on_quickly) {
    hooks::Switch hook(true);
    CHECK(!hook.update(false, 0.4f));
    CHECK(!hook.update(true, 0.01f));
    CHECK(!hook.update(false, 0.4f)); // the wait starts over
    CHECK(hook.update(false, 0.2f) == std::optional(false));
}
