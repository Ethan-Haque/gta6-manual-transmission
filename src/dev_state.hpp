#pragma once

#include "core/field_spec.hpp"
#include "re/automap.hpp"
#include "re/scanner.hpp"

#include <cstdint>
#include <string>
#include <vector>

// What the menu shows besides the settings, most of it on the developer pages, and the status card.
namespace mod {

enum class Field { Gear, NextGear, Rpm, Clutch, TopGear, Throttle };
constexpr int kFieldCount = 6;

struct CandidateView {
    FieldSpec spec;
    double value{};
};

struct FreezeView {
    FieldSpec spec;
    double value{};
};

// Whether there is a newer version of the mod.
struct UpdateState {
    enum class Kind { Unknown, Checking, Current, Available, Failed };
    Kind kind{};
    std::string latest; // when it is available: "0.2.0"
};

struct DebugState {
    std::string version;     // of the mod
    UpdateState update;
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
    std::string drive_cut;   // method in use
    bool scan_active{};
    std::size_t scan_count{};
    std::size_t snapshot_bytes{};
    std::vector<CandidateView> candidates; // first 200
    std::vector<FreezeView> freezes;
    std::vector<std::string> config_warnings;
    bool automap_active{};
    re::AutomapResult automap;
    std::string engine;       // clutch hook state and real engine speed
    std::string build_time;   // when the running DLL was linked
    std::string test_status; // the recording or engine test in progress, empty when none
};

} // namespace mod
