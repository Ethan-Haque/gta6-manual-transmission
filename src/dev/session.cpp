#include "dev/session.hpp"

#include "dev/memory_dump.hpp"

#include "core/log.hpp"
#include "core/memory.hpp"
#include "core/platform.hpp"
#include "game/entity.hpp"
#include "game/pad_hook.hpp"
#include "game/spawn.hpp"
#include "input/input.hpp"
#include "input/keys.hpp"
#include "input/pad_router.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <utility>

namespace dev {
namespace {

using natives::invoke;
using natives::Vec3;

// Only the test driver uses these. Hashes and arguments from VISE (sdk/include/vise_game.hpp); GTA6Master moves the player
// with the same call.
constexpr std::uint64_t kSetCoords = 0x53E25C7ADC65CCAE;   // SET_ENTITY_COORDS_NO_OFFSET(entity, Vec3, b, b, b, float)
constexpr std::uint64_t kSetHeading = 0xBA3B9AE430D463F9;  // SET_ENTITY_HEADING(entity, radians)
constexpr std::uint64_t kOnGround = 0xFE1F80AD8D9CCCDA;    // SET_VEHICLE_ON_GROUND_PROPERLY(vehicle, b, i32, b)
constexpr std::uint64_t kSetFixed = 0x562E51A9867EED7D;    // SET_VEHICLE_FIXED(vehicle)
constexpr std::uint64_t kDensity = 0x03D84ECC9F9C8B14;     // SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(float)

// Loading a far place, in the order of VISE's docs/re-deep/cam-hud-streaming-1.0.2.1.md.
constexpr std::uint64_t kFreeze = 0x294E68AB82610485;        // FREEZE_ENTITY_POSITION(entity, b)
constexpr std::uint64_t kSetFocus = 0x99BABF1DDA091077;      // SET_FOCUS_POS_AND_VEL(Vec3, Vec3)
constexpr std::uint64_t kClearFocus = 0x1B6C104179335083;    // CLEAR_FOCUS()
constexpr std::uint64_t kStartLoading = 0x40D0E830AEC0755A;  // LOAD_SCENE_START_SPHERE(Vec3, radius, i32) -> b
constexpr std::uint64_t kStopLoading = 0x63C1863CA574FEE6;   // LOAD_SCENE_STOP(), not NEW_LOAD_SCENE_STOP, which does not
constexpr std::uint64_t kSceneLoaded = 0xA3F8F868F6F608E4;   // IS_LOAD_SCENE_LOADED() -> b
constexpr std::uint64_t kAskGround = 0x9D5FCC36F5C8DF0E;     // REQUEST_COLLISION_AT_COORD(Vec3)
constexpr std::uint64_t kGroundLoaded = 0xEC63BA54940423B9;  // HAS_COLLISION_LOADED_AROUND_POSITION(Vec3) -> b
constexpr std::uint64_t kSwitching = 0xAD6886E212DF34E0;     // IS_PLAYER_SWITCH_IN_PROGRESS() -> b
constexpr std::uint64_t kIntoVehicle = 0x61E3F9C208A4F29D;   // SET_PED_INTO_VEHICLE(ped, vehicle, seat)
constexpr std::uint64_t kAskModel = 0x9DB903CF05D701C5;      // REQUEST_MODEL(u64, b)
constexpr std::uint64_t kModelLoaded = 0x622A2E49ED7C4747;   // HAS_MODEL_LOADED(u64) -> b
constexpr std::uint64_t kDropModel = 0xD742B065B5269106;     // SET_MODEL_AS_NO_LONGER_NEEDED(u64)
constexpr std::uint64_t kIsVehicle = 0xD21824F5CAB09D98;     // IS_MODEL_A_VEHICLE(u64) -> b
constexpr std::uint64_t kModelOf = 0x6DEF2C9A2589560C;       // GET_ENTITY_MODEL(entity) -> u64
constexpr std::uint64_t kClosest = 0xC9BAE7E4AD0BA2FC;       // GET_CLOSEST_VEHICLE(Vec3, radius, u64 model, i32) -> vehicle
constexpr std::uint64_t kWantedLevel = 0xF6740262543ACD06;   // GET_PLAYER_WANTED_LEVEL(ped) -> i32
constexpr std::uint64_t kPoliceIgnore = 0x3CDC5451252F7504;  // SET_POLICE_IGNORE_PLAYER(ped, b)
constexpr float kPoliceBack = 60.0f; // seconds after the last step: a crime reported meanwhile counts once they are back
constexpr float kLongestLoad = 20.0f;   // seconds

constexpr float kFarthest = 600.0f;     // m; beyond it the ground there may not be loaded
constexpr float kLongestSettle = 10.0f; // seconds
constexpr float kCell = 32.0f;          // m
constexpr float kPointEvery = 2.0f;     // m between the points of a path

std::filesystem::path folder() {
    const auto path = platform::data_directory() / "drive";
    std::error_code error;
    std::filesystem::create_directories(path, error);
    return path;
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream text;
    if (in) text << in.rdbuf();
    return text.str();
}

std::string quoted(const std::string& text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') out += '\\';
        out += static_cast<unsigned char>(c) < 0x20 ? ' ' : c;
    }
    return out + '"';
}

// In radians here, unlike in GTA V: 0 is north, and it grows to the left.
float heading_of(const Vec3& forward) { return std::atan2(-forward.x, forward.y); }

float distance(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }

} // namespace

