#pragma once

// Whether the player is getting out. The game counts them as in the car for 1.3 to 1.9 s more and stops the engine early in that time:
// what they press then is for walking. Pure logic, unit tested.
namespace trans {

class GettingOut {
public:
    enum class Told { Unknown, No, Yes }; // by the game's native

    // `climbing`: seen in what the game gives a rolling car, see ClimbingOut. A car that creeps with the clutch in gets the same, so it
    // starts nothing while the native says no. It took the clutch button from a player who stayed (logged).
    bool update(Told told, bool at_wheel, bool climbing, float dt) {
        denied_ = told == Told::No && !on_;
        if (!at_wheel) {
            climbing_ = 0.0f;
            return on_ = false;
        }
        if (told == Told::No) understood_ = true;
        climbing_ = climbing && !denied_ ? climbing_ + dt : 0.0f;
        return on_ = (understood_ && told == Told::Yes) || climbing_ >= kSure;
    }
    // Another car. A native that never says no is not understood: the mod must not stay off because of it.
    void reset() noexcept { *this = GettingOut{}; }
    [[nodiscard]] bool on() const noexcept { return on_; }
    [[nodiscard]] bool denied() const noexcept { return denied_; } // the game says the player stays

private:
    static constexpr float kSure = 0.1f; // seconds: a handbrake just let go of looks the same for a moment
    bool understood_{}, on_{}, denied_{};
    float climbing_{};
};

} // namespace trans
