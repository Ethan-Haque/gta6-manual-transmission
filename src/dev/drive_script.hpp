#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

// A drive for the test driver, one line per step. Pure, unit tested. docs/development.md explains the language:
//   place straight
//   device controller
//   hold heading
//   step launch: gear 1, clutch out, gas 0.6 until rpm > 6000 max 6
namespace dev {

enum class Quantity { Time, Rpm, Wheel, Speed, Gear, Stalled, Engagement, Done };
enum class Compare { Above, Below, Equal };

struct Condition {
    Quantity quantity{Quantity::Time};
    Compare compare{Compare::Above};
    float value{};
    bool share{};           // of the engine's highest revs, written with a %
};

// What a step does with the gas.
enum class Gas { Keep, Fixed, Revs, Match, Speed, PathSpeed };

// What is not set stays as the step before left it. The taps are pressed once, when the step begins.
struct Step {
    std::string name;
    Gas gas{Gas::Keep};
    float gas_value{};              // pedal 0..1, revs to hold, share of the matching revs, or speed in m/s
    bool gas_share{};               // the revs are a share of the highest
    std::optional<float> brake;
    std::optional<bool> clutch;     // true: pressed
    std::optional<bool> handbrake;
    std::optional<float> steer;     // fixed, -1 left .. 1 right
    std::optional<float> look;      // the camera, -1 down .. 1 up
    bool steer_auto{};              // back to the heading or path
    bool up{}, down{}, start{};
    std::optional<int> gear;        // shifts until it is in, -1 for reverse
    std::vector<Condition> until;   // all of them; empty: when the time is over
    float max{};                    // seconds
};

enum class Steering { None, Heading, Path };

struct Script {
    std::string name;
    std::string place;              // empty: from where the car stands
    std::string path;               // with Steering::Path
    bool quiet{};                   // for films: no status card
    bool keyboard{};                // tests the keyboard's settings
    Steering steering{Steering::Heading};
    std::vector<Step> steps;
};

// Nothing, with `error` set to the line and the reason, when any line is not understood.
std::optional<Script> parse_script(std::string_view text, std::string& error);

// Places and paths become file names and lines of a file: letters, digits, '-' and '_'.
bool valid_name(std::string_view name);

struct PathPoint { float x{}, y{}, speed{}; };
// One "x y speed" per line. Empty when it is not a path of at least two points.
std::vector<PathPoint> parse_path(std::string_view text);

} // namespace dev
