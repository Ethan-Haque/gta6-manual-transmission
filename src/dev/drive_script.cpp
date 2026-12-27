#include "dev/drive_script.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <utility>

namespace dev {
namespace {

constexpr float kLongestStep = 120.0f;

std::string_view trim(std::string_view s) {
    constexpr std::string_view kSpace = " \t\r";
    const auto first = s.find_first_not_of(kSpace);
    return first == std::string_view::npos ? std::string_view{} : s.substr(first, s.find_last_not_of(kSpace) - first + 1);
}

std::vector<std::string_view> words(std::string_view s) {
    std::vector<std::string_view> out;
    for (s = trim(s); !s.empty(); s = trim(s)) {
        const auto end = std::min(s.find_first_of(" \t"), s.size());
        out.push_back(s.substr(0, end));
        s.remove_prefix(end);
    }
    return out;
}

std::optional<float> number(std::string_view s) {
    float value{};
    const auto [end, error] = std::from_chars(s.data(), s.data() + s.size(), value);
    if (error != std::errc{} || end != s.data() + s.size() || !std::isfinite(value)) return std::nullopt;
    return value;
}

std::optional<float> number(std::string_view s, float low, float high) {
    const auto value = number(s);
    return value && *value >= low && *value <= high ? value : std::nullopt;
}

// Revs: 3000, or 45% of the engine's highest.
std::optional<float> revs(std::string_view s, bool& share) {
    share = s.ends_with('%');
    if (share) s.remove_suffix(1);
    const auto value = number(s, 0.0f, share ? 120.0f : 20000.0f);
    return value && share ? std::optional(*value / 100.0f) : value;
}

std::optional<int> gear(std::string_view s) {
    if (s == "R") return -1;
    if (s == "N") return 0;
    const auto value = number(s, 1.0f, 10.0f);
    return value && *value == std::floor(*value) ? std::optional(static_cast<int>(*value)) : std::nullopt;
}

bool parse_condition(std::string_view text, Step& step) {
    constexpr std::pair<std::string_view, Quantity> kNames[]{{"time", Quantity::Time}, {"rpm", Quantity::Rpm},
        {"wheel", Quantity::Wheel}, {"speed", Quantity::Speed}, {"gear", Quantity::Gear}, {"stalled", Quantity::Stalled},
        {"clutch", Quantity::Engagement}, {"done", Quantity::Done}};
    const auto w = words(text);
    if (w.size() != 3) return false;
    const auto* name = std::find_if(std::begin(kNames), std::end(kNames), [&](const auto& n) { return n.first == w[0]; });
    if (name == std::end(kNames)) return false;
    Condition c;
    c.quantity = name->second;
    if (w[1] == ">") c.compare = Compare::Above;
    else if (w[1] == "<") c.compare = Compare::Below;
    else if (w[1] == "=") c.compare = Compare::Equal;
    else return false;
    if (c.quantity == Quantity::Gear) {
        const auto value = gear(w[2]);
        if (!value) return false;
        c.value = static_cast<float>(*value);
    } else {
        const bool engine = c.quantity == Quantity::Rpm || c.quantity == Quantity::Wheel;
        const auto value = engine ? revs(w[2], c.share) : number(w[2]);
        if (!value) return false;
        c.value = *value;
    }
    step.until.push_back(c);
    return true;
}

bool parse_gas(const std::vector<std::string_view>& w, Step& step) {
    if ((w.size() == 2 || w.size() == 3) && w[1] == "match") {
        step.gas_value = 1.0f;
        if (w.size() == 3) { // missed on purpose: a share of the revs that match
            if (w[2].empty() || w[2].back() != '%') return false;
            const auto share = number(w[2].substr(0, w[2].size() - 1), 50.0f, 150.0f);
            if (!share) return false;
            step.gas_value = *share / 100.0f;
        }
        step.gas = Gas::Match;
        return true;
    }
    const auto value = w.size() == 2 ? number(w[1], 0.0f, 1.0f) : std::nullopt;
    if (!value) return false;
    step.gas = Gas::Fixed;
    step.gas_value = *value;
    return true;
}

bool parse_action(std::string_view text, Step& step) {
    const auto w = words(text);
    if (w.empty()) return false;
    const auto what = w[0];
    if (w.size() == 1) {
        if (what == "up") step.up = true;
        else if (what == "down") step.down = true;
        else if (what == "start") step.start = true;
        else return false;
        return true;
    }
    if (what == "gas") return parse_gas(w, step);
    if (w.size() != 2) return false;
    const auto value = w[1];
    if (what == "clutch" && (value == "in" || value == "out")) step.clutch = value == "in";
    else if (what == "handbrake" && (value == "on" || value == "off")) step.handbrake = value == "on";
    else if (what == "steer" && value == "auto") step.steer_auto = true;
    else if (what == "steer") { step.steer = number(value, -1.0f, 1.0f); return step.steer.has_value(); }
    else if (what == "look") { step.look = number(value, -1.0f, 1.0f); return step.look.has_value(); }
    else if (what == "brake") { step.brake = number(value, 0.0f, 1.0f); return step.brake.has_value(); }
    else if (what == "gear") { step.gear = gear(value); return step.gear.has_value(); }
    else if (what == "speed" && value == "path") step.gas = Gas::PathSpeed;
    else if (what == "speed" || what == "revs") {
        const auto target = what == "speed" ? number(value, 0.0f, 150.0f) : revs(value, step.gas_share);
        if (!target) return false;
        step.gas = what == "speed" ? Gas::Speed : Gas::Revs;
        step.gas_value = *target;
    } else return false;
    return true;
}

// Splits at a separator; every part is handed on.
template<typename F>
bool each(std::string_view text, std::string_view separator, F&& take) {
    for (;;) {
        const auto at = text.find(separator);
        if (!take(trim(text.substr(0, at)))) return false;
        if (at == std::string_view::npos) return true;
        text.remove_prefix(at + separator.size());
    }
}

const char* parse_step(std::string_view line, Script& script) {
    const auto colon = line.find(':');
    if (colon == std::string_view::npos) return "a step needs a name and a colon";
    Step step;
    step.name = trim(line.substr(0, colon));
    if (!valid_name(step.name)) return "not a name for a step";
    auto rest = trim(line.substr(colon + 1));
    const auto max = rest.rfind("max ");
    const auto seconds = max == std::string_view::npos ? std::nullopt : number(trim(rest.substr(max + 4)), 0.01f, kLongestStep);
    if (!seconds) return "a step ends with max and its longest time in seconds (up to 120)";
    step.max = *seconds;
    rest = trim(rest.substr(0, max));
    if (const auto until = rest.find("until "); until != std::string_view::npos) {
        if (!each(rest.substr(until + 6), " and ", [&](std::string_view part) { return parse_condition(part, step); }))
            return "condition not understood";
        rest = trim(rest.substr(0, until));
    }
    if (!rest.empty() && !each(rest, ",", [&](std::string_view part) { return parse_action(part, step); }))
        return "action not understood";
    if (step.up && step.down) return "up and down at once";
    if (step.gear && (step.up || step.down)) return "gear and up or down at once";
    script.steps.push_back(std::move(step));
    return nullptr;
}

const char* parse_line(std::string_view line, Script& script) {
    const auto w = words(line);
    if (w[0] == "step") return parse_step(line.substr(4), script);
    if (w.size() != 2) return "not understood";
    if (w[0] == "name" || w[0] == "place" || w[0] == "follow") {
        if (!valid_name(w[1])) return "not a name";
        (w[0] == "name" ? script.name : w[0] == "place" ? script.place : script.path) = w[1];
        if (w[0] == "follow") script.steering = Steering::Path;
    } else if (w[0] == "device" && (w[1] == "controller" || w[1] == "keyboard")) {
        script.keyboard = w[1] == "keyboard";
    } else if (w[0] == "card" && (w[1] == "on" || w[1] == "off")) {
        script.quiet = w[1] == "off";
    } else if (w[0] == "hold" && (w[1] == "heading" || w[1] == "nothing")) {
        script.steering = w[1] == "heading" ? Steering::Heading : Steering::None;
    } else {
        return "not understood";
    }
    return nullptr;
}

template<typename F>
void each_line(std::string_view text, F&& take) {
    for (int count = 1; !text.empty(); ++count) {
        const auto end = std::min(text.find('\n'), text.size());
        auto line = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        line = trim(line.substr(0, line.find_first_of(";#")));
        if (!line.empty() && !take(line, count)) return;
    }
}

} // namespace

bool valid_name(std::string_view name) {
    return !name.empty() && name.size() <= 40 && std::all_of(name.begin(), name.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
    });
}

std::optional<Script> parse_script(std::string_view text, std::string& error) {
    Script script;
    error.clear();
    each_line(text, [&](std::string_view line, int count) {
        const char* const wrong = parse_line(line, script);
        if (wrong) error = "line " + std::to_string(count) + ": " + wrong;
        return wrong == nullptr;
    });
    if (error.empty() && script.steps.empty()) error = "no steps";
    if (!error.empty()) return std::nullopt;
    return script;
}

std::vector<PathPoint> parse_path(std::string_view text) {
    std::vector<PathPoint> points;
    bool good = true;
    each_line(text, [&](std::string_view line, int) {
        const auto w = words(line);
        const auto x = w.size() == 3 ? number(w[0]) : std::nullopt;
        const auto y = w.size() == 3 ? number(w[1]) : std::nullopt;
        const auto speed = w.size() == 3 ? number(w[2], 0.0f, 150.0f) : std::nullopt;
        good = x && y && speed;
        if (good) points.push_back({*x, *y, *speed});
        return good;
    });
    if (!good || points.size() < 2) points.clear();
    return points;
}

} // namespace dev
