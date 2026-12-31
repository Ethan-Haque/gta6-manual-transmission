#pragma once

// Whether the player is getting out. The game counts them as in the car for 1.3 to 1.9 s more and stops the engine early in that time:
// what they press then is for walking. Pure logic, unit tested.
namespace trans {

class GettingOut {
public:
    enum class Told { Unknown, No, Yes }; // by the game's native

    // `climbing`: seen in what the game gives a rolling car, see ClimbingOut.
    bool update(Told told, bool at_wheel, bool climbing, float dt) {
        if (!at_wheel) {
            climbing_ = 0.0f;
            return on_ = false;
        }
        if (told == Told::No) understood_ = true;
        climbing_ = climbing ? climbing_ + dt : 0.0f;
        return on_ = (understood_ && told == Told::Yes) || climbing_ >= kSure;
    }
    // Another car. A native that never says no is not understood: the mod must not stay off because of it.
    void reset() noexcept { *this = GettingOut{}; }
    [[nodiscard]] bool on() const noexcept { return on_; }

private:
    static constexpr float kSure = 0.1f; // seconds: a handbrake just let go of looks the same for a moment
    bool understood_{}, on_{};
    float climbing_{};
};

} // namespace trans
