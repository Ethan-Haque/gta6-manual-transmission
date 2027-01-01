#pragma once

// Manual transmission state machine. Pure logic: no game or Windows calls, so it is unit tested.
// Gears: -1 reverse, 0 neutral, 1..top forward. RPM values are fractions of redline (0..1).
namespace trans {

constexpr int kReverse = -1;
constexpr int kNeutral = 0;
constexpr int kMaxGears = 10;
constexpr int kNoGear = -2; // nothing selected

struct GearboxConfig {
    int top_gear = 6;                    // used when the game does not report one
    bool auto_clutch = false;            // a sequential box: no clutch pedal, and the engine never stalls
    bool stalling = true;
    float clutch_shift_threshold = 0.6f; // pedal travel needed to change gear
    float stall_engagement = 0.75f;      // clutch engagement at which the engine is coupled to the wheels
    float stall_rpm = 0.12f;             // wheel-coupled RPM below which the engine lugs
    float stall_time = 0.4f;             // seconds of lugging before the engine stalls
                                         // (both only while the engine is not simulated, see launch.hpp)
    float launch_throttle = 0.06f;       // up to this throttle pulling away can stall
    float reverse_max_speed = 11.0f;     // m/s forwards; reverse is refused above this, however fast the car slides sideways
    float top_speed = 55.0f;             // m/s; starting estimate, raised as faster speeds are seen
    float idle_rpm = 0.2f;
    float shift_light_rpm = 0.9f;        // in cars whose own redline is not known; another value counts in all, see redline.hpp
    float auto_clutch_time = 0.25f;      // seconds the simulated clutch stays down after a shift
    bool clutchless_shifts = false;      // without the pedal a gear goes in once the revs match it
    bool lever_grind = false;            // the clutch let out before the lever is home: the gear does not go in
    bool straight_to_first = true;       // nearly standing, a shift down goes straight to first, with the clutch in
    bool ignore_extra_tap = true;        // and one more quick tap down after that does nothing, see kExtraTap
    bool reverse_to_first = false;       // with the clutch in, a shift up from reverse skips neutral
    bool start_with_gas = true;          // with the clutch in or in neutral, gas starts a stalled engine as the start button does
};

struct DriverInput {
    bool shift_up{};
    bool shift_down{};
    bool neutral{};
    bool engine_start{};
    int select{kNoGear};   // straight to this gear
    float clutch_pedal{};  // 0 released (engaged) .. 1 fully pressed (disengaged)
    float throttle{};      // 0..1
};

struct VehicleSnapshot {
    float gear_rpm[kMaxGears + 1]{}; // 0..1 and above: engine speed the road asks for in each gear, 0 when unknown
    bool free_revs{};      // out of gear only the pedal moves the revs, so the player can match them
    float forward{}; // signed m/s, negative when rolling backwards
    float speed{};         // m/s, magnitude
    float game_rpm{-1.0f}; // 0..1 when the game's RPM field is known, otherwise negative
    float wheel_rpm{-1.0f}; // 0..1: engine speed the wheels ask for in this gear, negative when unknown
    bool engine_simulated{}; // launch.hpp decides when the engine stalls
    bool engine_died{};      // and it has
    bool no_engine{};      // nothing is known of the engine, see limited.hpp: it cannot stall
    int game_top_gear{-1}; // from the game's handling data when known, otherwise negative
    float redline{};       // 0..1: where the shift light of this car comes on, 0: at shift_light_rpm
    float lever_time{};    // seconds this car's lever takes from one gear to the next
};

enum class Event { None, Shifted, ShiftRefused, TooFastForReverse, Stalled, Started, StartRefused,
    OnTheGas,       // it does not come out of gear under load without the clutch
    TooFastForGear, // the engine cannot turn that fast
    Ground,         // the revs did not match in time: left in neutral
    Rushed };       // the clutch came out before the lever was home: the gear waits for matching revs, or the clutch

struct GearboxOutput {
    int gear{kNeutral};
    int pending{kNeutral};  // a gear on its way in, kNeutral for none
    bool lever{};           // with the clutch: it goes in by itself, whatever the revs
    float engagement{1.0f}; // clutch engagement to apply: 0 open .. 1 closed
    float rpm{};            // for the HUD
    bool engine_on{true};
    bool shift_light{};
    bool auto_shift{};      // the last shift was made without the pedal: match the revs for the player
    Event event{Event::None};
};

// With auto_clutch: gas above this closes the clutch, and pulling away is helped from here on.
constexpr float kAutoClutchThrottle = 0.03f;

// Shifting without the pedal: up to this much gas a gear comes out, and the next one has so long to go in.
constexpr float kClutchlessThrottle = 0.15f;
constexpr float kClutchlessTime = 0.8f; // seconds
constexpr float kClutchlessLever = 0.5f; // of the lever's time: the load is off it, and the revs may not be missed on the way
constexpr float kLeverGrace = 0.08f;     // seconds the clutch may come out before the lever is home
// A shift this long before the clutch still counts. Of 1100 recorded taps 23 came up to 0.11 s too early: the best 15, up to 0.035 s, go in.
constexpr float kEarlyShift = 0.04f; // seconds

// A missed gear is forgotten below this: the next shift counts from neutral.
constexpr float kForgetMiss = 4.5f; // m/s

// Below this a shift down goes straight to first: after a crash, say, still in a high gear.
constexpr float kFirstSpeed = 4.0f; // m/s
// One more tap down within this time is left out: it was meant for the next gear down, not for neutral.
constexpr float kExtraTap = 0.4f; // seconds

// Gas from here on starts a stalled engine, with start_with_gas.
constexpr float kStartGas = 0.25f;

class Gearbox {
public:
    explicit Gearbox(GearboxConfig config = {}) : config_(config) {}

