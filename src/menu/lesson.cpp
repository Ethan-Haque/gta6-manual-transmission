#include "menu/lesson.hpp"

namespace menu {
namespace {

constexpr float kEndSeconds = 15.0f;
constexpr float kCompletedSeconds = 2.0f; // to see that it worked, before there is something new to read
constexpr float kGiveUpSeconds = 60.0f;   // on one step: the player does not want it
constexpr float kClosed = 0.9f;           // clutch engagement
constexpr float kMoving = 2.0f, kStanding = 0.3f, kFastEnough = 5.0f; // m/s
constexpr float kGas = 0.1f, kLetGo = 0.1f; // of the pedals
constexpr float kWeaponsHeld = 0.5f; // seconds; a tap only puts the weapon away

// Nothing to teach about stopping when the engine cannot die.
bool can_stall(const Config& c) { return !c.gearbox.auto_clutch && c.gearbox.stalling; }

std::string caps(const std::vector<keys::Binding>& list, const Config& c) {
    const auto text = keys::glyphs_for(list, c.keyboard_active, " or ");
    return text.empty() ? "(not set)" : text;
}

} // namespace

void Lesson::go(Step step, const Car& car) {
    step_ = step;
    time_ = 0.0f;
    gear_ = car.gear;
    weapons_ = 0.0f;
    blipped_ = completed_ = false;
}

bool Lesson::wanted(Step step, const Config& c) {
    if (step == Step::Stop) return can_stall(c);
    // The keyboard has the game's own keys anyway.
    if (step == Step::Weapons) return !c.keyboard_active && !c.bindings.game_buttons.empty();
    return true;
}

Lesson::Tip Lesson::list(const Car& car, const Config& c) const {
    const auto& b = c.bindings;
    const bool pedal = !c.gearbox.auto_clutch;
    const auto clutch = caps(b.clutch, c), up = caps(b.shift_up, c), down = caps(b.shift_down, c), gas = caps(b.throttle, c);
    const bool open = pedal && car.pedal >= c.gearbox.clutch_shift_threshold; // far enough to shift
    const bool closed = car.engagement >= kClosed;

    Tip tip;
    // One line, and whether it is done: those after the first that is not do not count.
    bool so_far = true;
    const auto line = [&](std::string text, bool done) {
        tip.lines.push_back(std::move(text));
        so_far = so_far && done;
        tip.done += so_far;
    };
    if (step_ == Step::End) {
        const auto& pad = b.open_menu_pad;
        tip.title = "LESSON DONE";
        tip.info = true;
        if (wanted(Step::Weapons, c)) {
            const auto with = keys::glyph_list(b.game_buttons, " or ") + " + ";
            line(with + "hold [PAD_LB]   Weapons", false);
            line(with + "tap [PAD_B]   Headlights", false);
        }
        if ((c.keyboard_active || pad.empty()) && !b.open_menu.empty()) line(keys::glyph_list(b.open_menu, " or ") + "   Menu of this mod", false);
        else if (!pad.empty()) line(keys::glyph_list(pad, " + ") + "   Menu of this mod", false);
        else line("Well done!", false);
        return tip;
    }
    if (car.starting) {
        tip.title = "ENGINE";
        line("Starting...", false);
        return tip;
    }
    if (!car.engine_on) {
        tip.title = "ENGINE OFF";
        if (pedal && car.gear != 0) line("Hold " + clutch, open);
        line("Press " + caps(b.engine_start, c), false);
        return tip;
    }

    const char* name = "";
    switch (step_) {
    case Step::PullAway: {
        name = "PULL AWAY";
        const bool in_gear = car.gear > 0, away = in_gear && closed && car.speed > kMoving;
        if (pedal) line("Hold " + clutch, open || in_gear);
        line("Press " + up + " for 1st gear", in_gear);
        line(pedal ? "Give some gas: " + gas : "Give gas: " + gas, car.throttle >= kGas || away);
        if (pedal) line("Stay on the gas, let go of " + clutch, away);
        else tip.done -= so_far && !away;
        break;
    }
    case Step::ShiftUp: {
        name = "SHIFT UP";
        const bool shifted = car.gear > gear_;
        line("Speed up: " + gas, car.speed >= kFastEnough || open || shifted);
        if (pedal) line("Hold " + clutch, open || shifted);
        line("Press " + up, shifted);
        if (pedal) line("Let go of " + clutch, closed);
        break;
    }
    case Step::ShiftDown: {
        name = "SHIFT DOWN";
        const bool shifted = car.gear > 0 && car.gear < gear_;
        line("Let go of the gas", car.throttle < kGas || open || shifted);
        if (pedal) line("Hold " + clutch, open || shifted);
        line("Press " + down, shifted);
        // Nobody is kept here for missing it: the colour of the gauge tells how it was.
        if (pedal) line("Tap " + gas + " until the revs reach the ring", shifted && (blipped_ || closed));
        if (pedal) line("Let go of " + clutch, closed);
        break;
    }
    case Step::Stop:
        name = "STOP";
        line("Hold " + clutch, open || car.gear == 0);
        line("Brake until you stand still", car.speed < kStanding);
        // A key for it, or down through the gears. One press too many is reverse.
        if (car.gear < 0) line("Press " + up + " for neutral (N)", false);
        else if (c.keyboard_active ? !b.neutral.empty() : keys::pad_buttons(b.neutral) != 0) line("Press " + caps(b.neutral, c) + " for neutral (N)", car.gear == 0);
        else line("Press " + down + " until the gauge shows N", car.gear == 0);
        line("Let go of " + clutch + ", the engine stays on", car.gear == 0 && car.pedal < kLetGo);
        break;
    case Step::Weapons: {
        name = "WEAPON WHEEL";
        const bool create = keys::playstation_names() && b.game_buttons == keys::parse_list("PAD_BACK");
        line("Hold " + keys::glyph_list(b.game_buttons, " or ") + (create ? ", left of the touchpad" : ""), car.layer || car.weapons);
        line("Then hold [PAD_LB] until the weapons open", weapons_ >= kWeaponsHeld);
        break;
    }
    case Step::End: break;
    }
    int number = 1, count = 0;
    for (int i = 0; i < static_cast<int>(Step::End); ++i) {
        if (!wanted(static_cast<Step>(i), c)) continue;
        ++count;
        if (i < static_cast<int>(step_)) ++number;
    }
    tip.title = "LESSON  " + std::to_string(number) + " / " + std::to_string(count) + "   " + name;
    return tip;
}

Lesson::Tip Lesson::update(float dt, const Car& car, const Config& config) {
    time_ += dt;
    if (completed_ && time_ >= kCompletedSeconds) go(static_cast<Step>(static_cast<int>(step_) + 1), car);
    if (step_ == Step::Weapons && !completed_ && time_ >= kGiveUpSeconds) go(Step::End, car); // still worth reading
    // Also when a setting or the device was changed on the way.
    while (!completed_ && !wanted(step_, config)) go(static_cast<Step>(static_cast<int>(step_) + 1), car);
    // To shift from: the gear the player drives in now, unless it is the one that was asked for.
    if (!completed_ && car.gear > 0 && car.engagement >= kClosed) {
        if (step_ == Step::ShiftUp && (car.gear < gear_ || gear_ <= 0)) gear_ = car.gear;
        if (step_ == Step::ShiftDown && car.gear > gear_) gear_ = car.gear;
        if (step_ == Step::ShiftDown && gear_ == 1) go(Step::ShiftUp, car); // there is nothing below
    }

    if (step_ == Step::ShiftDown && car.gear > 0 && car.gear < gear_ && car.engagement < kClosed && car.matched) blipped_ = true;

    weapons_ = step_ == Step::Weapons && car.weapons ? weapons_ + dt : 0.0f;

    const bool end = step_ == Step::End;
    if (time_ >= (end ? kEndSeconds : kGiveUpSeconds)) return {{}, {}, 0, false, true, end};
    auto tip = list(car, config);
    tip.menu_told = end;
    const int all = static_cast<int>(tip.lines.size());
    if (!completed_ && !end && car.engine_on && !car.starting && tip.done == all) {
        completed_ = true;
        time_ = 0.0f;
    }
    // Whatever the player does next, what was done stays ticked. A dead engine is more urgent.
    if (completed_ && car.engine_on && !car.starting) tip.done = all;
    return tip;
}

} // namespace menu
