#pragma once

#include <compare>
#include <optional>
#include <string>
#include <string_view>

// Whether there is a newer version of the mod, and the pages on GitHub that the menu opens. Pure logic, unit tested.
namespace update {

inline constexpr const char* kLatestUrl = "https://api.github.com/repos/Ethan-Haque/gta6-manual-transmission/releases/latest";
inline constexpr const char* kDownloadPage = "https://github.com/Ethan-Haque/gta6-manual-transmission/releases/latest";
inline constexpr const char* kIssuesPage = "https://github.com/Ethan-Haque/gta6-manual-transmission/issues";
std::string problem_page(std::string_view version); // the form, with the version filled in
std::string idea_page();

struct Version {
    int major{}, minor{}, patch{};
    auto operator<=>(const Version&) const = default;
};
std::optional<Version> parse_version(std::string_view text); // "0.2.0" or "v0.2.0" and nothing else
std::string to_string(const Version& version);
// The version in GitHub's answer about the latest release.
std::optional<Version> latest_release(std::string_view json);

} // namespace update