    // Called when the player takes the wheel. Always starts in neutral so an idle car
    // does not stall the moment it is entered. The top speed learned from the last car is forgotten.
    void reset(bool engine_running = true);
    GearboxOutput update(float dt, const DriverInput& input, const VehicleSnapshot& vehicle);

    // The game's engine was found off, or running after all.
    void set_running(bool running) noexcept { stalled_ = !running; lug_timer_ = 0.0f; }

    [[nodiscard]] int gear() const noexcept { return gear_; }
    [[nodiscard]] bool stalled() const noexcept { return stalled_; }
    [[nodiscard]] float learned_top_speed() const noexcept { return top_speed_; }
    [[nodiscard]] int top_gear(const VehicleSnapshot& vehicle) const noexcept;
    // RPM the wheels would force on the engine in this gear with the clutch fully closed.
    [[nodiscard]] float wheel_rpm(float speed, int gear, int top_gear) const noexcept;

    void set_config(const GearboxConfig& config) { config_ = config; }
    [[nodiscard]] const GearboxConfig& config() const noexcept { return config_; }

private:
    [[nodiscard]] bool too_fast_for_reverse(const VehicleSnapshot& vehicle) const noexcept { return vehicle.forward > config_.reverse_max_speed; }
    // As try_shift, but a shift just ahead of the clutch is kept instead of refused.
    Event start_shift(const DriverInput& input, const VehicleSnapshot& vehicle, bool clutch_ready);
    Event try_shift(const DriverInput& input, const VehicleSnapshot& vehicle, bool clutch_ready);
    // Shifts without the pedal: is this gear in the reach of the revs, and has it just gone in or been missed?
    [[nodiscard]] Event try_clutchless(int target, const DriverInput& input, const VehicleSnapshot& vehicle);
    Event update_pending(float dt, const VehicleSnapshot& vehicle, bool clutch_ready);
    // Starts the lever on its way, out of whatever gear it is in.
    void move_lever(int target, float seconds, bool with_clutch) noexcept;
    void forget_pending() noexcept {
        pending_ = missed_from_ = origin_ = kNeutral;
        lever_ = rushed_ = false;
        gap_known_ = false;
    }
    // The engine turns as this gear asks, or went past that since the last update.
    [[nodiscard]] bool revs_meet(const VehicleSnapshot& vehicle) noexcept;

    GearboxConfig config_;
    int gear_{kNeutral};
    int pending_{kNeutral};     // the lever pushes against this gear, waiting for the revs
    int origin_{kNeutral};      // the gear it came out of
    int missed_from_{kNeutral}; // the same after a miss: the next up or down counts from here
    float pending_time_{};
    bool lever_{};              // it was started with the clutch: only the lever's own time counts
    bool rushed_{};             // it was let go too early: it leans on the gear for as long as it takes
    float gap_{};               // engine speed above what the gear asks for, at the last update
    bool gap_known_{};
    float lever_left_{};        // seconds until the lever is home
    float lever_grace_{};       // seconds the clutch may be out by then
    bool stalled_{};
    bool gas_used_{};           // this press of the gas has started the engine once: an engine that fails is not asked for ever
    float lug_timer_{};
    float auto_clutch_timer_{};
    bool auto_open_{};          // auto_clutch holds the clutch open: standing or crawling without gas
    bool fresh_{};              // no update since reset
    float since_clutch_{99.0f}; // seconds since the clutch was last pressed far enough to shift
    bool auto_shift_{};
    DriverInput early_{};       // a shift made without the clutch, kept in case it comes after all
    float early_left_{};        // seconds it still counts, 0 for none
    Event early_event_{};       // why it was refused, told when the time is up
    float extra_tap_{};         // seconds for which one tap down is left out, see kExtraTap
    float top_speed_{-1.0f};
};

const char* gear_label(int gear); // "R", "N", "1".."10"

} // namespace trans
