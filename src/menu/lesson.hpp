#pragma once

#include "config.hpp"

#include <string>
#include <vector>

// The first drive. Each step is a short list that stays as it is while the player works through it, so that it can be read
// before it is done; only the mark moves on. Pure logic, unit tested; menu_view draws it beside the gauge.
namespace menu {

class Lesson {
public:
    struct Car {
        int gear{};             // -1 reverse, 0 neutral
        float engagement{1.0f}; // of the clutch: 0 open .. 1 closed; always open in neutral
        float speed{};          // m/s
        bool engine_on{true};
        float throttle{};       // the player's, 0..1
        bool starting{};        // the starter turns the engine
        bool matched{};         // the revs are up to what the selected gear needs
        bool layer{};           // the button for the game's own buttons is held
        bool weapons{};         // and LB is held that was pressed with it
        float pedal{};          // the player's clutch: 0 let go .. 1 held
    };
    struct Tip {
        std::string title;
        std::vector<std::string> lines; // with keys and buttons for hud/glyphs.hpp; empty for nothing to show
        int done{};             // so many of them, from the top
        bool info{};            // nothing to do, only to read
        bool finished{};        // the lesson is over
        bool menu_told{};       // it tells how to open the menu
    };

    void restart() { *this = {}; }
    // Only while the player drives with the manual gearbox; without calls the lesson waits.
    Tip update(float dt, const Car& car, const Config& config);

private:
    enum class Step { PullAway, ShiftUp, ShiftDown, Stop, Weapons, End };
    void go(Step step, const Car& car);
    [[nodiscard]] static bool wanted(Step step, const Config& config);
    [[nodiscard]] Tip list(const Car& car, const Config& config) const;

    Step step_{};
    float time_{};    // in this step, or since it was completed
    int gear_{};      // to shift up or down from
    float weapons_{};  // for so long the button for the weapons is held
    bool blipped_{};   // the revs were matched for the lower gear
    bool completed_{}; // all ticked, and still shown for a moment
};

} // namespace menu