std::string Session::status_line() const {
    if (driving() && script_.quiet) return {};
    switch (phase_) {
    case Phase::Idle: break;
    case Phase::Settling: return "Test driver: getting ready. Touch the controls to take over.";
    case Phase::Driving: return std::string("Test driver: ") + driver_.step_name() + ". Touch the controls to take over.";
    case Phase::Loading:
    case Phase::Arriving: return "Test driver: moving the car.";
    case Phase::Ordering:
    case Phase::Appearing:
    case Phase::Clearing: return "Test driver: getting a car.";
    case Phase::Tracing: return "Recording the way you drive.";
    }
    return {};
}

void Session::answer(const char* state, const std::string& message) {
    const auto path = folder() / "status.json";
    auto fresh = path;
    fresh += ".tmp";
    {
        std::ofstream out(fresh, std::ios::binary | std::ios::trunc);
        out << "{\"id\": " << quoted(id_) << ", \"state\": " << quoted(state) << ", \"message\": " << quoted(message)
            << ", \"file\": " << quoted(file_) << ", \"step\": " << quoted(phase_ == Phase::Driving ? driver_.step_name() : "")
            << ", \"build\": " << quoted(platform::build_time()) << "}\n";
    }
    unsent_ = platform::replace_file(fresh, path) != 0; // the tick tries again
}

void Session::end(const char* state, const std::string& message) {
    const bool drove = driving();
    stop_loading();
    if (model_) invoke<void>(kDropModel, model_);
    model_ = 0;
    if (phase_ != Phase::Idle) mtlog::writef("Test driver: %s%s%s.", state, message.empty() ? "" : ", ", message.c_str());
    if (drove && host_.stop_recording) host_.stop_recording();
    // Left in gear it would creep on. After a takeover it is the player's as it is.
    const bool over = std::string_view(state) != "stopped";
    if (drove && over && host_.park) host_.park();
    pad_hook::release_virtual();
    trace_.close();
    answer(state, message);
    driver_.stop();
    controls_ = {};
    phase_ = Phase::Idle;
}

void Session::ignored_by_police(bool on, const natives::Guid& ped) {
    if (on == ignored_.valid() || !natives::available(kPoliceIgnore)) return;
    invoke<void>(kPoliceIgnore, on ? ped : ignored_, on);
    ignored_ = on ? ped : natives::Guid{};
    calm_ = 0.0f;
    mtlog::writef("Test driver: the police %s.", on ? "ignore the player" : "are back");
}

void Session::stop(const char* reason) {
    ignored_by_police(false, {});
    if (busy()) end("stopped", reason);
}

bool Session::locate(const Scene& scene, const Config& config, Vec3& position, bool sure) {
    position = invoke<Vec3>(config.natives.entity_coords, scene.vehicle, true);
    if (!std::isfinite(position.x + position.y + position.z) || (position.x == 0.0f && position.y == 0.0f)) return false;
    if (!sure) return true;
    // The vehicle object has the position within a cell of the map: the two differ by whole cells.
    const auto offset = entity::find_position(scene.object, scene.forward);
    Vec3 cell;
    const bool found = offset && memory::read(scene.object + offset, cell);
    mtlog::writef("Test driver: car at %.3f %.3f %.3f, in its cell %.3f %.3f %.3f (e+0x%X).", position.x, position.y, position.z,
        cell.x, cell.y, cell.z, offset);
    if (!found) return false;
    const auto whole = [](float cells) { return std::fabs(cells - std::round(cells)) < 0.01f; };
    return whole((position.x - cell.x) / kCell) && whole((position.y - cell.y) / kCell) && std::fabs(position.z - cell.z) < 0.5f;
}

