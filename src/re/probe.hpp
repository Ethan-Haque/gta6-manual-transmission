#pragma once

// The F8 "Engine test": a fixed sequence that finds out what this game build lets the mod do to
// a parked car. Pure logic (no game calls): it says what to apply each frame, mod.cpp applies it
// and records the car's fields, so the result can be read from clutch-test.csv.
namespace re {

enum class ProbePhase { Baseline, ClutchOpen, RpmWrite, PowerZero, Velocity, Burnout, Settle, Done, Aborted };
const char* probe_phase_name(ProbePhase phase);

struct ProbeActions {
    bool override_pedals{true}; // the player's pedals are replaced for the whole test
    float throttle{};
    bool handbrake{};
    bool write_clutch{};        // hold the clutch field at 0 (open)
    bool write_rpm{};           // hold the rpm fields at kProbeRpm
    bool power_zero{};          // engine power multiplier 0
    bool nudge_back{};          // push the car backwards with the velocity native
    bool burnout{};
};

constexpr float kProbeRpm = 0.7f;
constexpr float kProbeBackSpeed = 1.0f; // m/s

class Probe {
public:
    void start();
    void abort();
    // Advances the sequence. Phases that apply throttle end early if the car drives off.
    ProbeActions update(float dt, float speed);

    [[nodiscard]] bool active() const noexcept { return phase_ != ProbePhase::Done && phase_ != ProbePhase::Aborted; }
    [[nodiscard]] ProbePhase phase() const noexcept { return phase_; }
    [[nodiscard]] float phase_time() const noexcept { return time_; }

private:
    void next();

    ProbePhase phase_{ProbePhase::Done};
    int step_{};
    float time_{};
};

} // namespace re
