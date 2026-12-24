#pragma once

#include "config.hpp"
#include "core/field_spec.hpp"
#include "menu/menu.hpp"
#include "re/automap.hpp"
#include "re/scanner.hpp"

#include <cstdint>
#include <string>
#include <vector>

// Ties everything together. tick() runs on the game thread; the overlay thread reads the
// published state and sends commands, which run at the start of the next tick.
namespace mod {

enum class Field { Gear, NextGear, Rpm, Clutch, TopGear, Throttle };
constexpr int kFieldCount = 6;
const char* field_name(Field field);

// How well the revs of a downshift matched.
enum class Match { None, Perfect, Good, RevsLow, RevsHigh };

struct HudState {
    bool visible{};          // the player is driving and manual mode is on
    bool manual_enabled{};
    bool drivetrain_mapped{}; // the gear field is known, so shifts reach the game
    int gear{};
    float rpm{};
    float match_rpm{-1.0f};   // 0..1: revs that match the selected gear, negative when not useful
    float engine_rpm{-1.0f};  // the game's real engine speed, negative when unknown
    float max_rpm{-1.0f};     // the top of the engine's range, negative when unknown
    float engagement{1.0f};
    float speed{};
    bool stalled{};
    bool shift_light{};
    std::string message;     // short notice (stalled, shift refused, ...)
    float message_age{99.0f};
    Match match{Match::None}; // of the last downshift
    float match_age{99.0f};
    menu::View menu;
    std::string hint;         // tip about the menu, empty for none
    std::string drive_cut;    // how neutral/clutch disconnects the engine, or why it cannot
};

struct CandidateView {
    FieldSpec spec;
    double value{};
};

struct FreezeView {
    FieldSpec spec;
    double value{};
};

struct DebugState {
    bool natives_ready{};
    std::size_t handler_count{};
    bool entity_ready{};
    std::uint32_t component_types{};
    bool in_vehicle{};
    bool is_driver{};
    std::uintptr_t vehicle_object{};
    float speed{};
    double field_values[kFieldCount]{};
    bool field_known[kFieldCount]{};
    std::string field_specs[kFieldCount];
    std::string drive_cut;   // method in use, for the panel
    bool scan_active{};
    ValueType scan_type{ValueType::F32};
    std::size_t scan_count{};
    std::size_t snapshot_bytes{};
    std::vector<CandidateView> candidates; // first 200
    std::vector<FreezeView> freezes;
    std::vector<std::string> config_warnings;
    bool automap_active{};
    re::AutomapResult automap;
    std::string engine;       // clutch hook state and real engine speed
    std::string test_status; // the recording or engine test in progress, empty when none
};

// Loads the settings, waits for the game and installs the hooks. `unload_event` ends the wait.
bool start(void* unload_event);
bool stop();       // undoes start(); false means the DLL must stay loaded

HudState hud_state();
DebugState debug_state();
Config config_copy();

// Commands from the overlay.
void scan_start(ValueType type);
void scan_filter(re::Filter filter, double a = 0.0, double b = 0.0);
void scan_clear();
void freeze(const FieldSpec& spec, double value);
void unfreeze(std::size_t index);
void write_once(const FieldSpec& spec, double value);
void assign_field(Field field, const FieldSpec& spec);
void clear_field(Field field);
void reload_config();
struct Feel {
    float clutch_button_time{}, clutch_sync_time{}, flywheel{}, rev_rise_time{}, rev_fall_time{}, coast_sound{},
        engine_inertia{}, stall_lurch{}, downshift_time{}, drift_momentum{};
};
void set_feel(const Feel& feel, bool save); // applies at once
// Auto-mapping: record while the player drives on the game's automatic box, then apply.
void automap_start();
void automap_stop();
void automap_apply();
// Diagnostics, written next to mt.ini: telemetry.csv (30 s of driving) and clutch-test.csv.
void record_start();
void engine_test_start();
void test_stop();

} // namespace mod
