#pragma once

#include "config.hpp"
#include "core/field_spec.hpp"
#include "core/memory.hpp"
#include "dev_state.hpp"
#include "menu/lesson.hpp"
#include "menu/menu.hpp"
#include "re/scanner.hpp"

#include <cstdint>
#include <string>

// Ties everything together. tick() runs on the game thread; the overlay thread reads the
// published state.
namespace mod {

const char* field_name(Field field); // as in mt.ini

// How well the revs of a shift matched.
enum class Match { None, Perfect, Good, RevsLow, RevsHigh };

// Not known, or the game's alone: nothing to show.
enum class HandbrakeLamp { None, Off, On };

// What the game shows in the bottom right corner, while the D-pad is held, the phone is out or a call goes on.
enum class CornerMenu { None, Car, People, Couple, View, Phone, Call };

// What the player does, not what the gearbox makes of it.
struct Inputs {
    bool visible{};
    bool has_clutch{};        // not with the automatic clutch
    float clutch{}, brake{}, throttle{}; // 0..1, pressed
    float shift_up_age{99.0f}, shift_down_age{99.0f}; // seconds since the press
    // Pictures for hud/glyphs.hpp, empty for none.
    std::string clutch_key, brake_key, throttle_key, shift_up_key, shift_down_key;
};

struct HudState {
    bool visible{};          // the player is driving and manual mode is on
    bool drivetrain_mapped{}; // the gear field is known, so shifts reach the game
    int gear{};
    float rpm{};
    float match_rpm{-1.0f};   // 0..1: revs that match the selected gear, negative when not useful
    float max_rpm{-1.0f};     // the top of the engine's range, negative when unknown
    float redline{0.9f};      // 0..1: where the red begins and the shift light comes on
    bool no_reverse{};        // a bike; only known together with max_rpm
    std::uint64_t vehicle{};  // changes with the vehicle
    int forward_gears{};      // 0 when unknown
    int vehicle_class{-1};    // GET_VEHICLE_CLASS, negative when unknown
    float engagement{1.0f};
    float speed{};
    bool stalled{};
    bool shift_light{};
    HandbrakeLamp handbrake{HandbrakeLamp::None};
    bool indicator_left{}, indicator_right{}; // switched on, whether lit or dark right now
    CornerMenu corner{CornerMenu::None}; // the gauge makes room for it
    bool centred_menus{};     // it is in the corner of the middle 16:9, not of the screen
    std::string message;     // short notice (stalled, shift refused, ...)
    float message_age{99.0f};
    Match match{Match::None}; // of the last shift
    float match_age{99.0f};
    Inputs inputs;
    menu::View menu;
    bool status_card{};       // a mapping, test or recording is running
    std::string hint;         // tip about the menu, empty for none
    menu::Lesson::Tip lesson; // of the first drive, no lines when it does not run
};

// Starting and stopping, in this order. When to call them differs: src/platform/<system>.
void begin();                             // starts the log and loads the settings
bool install(const memory::Image& image); // finds the game's functions and hooks them; the tick then runs
void hand_back();                         // the next tick gives the car back to the game and is the last
void without_menu(); // before install: nothing can draw the menu, so it must not open and take the buttons
void save_pending();                      // writes what the menu changed a moment ago; not beside a running tick

HudState hud_state();
DebugState debug_state();
Config config_copy();

// Commands of the menu's developer pages. They run at the start of the next tick.
void scan_start(ValueType type);
void scan_filter(re::Filter filter, double a = 0.0, double b = 0.0);
void scan_clear();
void freeze(const FieldSpec& spec, double value);
void unfreeze(const FieldSpec& spec);
void assign_field(Field field, const FieldSpec& spec);
void clear_field(Field field);
void reload_config();
// Auto-mapping: record while the player drives on the game's automatic box, then apply.
void automap_start();
void automap_stop();
void automap_apply();
// Diagnostics, written next to mt.ini: telemetry-<date>-<time>.csv (30 s of driving) and clutch-test.csv.
void record_start();
void engine_test_start();
void rumble_test_start();
void test_stop();

} // namespace mod
