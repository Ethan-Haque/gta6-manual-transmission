#pragma once

#include "trans/character.hpp"
#include "trans/gearbox.hpp"
#include "trans/redline.hpp"

#include <algorithm>
#include <cmath>

// The gears of a real manual box, fitted to a car of the game. Pure logic, unit tested.
//
// The game gives most cars the many gears of an automatic. A real box has its own steps between them: a close one keeps a small engine in
// its best revs, and an old pickup has a crawler first and long gaps. The steps are taken from real boxes. Top gear stays the game's, so
// the car is about as fast as before, and first gear stays near the game's, so it still pulls away.
namespace trans {

struct GearSet {
    int count{};                  // 0: the game's own gears
    float ratio[kMaxGears + 1]{}; // final drive included, from 1

    bool operator==(const GearSet&) const = default;
};

// Every gear against the top one, first to top. Null for a number of gears no real box is known for.
inline const float* real_steps(Kind kind, int gears) {
    static constexpr float kThree[]{2.60f, 1.55f, 1.0f};                      // column shift
    static constexpr float kFourClose[]{2.20f, 1.64f, 1.27f, 1.0f};           // Muncie M21
    static constexpr float kFourMuscle[]{2.52f, 1.88f, 1.46f, 1.0f};          // Muncie M20
    static constexpr float kFour[]{3.50f, 2.10f, 1.40f, 1.0f};
    static constexpr float kFourTruck[]{6.55f, 3.58f, 1.70f, 1.0f};           // SM465, with a crawler
    static constexpr float kFiveClose[]{4.17f, 2.35f, 1.61f, 1.16f, 1.0f};    // Toyota T50
    static constexpr float kFive[]{4.32f, 2.33f, 1.60f, 1.18f, 1.0f};
    static constexpr float kSixClose[]{4.14f, 2.87f, 2.07f, 1.57f, 1.24f, 1.0f};
    static constexpr float kSix[]{4.50f, 2.70f, 1.90f, 1.47f, 1.20f, 1.0f};
    static constexpr float kSixMuscle[]{4.40f, 2.95f, 2.10f, 1.58f, 1.23f, 1.0f};
    switch (gears) {
    case 3: return kThree;
    case 4: return kind == Kind::OldPickup ? kFourTruck : kind == Kind::Sixties ? kFourClose : kind == Kind::OldMuscle ? kFourMuscle : kFour;
    case 5: return kind == Kind::Economy || kind == Kind::OldSedan || kind == Kind::OldPickup ? kFive : kFiveClose;
    case 6: return kind == Kind::Supercar ? kSixClose : kind == Kind::ModernMuscle ? kSixMuscle : kSix;
    default: return nullptr;
    }
}

constexpr float kShortestFirst = 1.15f, kTallestFirst = 0.8f; // of the game's first gear

// Engines of the game make about 95 % of their peak torque or more from here up (recorded, share of the most they can turn).
constexpr float kStrongRevs = 0.5f;

// Moves the gears between the outer two, so that an upshift at the redline does not fall out of the strong revs. What a wide gap gives up
// goes to the others. If they are too far apart for that, all gaps become alike.
inline void close_gaps(GearSet& set, float redline, int from) {
    const float widest = std::log(redline / kStrongRevs);
    float gap[kMaxGears + 1]{}, total = 0.0f;
    for (int i = from; i < set.count; ++i) total += gap[i] = std::log(set.ratio[i] / set.ratio[i + 1]);
    const int gaps = set.count - from;
    if (gaps < 1 || !(widest > 0.0f)) return;
    if (total >= widest * static_cast<float>(gaps)) {
        for (int i = from; i < set.count; ++i) gap[i] = total / static_cast<float>(gaps);
    } else {
        for (int round = 0; round < gaps; ++round) { // making one wider can take it over the limit too
            float full = 0.0f, rest = 0.0f;
            for (int i = from; i < set.count; ++i) (gap[i] >= widest ? full : rest) += std::min(gap[i], widest);
            if (!(rest > 0.0f)) break;
            const float wider = (total - full) / rest;
            for (int i = from; i < set.count; ++i) gap[i] = gap[i] >= widest ? widest : gap[i] * wider;
        }
    }
    for (int i = set.count - 1; i > from; --i) set.ratio[i] = set.ratio[i + 1] * std::exp(gap[i]);
}

// `first` and `top` are the ratios of the game's outer gears, final drive included. `redline`: share of the engine's range, 0 when unknown.
inline GearSet fit_gears(Kind kind, int gears, float first, float top, float redline = 0.0f) {
    const float* steps = real_steps(kind, gears);
    if (!steps || !std::isfinite(first) || !std::isfinite(top) || !(top > 0.0f) || !(first > 1.2f * top)) return {};
    const float spread = first / top;
    const float wanted = std::max(1.2f, std::clamp(steps[0], kTallestFirst * spread, kShortestFirst * spread));
    const float stretch = std::log(wanted) / std::log(steps[0]); // the same shape, wider or closer
    GearSet set;
    set.count = gears;
    for (int i = 0; i < gears; ++i) set.ratio[i + 1] = top * std::pow(steps[i], stretch);
    // Nobody takes a crawler to the redline.
    close_gaps(set, redline > kStrongRevs && redline <= 1.0f ? redline : kUsualRedline, steps[0] > 6.0f ? 2 : 1);
    return set;
}

} // namespace trans
