#pragma once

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

// Whether the game's engine runs at all. A car can be found with its engine off, such as one left stalled, and the start
// can fail. Then the gearbox has to know, or the start key would do nothing.
class EngineWatch {
public:
    // `thinks_running`: what the gearbox believes.
    void update(float rpm, float idle_rpm, bool thinks_running, bool cranking, float dt) {
        const bool known = idle_rpm > 0.0f;
        running_ = known && rpm >= kRuns * idle_rpm;
        stopped_ = known && rpm < kStands * idle_rpm && thinks_running && !cranking; // false for NaN
        time_ = stopped_ ? time_ + dt : 0.0f;
    }
    void give_up() { hopeless_ = true; } // it was tried: do not go on by itself
    [[nodiscard]] bool running() const noexcept { return running_; }
    [[nodiscard]] bool stopped() const noexcept { return stopped_; }        // at this moment, though it should run
    [[nodiscard]] bool off() const noexcept { return stopped_ && !hopeless_ && time_ >= kWait; } // the game did not start it either
    [[nodiscard]] bool waiting() const noexcept { return stopped_ && !hopeless_; }

private:
    static constexpr float kRuns = 0.8f, kStands = 0.1f; // of idle
    static constexpr float kWait = 1.0f;                 // seconds the game has to start it when the player gets in
    bool running_{}, stopped_{}, hopeless_{};
    float time_{};
};

} // namespace trans
