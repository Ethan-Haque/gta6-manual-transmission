#pragma once

#include <algorithm>

// The starter motor. Pure logic, unit tested.
//
// Told to start, the game's engine stands at 0 rpm until the starter has turned it, longer for a truck. Until it runs it
// is no running engine with too few revs: letting the clutch out early must not count as stalling it.
namespace trans {

class Starter {
public:
    enum class Result { None, Again, Instantly, Running, GaveUp }; // Again: ask the game once more. Instantly: without the starter

    void begin() { *this = Starter{}; cranking_ = true; }
    void stop() { cranking_ = false; }
    [[nodiscard]] bool cranking() const noexcept { return cranking_; }
    [[nodiscard]] float time() const noexcept { return time_; } // seconds since the start was asked for

    Result update(float rpm, float idle_rpm, float dt) {
        if (!cranking_) return Result::None;
        time_ += dt;
        if (idle_rpm > 0.0f && rpm >= kRuns * idle_rpm) {
            cranking_ = false;
            return Result::Running;
        }
        if (time_ < kPatience * static_cast<float>(tries_)) return Result::None;
        if (tries_ > kTries) {
            cranking_ = false;
            return Result::GaveUp;
        }
        return tries_++ < kTries ? Result::Again : Result::Instantly;
    }

private:
    static constexpr float kRuns = 0.8f;     // of idle
    static constexpr float kPatience = 1.2f; // seconds for each try: once it turns, a semi runs after 0.8 (recorded)
    static constexpr int kTries = 4;         // with the starter, and then one without

    bool cranking_{};
    float time_{};
    int tries_{1};
};

// A clutch let out while the starter turns has to wait for the engine. Closed all at once the moment it catches, it stalled
// the engine 0.23 s later (logged). So it stays open until the engine idles, and then comes in as a button let out does.
class StartClutch {
public:
    struct Input {
        bool starting{};      // the starter turns the engine
        bool standing{};      // the car: a rolling one drags its dead engine along instead
        float pedal{};        // 0 released .. 1 pressed
        float rpm{};
        float idle_rpm{};
        float bite{};         // engagement at which it starts to grip
        float release_time{}; // seconds to come in from there
    };

    // The most the clutch may close, 0..1.
    float update(const Input& in, float dt) {
        if (in.starting && in.standing) {
            *this = StartClutch{};
            active_ = true;
            return 0.0f;
        }
        const float bite = std::clamp(in.bite, 0.0f, 0.9f);
        // In the player's hands again: from here the pedal alone decides.
        if (!active_ || in.starting || (!in.standing && !caught_) || in.pedal > 1.0f - bite) return release();
        if (!caught_) {
            waited_ += dt;
            caught_ = in.rpm >= kIdles * in.idle_rpm || !(waited_ < kPatience); // also NaN
            if (!caught_) return 0.0f;
            closed_ = bite;
        }
        if (!(in.release_time > 0.0f)) return release();
        closed_ += dt / in.release_time;
        return closed_ < 1.0f ? closed_ : release(); // also NaN
    }
    void reset() { *this = StartClutch{}; }
    [[nodiscard]] bool active() const noexcept { return active_; }

private:
    static constexpr float kIdles = 0.95f;   // of idle
    static constexpr float kPatience = 0.5f; // seconds: it must never stay open

    float release() {
        reset();
        return 1.0f;
    }

    bool active_{}, caught_{};
    float waited_{}, closed_{};
};

// Whether the game's engine runs at all. A car can be found with its engine off, such as one left stalled, and the start
// can fail. Then the gearbox has to know, or the start key would do nothing.
class EngineWatch {
public:
    // The player gets in. A parked car starts as they sit down, by the game's doing or ours, also one they left stalled.
    // `game_starts`: only the game may, as after a hotwiring, and it gets the same time for it.
    void enter(bool starts_itself, bool game_starts = false) {
        *this = EngineWatch{};
        may_start_ = starts_itself;
        if (starts_itself || game_starts) wait_ = kEntryWait;
    }
    // `thinks_running`: what the gearbox believes. `seated`: at the wheel, not still climbing in or already out, when the
    // engine may well stand.
    void update(float rpm, float idle_rpm, bool thinks_running, bool cranking, float dt, bool seated = true) {
        const bool known = idle_rpm > 0.0f;
        running_ = known && rpm >= kRuns * idle_rpm;
        stopped_ = known && rpm < kStands * idle_rpm && thinks_running && !cranking; // false for NaN
        turning_ = known && rpm >= kStands * idle_rpm && !running_ && !thinks_running;
        time_ = stopped_ && seated ? time_ + dt : 0.0f;
        if (running_) {
            ran_ = true;
            wait_ = kWait;
        }
        starting_ = known && !ran_ && thinks_running && !hopeless_ && since_ < wait_;
        if (seated) since_ += dt;
    }
    void give_up() { hopeless_ = true; } // it was tried: do not go on by itself
    [[nodiscard]] bool running() const noexcept { return running_; }
    [[nodiscard]] bool stopped() const noexcept { return stopped_; }        // at this moment, though it should run
    [[nodiscard]] bool off() const noexcept { return stopped_ && !hopeless_ && time_ >= wait_; } // the game did not start it either
    // The game has had its chance: start it for the player.
    [[nodiscard]] bool wants_start() const noexcept { return may_start_ && stopped_ && !ran_ && !hopeless_ && time_ >= kSettled; }
    [[nodiscard]] bool waiting() const noexcept { return stopped_ && !hopeless_; }
    // The game's own starter may be at work: as with ours, there is nothing to stall yet.
    [[nodiscard]] bool starting() const noexcept { return starting_; }
    [[nodiscard]] bool turning() const noexcept { return turning_; } // the game starts it after all

private:
    static constexpr float kRuns = 0.8f, kStands = 0.1f; // of idle
    static constexpr float kWait = 1.0f;                 // seconds until an engine that stands counts as off
    static constexpr float kEntryWait = 3.5f;            // the game has taken 3.1 from the first sign of getting in (logged)
    static constexpr float kSettled = 0.5f;              // seconds in the seat
    bool running_{}, stopped_{}, turning_{}, starting_{}, ran_{}, hopeless_{}, may_start_{};
    float time_{}, since_{}, wait_{kWait};
};

} // namespace trans