// Why nothing can be driven now, null when it can.
// Speeding past a patrol is enough. They drive into the lane, and an arrest or a shooting ends more than the test.
bool wanted(const Scene& scene) {
    return natives::available(kWantedLevel) && invoke<std::int32_t>(kWantedLevel, scene.ped) > 0;
}

const char* Session::obstacle(const Scene& scene) const {
    if (!input::game_has_focus()) return "the game is not in front";
    if (!scene.in_world) return "the game is paused";
    if (!scene.object || !scene.driving) return "no car that the manual gearbox works";
    if (scene.menu_open) return "the menu is open";
    if (scene.phone) return "the phone is out";
    return nullptr;
}

namespace {
constexpr float kParkedAside[]{7.5f, 3.75f, 0.0f}; // behind the start itself last: reversing goes there

Vec3 parking(const Vec3& start, const Vec3& f, float side, float back) {
    return {start.x - f.x * back - f.y * side, start.y - f.y * back + f.x * side, start.z + 0.5f, 0.0f};
}
} // namespace

void Session::read_request(const Scene& scene, const Config& config) {
    const auto path = folder() / "request.txt";
    std::error_code error;
    if (!std::filesystem::exists(path, error)) return;
    const auto text = read_file(path);
    std::filesystem::remove(path, error);
    if (error) return; // or it would be carried out again and again
    const auto end_of_line = std::min(text.find('\n'), text.size());
    std::istringstream first(text.substr(0, end_of_line));
    std::string id, command, name;
    first >> id >> command >> name;
    if (!valid_name(id)) return;
    if (busy()) end("stopped", "another request came");
    id_ = id;
    file_.clear();
    mtlog::writef("Test driver: request %s.", command.c_str());
    if (command == "run") run(text.substr(std::min(end_of_line + 1, text.size())), scene, config);
    else if (command == "mark" && valid_name(name)) mark(name, scene, config);
    else if (command == "path" && valid_name(name)) trace(name, scene, config);
    else if (command == "try") try_native(name, scene, config);
    else if (command == "go") {
        Place place;
        float x{}, y{}, z{}, heading{};
        std::istringstream numbers(name);
        if (numbers >> x && first >> y >> z >> heading) {
            place.position = {x, y, z, 0.0f};
            place.forward = {-std::sin(heading), std::cos(heading), 0.0f, 0.0f};
            go(place, scene, config);
        } else if (valid_name(name) && read_place(name, place)) go(place, scene, config);
        else answer("failed", "go where? x y z heading, or a kept place");
    } else if (command == "spawn") {
        std::string how; // "new": not one that is parked already
        first >> how;
        fresh_ = how == "new";
        spawn(name, scene, config);
    } else if (command == "aside") {
        natives::Guid car;
        std::istringstream high(name);
        if (!(high >> std::hex >> car.high) || !(first >> std::hex >> car.low)) return answer("failed", "which car?");
        if (!invoke<bool>(config.natives.entity_exists, car)) return answer("finished", "gone");
        if (car == scene.vehicle) return answer("finished", "the player sits in it");
        if (!read_place("straight", goal_)) return answer("failed", "the place straight is not known");
        std::string how;
        first >> how;
        if (how == "away") { // out of the way; it stays there until the game is started anew, 4 km away too
            const Vec3 far = parking(goal_.position, goal_.forward, 7.5f, 400.0f);
            invoke<void>(config.natives.set_dynamic, car, true);
            invoke<void>(kSetCoords, car, far, false, false, false, 0.0f);
            return answer("finished", "moved away");
        }
        answer(set_aside(car, config) ? "finished" : "failed", "");
    } else if (command == "dump" && valid_name(name)) {
        const auto bytes = dump_car(scene.object, config.game, folder() / (name + ".dump"));
        answer(bytes ? "finished" : "failed", bytes ? std::to_string(bytes / 1024) + " KB" : "no car, or the file could not be written");
    } else if (command == "near") {
        const auto at = invoke<Vec3>(config.natives.entity_coords, scene.ped, true);
        natives::Guid last;
        int count = 0;
        for (int x = -24; x <= 24; x += 3)
            for (int y = -24; y <= 24; y += 3) {
                const auto car = closest({at.x + x, at.y + y, at.z, 0.0f}, 3.0f, 0, scene.vehicle);
                if (!car.valid() || car == last) continue;
                last = car;
                const auto there = invoke<Vec3>(config.natives.entity_coords, car, true);
                mtlog::writef("Test driver: near: %016llX:%016llX at %.1f %.1f %.1f, model %016llX.", static_cast<unsigned long long>(car.high),
                    static_cast<unsigned long long>(car.low), there.x, there.y, there.z,
                    static_cast<unsigned long long>(invoke<std::uint64_t>(kModelOf, car)));
                ++count;
            }
        answer("finished", std::to_string(count) + " in the log");
    } else if (command == "seat") {
        natives::Guid car;
        std::istringstream high(name);
        if (!(high >> std::hex >> car.high) || !(first >> std::hex >> car.low)) return answer("failed", "which car?");
        if (!invoke<bool>(config.natives.entity_exists, car)) return answer("failed", "that car is gone");
        invoke<void>(kIntoVehicle, scene.ped, car, std::int32_t{-1});
        answer("finished", "seated");
    }
    else if (command == "stop") answer("stopped", "");
    else if (command == "status") {
        const char* const why = obstacle(scene);
        answer("ready", why ? why : "");
    } else answer("failed", "request not understood");
}

