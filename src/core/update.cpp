#include "core/update.hpp"

#include <charconv>

namespace update {

std::string problem_page(std::string_view version) {
    return std::string(kIssuesPage) + "/new?template=bug.yml&version=" + std::string(version);
}
std::string idea_page() { return std::string(kIssuesPage) + "/new?template=idea.yml"; }

std::optional<Version> parse_version(std::string_view text) {
    if (!text.empty() && text.front() == 'v') text.remove_prefix(1);
    Version version;
    int* const parts[]{&version.major, &version.minor, &version.patch};
    for (int i = 0; i < 3; ++i) {
        if (i > 0) {
            if (text.empty() || text.front() != '.') return std::nullopt;
            text.remove_prefix(1);
        }
        if (text.empty() || text.front() == '-') return std::nullopt;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), *parts[i]);
        if (error != std::errc{}) return std::nullopt;
        text.remove_prefix(static_cast<std::size_t>(end - text.data()));
    }
    return text.empty() ? std::optional(version) : std::nullopt;
}

std::string to_string(const Version& v) {
    return std::to_string(v.major) + "." + std::to_string(v.minor) + "." + std::to_string(v.patch);
}

// Inside a text, such as the notes of the release, the quotes would have backslashes.
std::optional<Version> latest_release(std::string_view json) {
    constexpr std::string_view kKey = "\"tag_name\"", kSpace = " \t\r\n";
    auto at = json.find(kKey);
    if (at == std::string_view::npos) return std::nullopt;
    at = json.find_first_not_of(kSpace, at + kKey.size());
    if (at == std::string_view::npos || json[at] != ':') return std::nullopt;
    at = json.find_first_not_of(kSpace, at + 1);
    if (at == std::string_view::npos || json[at] != '"') return std::nullopt;
    const auto end = json.find('"', at + 1);
    return end == std::string_view::npos ? std::nullopt : parse_version(json.substr(at + 1, end - at - 1));
}

} // namespace update
