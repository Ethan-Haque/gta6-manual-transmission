#pragma once

// The starter motor. Pure logic, unit tested.
//
// Told to start, the game's engine stands at 0 rpm until the starter has turned it, longer for a truck. Until it runs it
// is no running engine with too few revs: letting the clutch out early must not count as stalling it.
namespace trans {

class Starter {
public:
    enum class Result { None, Again, Running, GaveUp }; // Again: ask the game once more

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
        if (tries_ >= kTries) {
            cranking_ = false;
            return Result::GaveUp;
        }
        ++tries_;
        return Result::Again;
    }

private:
    static constexpr float kRuns = 0.8f;     // of idle
    static constexpr float kPatience = 1.2f; // seconds for each try: once it turns, a semi runs after 0.8 (recorded)
    static constexpr int kTries = 4;

    bool cranking_{};
    float time_{};
    int tries_{1};
};

} // namespace trans
