#pragma once

#include "config.hpp"
#include "dev/driver.hpp"
#include "game/natives.hpp"

#include <cstdint>
#include <fstream>
#include <functional>
#include <string>

// The test driver in the game: takes requests from tools/drive/mt_drive.py, puts the car back to where a test starts and
// lets dev::Driver work the controller. Only with the developer tools. See docs/test-driver.md.
// Built without MT_TEST_DRIVER, as the releases are, it takes no requests and does nothing.
//
// Requests are files in drive/ beside mt.ini, answers are in drive/status.json:
//   <id> run          with the script in the lines after it
//   <id> mark <name>  keeps the place where the car stands
//   <id> path <name>  records the way the player drives, until <id> stop
//   <id> go <x> <y> <z> <heading>  takes the car to a far place, once the ground there is loaded
//   <id> go <name>    the same, to a kept place
//   <id> spawn <model>  makes a car of this 64-bit model hash at the place "straight" and puts the player into it. The car
//                       the player came in is set aside.
//   <id> aside <high> <low>   puts a car that `spawn` made behind the start, out of the lane
//   <id> dump <name>         copies the car's data and what it points at to drive/<name>.dump
//   <id> near                what stands around the player, in the log
//   <id> seat <high> <low>  puts the player into the car with this GUID, as the log names it
//   <id> try <what>   calls one of the natives that move a car, to see whether it works
//   <id> stop | status
namespace dev {

// What the session needs to know of this tick.
struct Scene {
    natives::Guid ped{}, vehicle{};
    std::uintptr_t object{};
    bool driving{};         // the manual gearbox works this car
    bool in_world{};        // not paused, faded out or dead
    bool paused{};          // it looks paused, but is neither of the others: a sleeping electric car does that too
    bool menu_open{};
    bool phone{};
    bool engine_runs{};
    CarState car;           // without its position
    natives::Vec3 forward{};
};

struct Host {
    std::function<void()> prepare;                     // neutral, engine on, handbrake off
    std::function<bool(const std::string&)> record;    // starts a telemetry file with this name
    std::function<void()> stop_recording;
    std::function<void()> park;                        // neutral, handbrake on
};

#ifndef MT_TEST_DRIVER
class Session {
public:
    void set_host(const Host&) {}
    void tick(float, const Scene&, const Config&) {}
    void stop(const char*) {}
    [[nodiscard]] bool busy() const noexcept { return false; }
    [[nodiscard]] bool driving() const noexcept { return false; }
    [[nodiscard]] bool travelling() const noexcept { return false; }
    [[nodiscard]] bool keyboard() const noexcept { return false; }
    [[nodiscard]] const char* step_name() const noexcept { return ""; }
    [[nodiscard]] const Controls& controls() const noexcept { return controls_; }
    [[nodiscard]] std::string status_line() const { return {}; }

private:
    Controls controls_;
};
#else
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4324) // padding: the game's GUIDs and vectors are aligned to 16 bytes
#endif
class Session {
public:
    void set_host(Host host) { host_ = std::move(host); }
    // Every tick while the developer tools are on.
    void tick(float dt, const Scene& scene, const Config& config);
    // Lets go of the controller and ends whatever runs.
    void stop(const char* reason);

    [[nodiscard]] bool busy() const noexcept { return phase_ != Phase::Idle; }
    // A script works the controller, with this device's settings.
    [[nodiscard]] bool driving() const noexcept { return phase_ == Phase::Settling || phase_ == Phase::Driving; }
    // To a far place, just put back to the start, or waiting for a car to be made: then the car's physics may stand still, too.
    [[nodiscard]] bool travelling() const {
        return phase_ == Phase::Loading || phase_ == Phase::Arriving || phase_ == Phase::Ordering || phase_ == Phase::Appearing ||
            (phase_ == Phase::Settling && time_ < 1.0f);
    }
    [[nodiscard]] bool keyboard() const noexcept { return script_.keyboard; }

    // For the recording.
    [[nodiscard]] const char* step_name() const noexcept { return phase_ == Phase::Driving ? driver_.step_name() : "settle"; }
    [[nodiscard]] const Controls& controls() const noexcept { return controls_; }
    [[nodiscard]] std::string status_line() const; // empty when nothing runs

private:
    enum class Phase { Idle, Settling, Driving, Tracing, Loading, Arriving, Ordering, Appearing, Clearing };
    struct Place { natives::Vec3 position{}, forward{}; };

    void read_request(const Scene& scene, const Config& config);
    void run(const std::string& text, const Scene& scene, const Config& config);
    void mark(const std::string& name, const Scene& scene, const Config& config);
    void trace(const std::string& name, const Scene& scene, const Config& config);
    void try_native(const std::string& what, const Scene& scene, const Config& config);
    void go(const Place& place, const Scene& scene, const Config& config);
    void travel(float dt, const Scene& scene, const Config& config);
    void spawn(const std::string& model, const Scene& scene, const Config& config);
    void await_car(float dt, const Scene& scene, const Config& config);
    // The nearest vehicle of this model, or of any with 0, that is not `except`.
    static natives::Guid closest(const natives::Vec3& to, float radius, std::uint64_t model, const natives::Guid& except);
    // What stands in the lane that starts at the car. Empty when it is clear.
    std::string in_the_way(const Scene& scene, const Config& config);
    void ignored_by_police(bool on, const natives::Guid& ped);
    bool fresh_{};
    void bring_parked(const natives::Vec3& to, const natives::Guid& except);
    bool set_aside(const natives::Guid& car, const Config& config);
    void stop_loading();
    static bool read_place(const std::string& name, Place& place);
    void put_back(const Place& place, const Scene& scene, const Config& config);
    void settle(float dt, const Scene& scene, const Config& config);
    void drive(float dt, const Scene& scene, const Config& config);
    void follow_player(const Scene& scene, const Config& config);
    void end(const char* state, const std::string& message);
    void answer(const char* state, const std::string& message);
    // In the world. `sure`: also compared with the game's own number, before a car is moved by it.
    bool locate(const Scene& scene, const Config& config, natives::Vec3& position, bool sure = false);
    const char* obstacle(const Scene& scene) const;
    void work_pad(const Controls& controls, const Config& config);

    Host host_;
    Driver driver_;
    Script script_;
    std::vector<PathPoint> path_;
    Controls controls_;
    Phase phase_{Phase::Idle};
    std::string id_{"-"}, file_;
    bool unsent_{};         // the answer waits: the tool was just reading the file
    float look_in_{};       // seconds until the next look for a request
    float time_{};          // in this phase
    float still_{};         // seconds the car has stood
    natives::Guid vehicle_{};
    std::ofstream trace_;
    Place goal_;
    int ready_{};           // ticks in a row that the ground at the goal was there
    bool loading_{};        // the car is frozen and the game loads another place
    natives::Vec3 last_point_{};
    std::uint64_t model_{};                // ordered, and kept loaded until the car is there
    natives::Guid ignored_{};              // the player the police leave alone until the tests are over
    float calm_{};                         // seconds since the last run ended
    natives::Guid made_{}, old_{};         // the car made last, and the one the player came in
};
#ifdef _MSC_VER
#pragma warning(pop)
#endif
#endif // MT_TEST_DRIVER

} // namespace dev