void Session::mark(const std::string& name, const Scene& scene, const Config& config) {
    Vec3 at;
    if (!scene.object || !locate(scene, config, at, true)) return answer("failed", "no car, or its position was not found");
    if (scene.car.speed > 0.3f) return answer("failed", "the car moves");
    std::ofstream out(folder() / (name + ".place"), std::ios::trunc);
    out << std::setprecision(9) << at.x << ' ' << at.y << ' ' << at.z << ' ' << scene.forward.x << ' ' << scene.forward.y << ' ' << scene.forward.z << '\n';
    out.close();
    if (out) answer("finished", "place " + name + " kept");
    else answer("failed", "could not write the place");
}

void Session::trace(const std::string& name, const Scene& scene, const Config& config) {
    if (!scene.object || !locate(scene, config, last_point_)) return answer("failed", "no car, or its position was not found");
    trace_.open(folder() / (name + ".path"), std::ios::trunc);
    if (!trace_) return answer("failed", "could not write the path");
    trace_ << std::setprecision(9) << last_point_.x << ' ' << last_point_.y << ' ' << scene.car.speed << '\n';
    phase_ = Phase::Tracing;
    vehicle_ = scene.vehicle;
    answer("running", "drive the way, then stop");
}

void Session::follow_player(const Scene& scene, const Config& config) {
    Vec3 at;
    if (!(scene.vehicle == vehicle_) || !locate(scene, config, at)) return end("finished", "left the car");
    if (std::hypot(at.x - last_point_.x, at.y - last_point_.y) < kPointEvery) return;
    last_point_ = at;
    trace_ << at.x << ' ' << at.y << ' ' << scene.car.speed << '\n';
}

// One native at a time, where the car stands: one that faults may hang the game, and then the log's last line names it.
void Session::try_native(const std::string& what, const Scene& scene, const Config& config) {
    Vec3 at;
    if (!scene.object || !locate(scene, config, at, true)) return answer("failed", "no car, or its position was not found");
    mtlog::writef("Test driver: trying %s.", what.c_str());
    std::uint64_t hash{};
    if (what == "coords") {
        hash = kSetCoords;
        if (natives::available(hash)) invoke<void>(hash, scene.vehicle, Vec3{at.x, at.y, at.z + 0.3f, 0.0f}, false, false, false, 0.0f);
    } else if (what == "heading") {
        hash = kSetHeading;
        if (natives::available(hash)) invoke<void>(hash, scene.vehicle, heading_of(scene.forward) + 0.35f);
    } else if (what == "ground") {
        hash = kOnGround;
        if (natives::available(hash)) invoke<bool>(hash, scene.vehicle, true, std::int32_t{0}, true);
    } else if (what == "fixed") {
        hash = kSetFixed;
        if (natives::available(hash)) invoke<void>(hash, scene.vehicle);
    } else if (what == "density") {
        hash = kDensity;
        if (natives::available(hash)) invoke<void>(hash, 0.0f);
    } else if (what == "velocity") {
        hash = config.natives.set_velocity;
        if (natives::available(hash)) invoke<void>(hash, scene.vehicle, Vec3{});
    } else {
        return answer("failed", "try coords, heading, ground, fixed, density or velocity");
    }
    char text[160];
    std::snprintf(text, sizeof(text), "%s: %s. Before: %.3f %.3f %.3f, heading %.4f", what.c_str(),
        natives::available(hash) ? "called" : "not in this build", at.x, at.y, at.z, heading_of(scene.forward));
    mtlog::writef("Test driver: tried %s.", what.c_str());
    answer(natives::available(hash) ? "finished" : "failed", text);
}

