#include "re/automap.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>

namespace re {
namespace {

constexpr int kMaxGear = 10;
constexpr std::size_t kMaxEvents = 400;      // more changes than this is a counter, not a gear
constexpr std::uint32_t kMinSamplesPerGear = 15;
constexpr float kStandstill = 0.5f;          // m/s
constexpr float kMoving = 3.0f;              // m/s
constexpr float kRpmDrop = 0.08f;            // fall between samples that counts as a drop
constexpr float kRpmMax = 1.6f;

float read_f32(const Region& region, std::uint32_t offset) {
    float value{};
    std::memcpy(&value, region.bytes.data() + offset, sizeof(value));
    return value;
}

// Fraction of `events` that have one of `anchors` within [anchor + before, anchor + after].
float near_fraction(const std::vector<float>& events, const std::vector<float>& anchors, float before, float after) {
    if (events.empty() || anchors.empty()) return 0.0f;
    std::size_t hits = 0;
    for (const float e : events) {
        for (const float a : anchors) {
            if (e >= a + before && e <= a + after) { ++hits; break; }
        }
    }
    return static_cast<float>(hits) / static_cast<float>(events.size());
}

// Fraction of `anchors` that have an event within [anchor + before, anchor + after].
float recall(const std::vector<float>& anchors, const std::vector<float>& events, float before, float after) {
    if (anchors.empty()) return 0.0f;
    std::size_t hits = 0;
    for (const float a : anchors) {
        for (const float e : events) {
            if (e >= a + before && e <= a + after) { ++hits; break; }
        }
    }
    return static_cast<float>(hits) / static_cast<float>(anchors.size());
}

template<typename T>
void prune(std::vector<T>& candidates) {
    candidates.erase(std::remove_if(candidates.begin(), candidates.end(), [](const T& c) { return !c.alive; }),
        candidates.end());
}

} // namespace

const Region* Automapper::region(const Snapshot& snapshot, std::uint32_t index) const {
    if (index >= keys_.size()) return nullptr;
    const auto& key = keys_[index];
    for (const auto& r : snapshot) {
        if (r.entity == key.entity && (r.entity || r.component == key.component)) return &r;
    }
    return nullptr;
}

FieldSpec Automapper::spec(std::uint32_t region, std::uint32_t offset, ValueType type) const {
    FieldSpec s;
    s.type = type;
    s.offset = offset;
    if (region < keys_.size()) {
        s.entity = keys_[region].entity;
        s.component = keys_[region].component;
    }
    return s;
}

void Automapper::start(const Snapshot& first) {
    stop();
    active_ = true;
    for (const auto& r : first) {
        const auto index = static_cast<std::uint32_t>(keys_.size());
        keys_.push_back({r.entity, r.component});
        for (std::uint32_t offset = 0; offset < r.bytes.size(); ++offset) {
            const std::uint8_t v = r.bytes[offset];
            if (v <= kMaxGear) {
                GearCandidate c{index, offset, v};
                gears_.push_back(std::move(c));
            }
        }
        for (std::uint32_t offset = 0; offset + 4 <= r.bytes.size(); offset += 4) {
            const float f = read_f32(r, offset);
            if (!std::isfinite(f) || f < -0.01f) continue;
            if (f <= kRpmMax) rpms_.push_back(FloatCandidate{index, offset, f});
            if (f <= 1.01f) clutches_.push_back(FloatCandidate{index, offset, f});
        }
        for (std::uint32_t offset = 0; offset + 4 <= r.bytes.size(); offset += 4) {
            const float f = read_f32(r, offset);
            if (std::isfinite(f) && f >= -1.01f && f <= 1.01f) throttles_.push_back(FloatCandidate{index, offset, f});
        }
    }
}

void Automapper::stop() {
    active_ = false;
    time_ = 0.0f;
    progress_ = {};
    keys_.clear();
    gears_.clear();
    rpms_.clear();
    clutches_.clear();
    throttles_.clear();
}

void Automapper::sample(const Snapshot& snapshot, float time, float speed, float throttle) {
    if (!active_) return;
    time_ = time;
    speed = std::fabs(speed);
    const bool standstill = speed < kStandstill;
    const bool idle = standstill && throttle < 0.05f;
    const bool rev = standstill && throttle > 0.5f;
    const bool moving = speed > kMoving;
    ++progress_.samples;
    progress_.idle_samples += idle;
    progress_.rev_samples += rev;
    progress_.moving_samples += moving;

    // Region lookup once per sample instead of once per candidate.
    std::vector<const Region*> regions(keys_.size());
    for (std::uint32_t i = 0; i < keys_.size(); ++i) regions[i] = region(snapshot, i);

    for (auto& c : gears_) {
        if (!c.alive) continue;
        const Region* r = regions[c.region];
        if (!r || c.offset >= r->bytes.size()) { c.alive = false; continue; }
        const std::uint8_t v = r->bytes[c.offset];
        if (v > kMaxGear) { c.alive = false; continue; }
        if (v != c.last) {
            if (std::abs(static_cast<int>(v) - static_cast<int>(c.last)) > 1 && ++c.bad_steps > 3) { c.alive = false; continue; }
            if (c.changes.size() >= kMaxEvents) { c.alive = false; continue; }
            c.changes.push_back({time, static_cast<float>(v)});
            c.last = v;
        }
        c.speed_sum[v] += speed;
        ++c.count[v];
        if (standstill) {
            ++c.standstill;
            c.standstill_ok += v <= 1;
        }
    }

    auto sample_float = [&](FloatCandidate& c, Kind kind) {
        if (!c.alive) return;
        const Region* r = regions[c.region];
        if (!r || c.offset + 4 > r->bytes.size()) { c.alive = false; return; }
        const float f = read_f32(*r, c.offset);
        const float low = kind == Kind::Throttle ? -1.01f : -0.01f;
        const float high = kind == Kind::Rpm ? kRpmMax : 1.01f;
        if (!std::isfinite(f) || f < low || f > high) { c.alive = false; return; }
        c.min = std::min(c.min, f);
        c.max = std::max(c.max, f);
        c.sum += f;
        ++c.n;
        if (idle) { c.idle_sum += f; ++c.idle_n; }
        if (rev) { c.rev_sum += f; ++c.rev_n; }
        if (moving) { ++c.moving_n; c.moving_high += f >= 0.95f; c.moving_low += f <= 0.05f; }
        if (throttle > 0.5f) { c.on_sum += f; ++c.on_n; }
        // GTA 6 keeps brake as negative throttle (-1 when braking), so only the positive
        // part counts against a candidate while the player is off the throttle.
        if (throttle < 0.05f) { c.off_abs += std::max(f, 0.0f); ++c.off_n; }
        if (kind == Kind::Rpm) {
            if (f < c.last - kRpmDrop) c.drops.push_back(time);
        } else {
            if (!c.dipped && f < 0.9f && c.last >= 0.9f) { c.dipped = true; c.drops.push_back(time); }
            else if (c.dipped && f >= 0.95f) c.dipped = false;
            if (!c.risen && f > 0.1f && c.last <= 0.1f) { c.risen = true; c.rises.push_back(time); }
            else if (c.risen && f <= 0.05f) c.risen = false;
        }
        // Throttle may legitimately change often (the player's foot); others may not.
        if (kind != Kind::Throttle && (c.drops.size() > kMaxEvents || c.rises.size() > kMaxEvents)) c.alive = false;
        if (c.drops.size() > 4 * kMaxEvents || c.rises.size() > 4 * kMaxEvents) c.alive = false;
        c.last = f;
    };
    for (auto& c : rpms_) sample_float(c, Kind::Rpm);
    for (auto& c : clutches_) sample_float(c, Kind::Clutch);
    for (auto& c : throttles_) sample_float(c, Kind::Throttle);

    if (progress_.samples % 64 == 0) {
        prune(gears_);
        prune(rpms_);
        prune(clutches_);
        prune(throttles_);
    }
}

float Automapper::gear_score(const GearCandidate& c) const {
    if (!c.alive || c.changes.size() < 4) return 0.0f;
    if (time_ > 20.0f && static_cast<float>(c.changes.size()) / time_ > 1.0f) return 0.0f; // too lively

    float previous_mean = -1.0f;
    int distinct = 0, pairs = 0, increasing = 0;
    for (int v = 1; v <= kMaxGear; ++v) {
        if (c.count[v] < kMinSamplesPerGear) continue;
        const float mean = c.speed_sum[v] / static_cast<float>(c.count[v]);
        if (previous_mean >= 0.0f) {
            ++pairs;
            increasing += mean > previous_mean + 0.5f;
        }
        previous_mean = mean;
        ++distinct;
    }
    if (distinct < 2 || pairs == 0) return 0.0f;
    const float monotonic = static_cast<float>(increasing) / static_cast<float>(pairs);
    const float standstill = c.standstill >= 10 ? static_cast<float>(c.standstill_ok) / static_cast<float>(c.standstill) : 0.5f;
    const float coverage = std::min(1.0f, static_cast<float>(distinct) / 3.0f);
    const float activity = std::min(1.0f, static_cast<float>(c.changes.size()) / 6.0f);
    const float bad = std::pow(0.8f, static_cast<float>(c.bad_steps));
    return monotonic * standstill * coverage * activity * bad;
}

std::vector<float> Automapper::upshift_times(const GearCandidate& gear) const {
    std::vector<float> times;
    float previous = -1.0f;
    for (const auto& e : gear.changes) {
        if (previous >= 1.0f && e.value > previous) times.push_back(e.time);
        previous = e.value;
    }
    return times;
}

const Automapper::GearCandidate* Automapper::best_gear(float* score_out) const {
    float best = 0.0f;
    for (const auto& c : gears_) best = std::max(best, gear_score(c));
    if (score_out) *score_out = best;
    if (best <= 0.0f) return nullptr;
    // Equal-scoring copies are common. The real gear follows "next gear", so pick the one
    // whose changes come last on average.
    const GearCandidate* gear{};
    float latest = -1.0f;
    for (const auto& c : gears_) {
        if (gear_score(c) < best - 0.05f) continue;
        float sum = 0.0f;
        for (const auto& e : c.changes) sum += e.time;
        const float mean = sum / static_cast<float>(c.changes.size());
        if (mean > latest) { latest = mean; gear = &c; }
    }
    return gear;
}

std::vector<float> Automapper::gear_change_times() const {
    std::vector<float> times;
    if (const auto* gear = best_gear()) for (const auto& e : gear->changes) times.push_back(e.time);
    return times;
}

std::vector<FloatSummary> Automapper::summarize_region(const FieldSpec& anchor) const {
    std::vector<FloatSummary> out;
    std::optional<std::uint32_t> region;
    for (std::uint32_t i = 0; i < keys_.size(); ++i) {
        if (keys_[i].entity == anchor.entity && (anchor.entity || keys_[i].component == anchor.component)) region = i;
    }
    if (!region) return out;
    const auto changes = gear_change_times();
    for (const auto& c : throttles_) {
        if (!c.alive || c.region != *region || c.n == 0 || c.max - c.min < 0.01f) continue;
        FloatSummary s;
        s.spec = spec(c.region, c.offset, ValueType::F32);
        s.min = c.min;
        s.max = c.max;
        s.mean = static_cast<float>(c.sum / c.n);
        s.dips = static_cast<int>(c.drops.size());
        s.dips_near_shift = static_cast<int>(std::lround(near_fraction(c.drops, changes, -0.8f, 0.5f) * c.drops.size()));
        s.rises = static_cast<int>(c.rises.size());
        s.rises_near_shift = static_cast<int>(std::lround(near_fraction(c.rises, changes, -0.8f, 0.5f) * c.rises.size()));
        out.push_back(s);
        if (out.size() >= 80) break;
    }
    return out;
}

AutomapResult Automapper::result() const {
    AutomapResult result;
    result.progress = progress_;
    result.progress.seconds = time_;
    for (const auto& c : gears_) result.progress.gear_candidates += c.alive;
    for (const auto& c : rpms_) result.progress.rpm_candidates += c.alive;
    for (const auto& c : clutches_) result.progress.clutch_candidates += c.alive;
    if (!active_) return result;

    // ---- gear ----
    float best = 0.0f;
    const GearCandidate* gear = best_gear(&best);
    // Fields next to the gear (same component) are preferred when scores are close.
    // An exact copy of the raw input can outscore the car's own throttle (which the box cuts
    // during shifts), so the bonus is large enough to cover that.
    // "Next to the gear" means next_gear's component when there is one: next_gear cannot be a
    // display copy (it changes before the gear), so its component is the drivetrain's home.
    std::optional<std::uint32_t> home;
    auto near_gear = [&](std::uint32_t region) { return home && region == *home ? 0.25f : 0.0f; };
    std::vector<float> gear_changes, upshifts;
    if (gear) {
        result.gear = AutomapPick{spec(gear->region, gear->offset, ValueType::U8), best,
            static_cast<double>(gear->last), static_cast<int>(gear->changes.size())};
        for (int v = kMaxGear; v >= 1; --v) {
            if (gear->count[v] >= kMinSamplesPerGear) { result.highest_gear_seen = v; break; }
        }
        for (const auto& e : gear->changes) gear_changes.push_back(e.time);
        upshifts = upshift_times(*gear);

        // next_gear: another good candidate whose changes are matched by a gear change to the
        // same value up to 0.8 s later. Exact copies of the gear (lead 0) also qualify, so
        // prefer the one that leads the most: that is the box's "next gear".
        const GearCandidate* next{};
        float next_score = 0.0f, next_lead = -1.0f;
        for (const auto& c : gears_) {
            if (&c == gear) continue;
            const float score = gear_score(c);
            if (score < 0.8f * best) continue;
            const auto n = c.changes.size(), g = gear->changes.size();
            if (n * 10 < g * 8 || n * 8 > g * 10) continue;
            std::size_t matched = 0;
            float lead_sum = 0.0f;
            for (const auto& e : c.changes) {
                for (const auto& ge : gear->changes) {
                    if (ge.value == e.value && ge.time >= e.time && ge.time <= e.time + 0.8f) {
                        ++matched;
                        lead_sum += ge.time - e.time;
                        break;
                    }
                }
            }
            if (matched * 10 < n * 8) continue;
            const float lead = lead_sum / static_cast<float>(matched);
            if (lead > next_lead + 1e-4f) { next = &c; next_score = score; next_lead = lead; }
        }
        if (next) {
            result.next_gear = AutomapPick{spec(next->region, next->offset, ValueType::U8), next_score,
                static_cast<double>(next->last), static_cast<int>(next->changes.size())};
        }
        // Copies: same changes, same values, same samples as the chosen gear.
        std::vector<const GearCandidate*> copies;
        for (const auto& c : gears_) {
            if (&c == gear || &c == next || c.changes.size() != gear->changes.size() || gear_score(c) < best - 0.05f) continue;
            bool same = true;
            for (std::size_t i = 0; i < c.changes.size() && same; ++i)
                same = c.changes[i].value == gear->changes[i].value && std::fabs(c.changes[i].time - gear->changes[i].time) < 1e-3f;
            if (same && copies.size() < 8) copies.push_back(&c);
        }
        home = next ? next->region : gear->region;
        // Of the gear and its copies, call the one in the home component "the gear".
        if (gear->region != *home) {
            for (auto& copy : copies) {
                if (copy->region == *home) std::swap(copy, gear);
                if (gear->region == *home) break;
            }
            result.gear->spec = spec(gear->region, gear->offset, ValueType::U8);
        }
        for (const auto* copy : copies) result.gear_copies.push_back(spec(copy->region, copy->offset, ValueType::U8));
    }

    // ---- rpm ----
    const bool revs_known = progress_.idle_samples >= 20 && progress_.rev_samples >= 10;
    float best_rpm = 0.0f;
    const FloatCandidate* rpm{};
    for (const auto& c : rpms_) {
        if (!c.alive || c.idle_n < 20) continue;
        const float idle_mean = static_cast<float>(c.idle_sum / c.idle_n);
        if (idle_mean < 0.08f || idle_mean > 0.45f) continue;
        // Pinned near 1 at every road speed: that is a clutch, even if it slips at idle.
        if (c.moving_n >= 60 && c.moving_high * 10 >= c.moving_n * 8) continue;
        float rev_score = 0.5f;
        if (revs_known) {
            if (c.rev_n < 10) continue;
            const float rise = static_cast<float>(c.rev_sum / c.rev_n) - idle_mean;
            rev_score = std::clamp(rise / 0.4f, 0.0f, 1.0f);
        }
        float drop_score = 0.5f;
        if (upshifts.size() >= 2) {
            const float r = recall(upshifts, c.drops, -0.2f, 0.8f);
            const float p = c.drops.empty() ? 0.0f : near_fraction(c.drops, upshifts, -0.8f, 0.2f);
            drop_score = r * (0.5f + 0.5f * p);
        }
        const float score = rev_score * (0.3f + 0.7f * drop_score);
        if (score > best_rpm) { best_rpm = score; rpm = &c; }
    }
    if (rpm && best_rpm >= 0.25f) {
        result.rpm = AutomapPick{spec(rpm->region, rpm->offset, ValueType::F32), best_rpm,
            static_cast<double>(rpm->last), static_cast<int>(rpm->drops.size())};
    }

    // ---- clutch: near 1 and dipping at shifts, or inverted: near 0 and rising at shifts ----
    if (gear_changes.size() >= 3) {
        float best_rank = 0.0f, best_clutch = 0.0f;
        const FloatCandidate* clutch{};
        bool inverted = false;
        for (const auto& c : clutches_) {
            if (!c.alive || c.moving_n < 60) continue;
            // GTA's RPM sits near 1.0 under full throttle and dips at every shift, just like a
            // clutch. A clutch does not idle at RPM level, so anything that does is excluded.
            if (result.rpm && c.region == rpm->region && c.offset == rpm->offset) continue;
            if (c.idle_n >= 20) {
                const float idle_mean = static_cast<float>(c.idle_sum / c.idle_n);
                if (idle_mean > 0.08f && idle_mean < 0.45f) continue;
            }
            for (const bool inv : {false, true}) {
                const auto& events = inv ? c.rises : c.drops;
                if (events.size() < 3) continue;
                const float steady = static_cast<float>(inv ? c.moving_low : c.moving_high) / static_cast<float>(c.moving_n);
                if (steady < 0.8f) continue;
                const float r = recall(gear_changes, events, -0.5f, 0.8f);
                const float p = near_fraction(events, gear_changes, -0.8f, 0.5f);
                const float score = r * p * steady;
                const float rank = score + near_gear(c.region);
                if (rank > best_rank) { best_rank = rank; best_clutch = score; clutch = &c; inverted = inv; }
            }
        }
        if (clutch && best_clutch >= 0.4f) {
            result.clutch = AutomapPick{spec(clutch->region, clutch->offset, ValueType::F32), best_clutch,
                static_cast<double>(clutch->last), static_cast<int>((inverted ? clutch->rises : clutch->drops).size())};
            result.clutch_inverted = inverted;
        }
    }

    // ---- throttle: follows the player's throttle input ----
    {
        float best_rank = 0.0f, best_throttle = 0.0f;
        const FloatCandidate* throttle{};
        for (const auto& c : throttles_) {
            if (!c.alive || c.on_n < 30 || c.off_n < 30 || c.max - c.min < 0.5f) continue;
            const float on = std::clamp(static_cast<float>(c.on_sum / c.on_n), 0.0f, 1.0f);
            const float off = std::clamp(static_cast<float>(c.off_abs / c.off_n) * 2.0f, 0.0f, 1.0f);
            const float score = on * (1.0f - off);
            const float rank = score + near_gear(c.region);
            if (rank > best_rank) { best_rank = rank; best_throttle = score; throttle = &c; }
        }
        if (throttle && best_throttle >= 0.6f) {
            result.throttle = AutomapPick{spec(throttle->region, throttle->offset, ValueType::F32), best_throttle,
                static_cast<double>(throttle->last), 0};
        }
    }

    result.ready_to_apply = result.gear && result.gear->score >= 0.7f && result.gear->changes >= 6 &&
        result.highest_gear_seen >= 3;
    return result;
}

} // namespace re
