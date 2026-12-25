#pragma once

#include "core/field_spec.hpp"
#include "re/scanner.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// Finds the drivetrain fields on its own while the player drives on the game's automatic box.
// It samples every byte and float of the vehicle and keeps statistics, then scores:
//   gear   u8 in 0..10, steps by +-1, higher values at higher speeds, 0/1 at a standstill
//   rpm    f32 that idles near 0.1..0.4 and rises with throttle at a standstill,
//          and drops right after each upshift
//   clutch f32 that sits near 1 while driving and dips around each gear change
//          (or the inverse: near 0, rising around each change)
//   throttle f32 that follows the player's throttle input
// Pure logic over snapshots, so it is unit tested with simulated driving.
namespace re {

struct AutomapProgress {
    float seconds{};
    std::size_t samples{};
    std::size_t idle_samples{};    // standstill, no throttle
    std::size_t rev_samples{};     // standstill, throttle > 0.5
    std::size_t moving_samples{};
    std::size_t gear_candidates{};
    std::size_t rpm_candidates{};
    std::size_t clutch_candidates{};
};

struct AutomapPick {
    FieldSpec spec;
    float score{};      // 0..1, how well it fits
    double value{};     // latest value
    int changes{};      // gear: changes seen; clutch: dips seen
};

struct AutomapResult {
    AutomapProgress progress;
    std::optional<AutomapPick> gear;
    std::optional<AutomapPick> next_gear;
    std::vector<FieldSpec> gear_copies; // change together with the gear, in the same samples
    std::optional<AutomapPick> rpm;
    std::optional<AutomapPick> clutch;
    bool clutch_inverted{};  // 0 = engaged, 1 = open
    std::optional<AutomapPick> throttle;
    int highest_gear_seen{};
    bool ready_to_apply{}; // gear is confident (and rpm if revs were sampled)
};

// One changing float near the gear, for diagnosing fields the scorer missed.
struct FloatSummary {
    FieldSpec spec;
    float min{}, max{}, mean{};
    int dips{}, dips_near_shift{};   // falls from >=0.95 to <0.9
    int rises{}, rises_near_shift{}; // climbs from <=0.05 to >0.1
};

class Automapper {
public:
    void start(const Snapshot& first);
    void stop();
    // time: seconds since start (monotonic). speed: m/s. throttle: 0..1 from the player's input.
    void sample(const Snapshot& snapshot, float time, float speed, float throttle);
    [[nodiscard]] AutomapResult result() const;
    [[nodiscard]] bool active() const noexcept { return active_; }
    // Changing floats in the region that holds `anchor` (up to 80), for the log.
    [[nodiscard]] std::vector<FloatSummary> summarize_region(const FieldSpec& anchor) const;

private:
    struct Event { float time; float value; };

    struct GearCandidate {
        std::uint32_t region, offset;
        std::uint8_t last;
        bool alive{true};
        std::uint16_t bad_steps{};
        float speed_sum[11]{};
        std::uint32_t count[11]{};
        std::uint32_t standstill{}, standstill_ok{};
        std::vector<Event> changes; // time and new value
    };
    enum class Kind { Rpm, Clutch, Throttle };
    struct FloatCandidate {
        std::uint32_t region, offset;
        float last;
        bool alive{true};
        float min{1e9f}, max{-1e9f};
        double sum{};
        std::uint32_t n{};
        double idle_sum{}, rev_sum{};
        std::uint32_t idle_n{}, rev_n{};
        std::uint32_t moving_n{}, moving_high{}, moving_low{};
        double on_sum{}, off_abs{};      // throttle input > 0.5 / < 0.05
        std::uint32_t on_n{}, off_n{};
        std::vector<float> drops; // rpm: sharp falls; others: dips from >=0.95 to <0.9
        std::vector<float> rises; // climbs from <=0.05 to >0.1
        bool dipped{}, risen{};
    };

    struct Key { bool entity; std::uint32_t component; };
    const Region* region(const Snapshot& snapshot, std::uint32_t index) const;
    FieldSpec spec(std::uint32_t region, std::uint32_t offset, ValueType type) const;
    float gear_score(const GearCandidate& c) const;
    std::vector<float> upshift_times(const GearCandidate& gear) const;

    bool active_{};
    float time_{};
    AutomapProgress progress_;
    std::vector<Key> keys_;
    std::vector<GearCandidate> gears_;
    std::vector<FloatCandidate> rpms_;
    std::vector<FloatCandidate> clutches_;
    std::vector<FloatCandidate> throttles_;
    std::vector<float> gear_change_times() const;
    const GearCandidate* best_gear(float* score = nullptr) const;
};

} // namespace re