bool Session::read_place(const std::string& name, Place& place) {
    std::istringstream in(read_file(folder() / (name + ".place")));
    in >> place.position.x >> place.position.y >> place.position.z >> place.forward.x >> place.forward.y >> place.forward.z;
    return static_cast<bool>(in);
}

void Session::go(const Place& place, const Scene& scene, const Config& config) {
    if (!scene.object || !(scene.in_world || scene.paused)) return answer("failed", "no car, or the game is loading");
    for (const auto hash : {kFreeze, kSetFocus, kClearFocus, kStartLoading, kStopLoading, kSceneLoaded, kAskGround, kGroundLoaded, kSwitching,
             kSetCoords, kSetHeading, kOnGround, kSetFixed})
        if (!natives::available(hash)) return answer("failed", "this build cannot move the car");
    if (invoke<bool>(kSwitching)) return answer("failed", "the game is changing characters");
    Vec3 at;
    if (locate(scene, config, at, true)) mtlog::writef("Test driver: leaves %.1f %.1f %.1f, heading %.3f.", at.x, at.y, at.z, heading_of(scene.forward));
    ignored_by_police(true, scene.ped);
    goal_ = place;
    vehicle_ = scene.vehicle;
    time_ = 0.0f;
    ready_ = 0;
    loading_ = true;
    invoke<void>(kFreeze, scene.vehicle, true);
    invoke<void>(kSetFocus, place.position, Vec3{});
    invoke<void>(kStopLoading);
    invoke<bool>(kStartLoading, place.position, 60.0f, std::int32_t{0});
    phase_ = Phase::Loading;
    answer("running", "loading");
}

void Session::spawn(const std::string& model, const Scene& scene, const Config& config) {
    for (const auto hash : {kAskModel, kModelLoaded, kDropModel, kIsVehicle, kModelOf, kClosest, kIntoVehicle, kSetCoords})
        if (!natives::available(hash)) return answer("failed", "this build cannot make a car");
    if (!scene.in_world && !scene.paused) return answer("failed", "the game is loading");
    std::istringstream in(model);
    std::uint64_t hash{};
    if (!(in >> std::hex >> hash) || !invoke<bool>(kIsVehicle, hash)) return answer("failed", "no vehicle has this model");
    if (!read_place("straight", goal_)) return answer("failed", "the place straight is not known");
    const auto at = invoke<Vec3>(config.natives.entity_coords, scene.ped, true);
    if (!(distance(at, goal_.position) < 300.0f)) return answer("failed", "too far from the place: go straight first");
    // The new one comes further down the lane, clear of the car that may stand on the place itself.
    goal_.position.x += goal_.forward.x * 18.0f;
    goal_.position.y += goal_.forward.y * 18.0f;
    goal_.position.z += 0.5f;
    if (distance(at, goal_.position) < 12.0f) return answer("failed", "the player is in the way: go straight first");
    ignored_by_police(true, scene.ped);
    model_ = hash;
    vehicle_ = scene.vehicle;
    time_ = 0.0f;
    invoke<void>(kAskModel, model_, false);
    phase_ = Phase::Ordering;
    answer("running", "loading the model");
}

natives::Guid Session::closest(const Vec3& to, float radius, std::uint64_t model, const natives::Guid& except) {
    for (const int flags : {70, 127, 0}) { // which kinds it looks for; motorbikes and trucks are not in all of them
        const auto car = invoke<natives::Guid>(kClosest, to, radius, model, std::int32_t{flags});
        if (car.valid() && !(car == except) && (!model || invoke<std::uint64_t>(kModelOf, car) == model)) return car;
    }
    return {};
}

std::string Session::in_the_way(const Scene& scene, const Config& config) {
    Vec3 at;
    if (!natives::available(kClosest) || !natives::available(kModelOf) || !locate(scene, config, at)) return {};
    for (float along = -12.0f; along <= 140.0f; along += along < 0.0f ? 20.0f : 5.0f) { // not where the car itself stands
        const auto car = closest({at.x + scene.forward.x * along, at.y + scene.forward.y * along, at.z, 0.0f}, 3.5f, 0, scene.vehicle);
        if (!car.valid()) continue;
        char text[120];
        std::snprintf(text, sizeof(text), "a vehicle stands in the lane, %.0f m ahead, model 0x%016llX", along,
            static_cast<unsigned long long>(invoke<std::uint64_t>(kModelOf, car)));
        return text;
    }
    return {};
}

// One that an earlier run left behind the start does as well as a new one, and they do not pile up.
void Session::bring_parked(const Vec3& to, const natives::Guid& except) {
    Place start;
    if (!read_place("straight", start)) return;
    for (const float side : kParkedAside)
        for (float back = 20.0f; back <= 52.0f; back += 8.0f) {
            const auto car = closest(parking(start.position, start.forward, side, back), 3.0f, model_, except);
            if (!car.valid()) continue;
            invoke<void>(kSetFixed, car);
            invoke<void>(kSetCoords, car, to, false, false, false, 0.0f);
            invoke<void>(kSetHeading, car, heading_of(start.forward));
            return;
        }
}

// Neither DELETE_VEHICLE nor DELETE_ENTITY takes away a car from the queue, so it goes behind the start.
bool Session::set_aside(const natives::Guid& car, const Config& config) {
    Place start;
    if (!read_place("straight", start)) return false;
    const auto now = invoke<Vec3>(config.natives.entity_coords, car, true);
    const Vec3 f = start.forward;
    const float along = (now.x - start.position.x) * f.x + (now.y - start.position.y) * f.y;
    if (along < -15.0f) return true;
    for (const float side : kParkedAside) {
        for (float back = 20.0f; back <= 52.0f; back += 8.0f) {
            const Vec3 spot = parking(start.position, start.forward, side, back);
            if (closest(spot, 3.0f, 0, car).valid()) continue;
            invoke<void>(config.natives.set_dynamic, car, true);
            invoke<void>(kSetFixed, car); // a wreck may burn
            invoke<void>(kSetCoords, car, spot, false, false, false, 0.0f);
            invoke<void>(kSetHeading, car, heading_of(f));
            return true;
        }
    }
    return false;
}

void Session::await_car(float dt, const Scene& scene, const Config& config) {
    time_ += dt;
    if (!scene.in_world && !scene.paused) return end("stopped", "the game is loading");
    if (phase_ == Phase::Ordering) {
        if (!invoke<bool>(kModelLoaded, model_)) {
            if (time_ > 15.0f) end("failed", "the model did not load");
            return;
        }
        if (!fresh_ && !closest(goal_.position, 8.0f, model_, scene.vehicle).valid()) bring_parked(goal_.position, scene.vehicle);
        // One that is there already will do.
        if (closest(goal_.position, 8.0f, model_, scene.vehicle).valid()) {
            phase_ = Phase::Appearing;
            return;
        }
        switch (spawn::vehicle(entity::image(), model_, goal_.position, heading_of(goal_.forward))) {
        case spawn::Answer::Busy:
            if (time_ > 20.0f) end("failed", "the game's queue stays busy");
            return;
        case spawn::Answer::Refused: return end("failed", "the game refused the car");
        case spawn::Answer::Unavailable: return end("failed", "the game's queue was not found, or it faulted");
        case spawn::Answer::Taken: break;
        }
        phase_ = Phase::Appearing;
        time_ = 0.0f;
        return;
    }
    if (phase_ == Phase::Clearing) { // the car the player came in is moved only once it is empty
        if (scene.vehicle == made_) {
            const bool clear = !old_.valid() || !invoke<bool>(config.natives.entity_exists, old_) || set_aside(old_, config);
            return end(clear ? "finished" : "failed", clear ? "seated in the new car" : "no room for the car before it");
        }
        if (time_ > 4.0f) end("failed", "the player is not in the new car");
        return;
    }
    const auto car = closest(goal_.position, 8.0f, model_, scene.vehicle);
    if (!car.valid()) {
        if (time_ > 10.0f) end("failed", "the car did not appear");
        return;
    }
    if (time_ < 0.5f) return; // let it settle on its wheels
    mtlog::writef("Test driver: made %016llX:%016llX.", static_cast<unsigned long long>(car.high), static_cast<unsigned long long>(car.low));
    invoke<void>(kIntoVehicle, scene.ped, car, std::int32_t{-1});
    made_ = car;
    old_ = scene.vehicle;
    phase_ = Phase::Clearing;
    time_ = 0.0f;
}

// Always, however it ended: or the car hangs in the air and the game goes on loading the wrong place.
void Session::stop_loading() {
    if (!loading_) return;
    loading_ = false;
    invoke<void>(kStopLoading);
    invoke<void>(kClearFocus);
    invoke<void>(kFreeze, vehicle_, false);
}

void Session::travel(float dt, const Scene& scene, const Config& config) {
    time_ += dt;
    if (!(scene.vehicle == vehicle_)) return end("failed", "another car");
    invoke<void>(kDensity, 0.0f);
    if (phase_ == Phase::Loading) {
        invoke<void>(kAskGround, goal_.position);
        const bool there = invoke<bool>(kSceneLoaded) && invoke<bool>(kGroundLoaded, goal_.position);
        ready_ = there ? ready_ + 1 : 0;
        if (ready_ < 5 || time_ < 0.5f) {
            if (time_ > kLongestLoad) end("failed", "the ground there did not load, the car stays here");
            return;
        }
        put_back({{goal_.position.x, goal_.position.y, goal_.position.z + 0.5f, 0.0f}, goal_.forward}, scene, config);
        invoke<bool>(kOnGround, scene.vehicle, true, std::int32_t{0}, true);
        stop_loading();
        phase_ = Phase::Arriving;
        time_ = 0.0f;
        return;
    }
    if (time_ < 2.5f) return;
    Vec3 at;
    char text[160];
    const bool known = locate(scene, config, at, true);
    std::snprintf(text, sizeof(text), "the car is at %.2f %.2f %.2f, heading %.3f, %.2f m/s", at.x, at.y, at.z, heading_of(scene.forward), scene.car.speed);
    // Crooked or still moving: it landed on something.
    const float turned = std::remainder(heading_of(scene.forward) - heading_of(goal_.forward), 6.2831853f);
    end(known && distance(at, goal_.position) < 3.0f && std::fabs(turned) < 0.05f && scene.car.speed < 0.3f ? "finished" : "failed", text);
}

void Session::put_back(const Place& place, const Scene& scene, const Config& config) {
    invoke<void>(config.natives.set_dynamic, scene.vehicle, true); // asleep it would not move
    invoke<void>(kSetFixed, scene.vehicle);
    invoke<void>(kSetCoords, scene.vehicle, place.position, false, false, false, 0.0f);
    invoke<void>(kSetHeading, scene.vehicle, heading_of(place.forward));
    invoke<void>(config.natives.set_velocity, scene.vehicle, Vec3{});
}

void Session::run(const std::string& text, const Scene& scene, const Config& config) {
    std::string error;
    auto script = parse_script(text, error);
    if (!script) return answer("failed", error);
    if (const char* const why = obstacle(scene)) return answer("failed", why);
    if (wanted(scene)) return answer("crashed", "the police are after the player");
    if (!pad_hook::virtual_supported()) return answer("failed", "the controller is not hooked yet: press a pedal once");
    const auto& b = config.bindings;
    if (!keys::pad_buttons(b.shift_up) || !keys::pad_buttons(b.shift_down) || !keys::pad_buttons(b.clutch))
        return answer("failed", "the controller needs buttons for the clutch and for shifting up and down");
    script_ = std::move(*script);
    path_.clear();
    if (script_.steering == Steering::Path) {
        path_ = parse_path(read_file(folder() / (script_.path + ".path")));
        if (path_.empty()) return answer("failed", "there is no path " + script_.path);
    }
    if (!script_.place.empty()) {
        Place place;
        if (!read_place(script_.place, place)) return answer("failed", "there is no place " + script_.place);
        Vec3 at;
        if (!locate(scene, config, at, true)) return answer("failed", "the position of this car was not found");
        if (distance(at, place.position) > kFarthest) return answer("failed", "the place is too far away: go there first");
        if (!natives::available(kSetCoords) || !natives::available(kSetHeading) || !natives::available(kSetFixed))
            return answer("failed", "this build cannot move the car");
        put_back(place, scene, config);
    }
    ignored_by_police(true, scene.ped);
    if (host_.prepare) host_.prepare();
    phase_ = Phase::Settling;
    time_ = still_ = 0.0f;
    vehicle_ = scene.vehicle;
    controls_ = {};
    controls_.brake = 1.0f;
    work_pad(controls_, config);
    answer("running", "settling");
}

void Session::work_pad(const Controls& c, const Config& config) {
    const auto& b = config.bindings;
    std::uint16_t buttons{};
    if (c.clutch) buttons |= keys::pad_buttons(b.clutch);
    if (c.up) buttons |= keys::pad_buttons(b.shift_up);
    if (c.down) buttons |= keys::pad_buttons(b.shift_down);
    if (c.start) buttons |= keys::pad_buttons(b.engine_start);
    if (c.handbrake) buttons |= keys::pad_buttons(b.handbrake);
    pad_hook::set_virtual({input::to_gameinput(buttons), c.brake, c.gas, c.steer, c.look});
}

void Session::settle(float dt, const Scene& scene, const Config& config) {
    time_ += dt;
    still_ = scene.car.speed < 0.05f && scene.engine_runs ? still_ + dt : 0.0f;
    work_pad(controls_, config);
    if (time_ > kLongestSettle) return end("failed", scene.engine_runs ? "the car does not come to rest" : "the engine does not run");
    if (time_ < 1.0f || still_ < 0.5f) return;
    if (!script_.place.empty())
        if (const auto what = in_the_way(scene, config); !what.empty()) return end("crashed", what);
    const auto now = platform::local_time().date;
    char stamp[32]{};
    std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &now);
    file_ = "drive-" + (script_.name.empty() ? std::string("test") : script_.name) + "-" + stamp + ".csv";
    if (host_.record && !host_.record(file_)) return end("failed", "could not write the recording");
    CarState car = scene.car;
    Vec3 at;
    car.placed = locate(scene, config, at);
    car.x = at.x;
    car.y = at.y;
    phase_ = Phase::Driving;
    driver_.start(script_, path_, car);
    answer("running", "driving");
}

void Session::drive(float dt, const Scene& scene, const Config& config) {
    CarState car = scene.car;
    Vec3 at;
    car.placed = locate(scene, config, at);
    car.x = at.x;
    car.y = at.y;
    const int before = driver_.step();
    controls_ = driver_.update(dt, car);
    if (driver_.state() == Driver::State::Finished) return end("finished", "");
    if (driver_.state() == Driver::State::Crashed) {
        char text[120];
        std::snprintf(text, sizeof(text), "hit something in step %s, at %.1f %.1f", driver_.step_name(), at.x, at.y);
        return end("crashed", text);
    }
    if (driver_.state() == Driver::State::Failed) {
        char text[200];
        std::snprintf(text, sizeof(text), "step %s was not done in time: gear %d, %.0f rpm, %.1f m/s, %s", driver_.step_name(), car.gear,
            car.rpm, car.speed, car.stalled ? "stalled" : "engine on");
        return end("failed", text);
    }
    work_pad(controls_, config);
    if (driver_.step() != before) answer("running", "driving");
}

void Session::tick(float dt, const Scene& scene, const Config& config) {
    if (unsent_) {
        const auto path = folder() / "status.json";
        auto fresh = path;
        fresh += ".tmp";
        unsent_ = platform::replace_file(fresh, path) != 0;
    }
    look_in_ -= dt;
    if (look_in_ <= 0.0f) {
        look_in_ = 0.25f;
        read_request(scene, config);
    }
    calm_ = busy() && phase_ != Phase::Tracing ? 0.0f : calm_ + dt;
    if (calm_ > kPoliceBack) ignored_by_police(false, {});
    if (phase_ == Phase::Idle) return;
    if (phase_ == Phase::Loading || phase_ == Phase::Arriving) return travel(dt, scene, config);
    if (phase_ == Phase::Ordering || phase_ == Phase::Appearing || phase_ == Phase::Clearing) return await_car(dt, scene, config);
    if (phase_ == Phase::Tracing) return follow_player(scene, config);
    if (pad_hook::virtual_touched()) {
        ignored_by_police(false, {});
        return end("stopped", "the player took over");
    }
    if (!(scene.vehicle == vehicle_)) return end("stopped", "another car");
    if (const char* const why = obstacle(scene)) return end("stopped", why);
    if (wanted(scene)) return end("crashed", "the police are after the player");
    if (natives::available(kDensity)) invoke<void>(kDensity, 0.0f);
    if (phase_ == Phase::Settling) settle(dt, scene, config);
    else drive(dt, scene, config);
}

} // namespace dev
