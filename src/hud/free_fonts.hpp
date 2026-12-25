#pragma once

#include <string_view>

// The fonts that ship with the Linux version (assets/fonts, SIL Open Font License), for the Windows fonts that
// theme.cpp asks for.
namespace theme {

constexpr const char* free_font(std::string_view windows_file) {
    if (windows_file == "segoeui.ttf") return "Barlow-Regular.ttf";
    if (windows_file == "seguisb.ttf") return "Barlow-SemiBold.ttf";
    if (windows_file == "bahnschrift.ttf") return "BarlowSemiCondensed-Medium.ttf";
    return "";
}

} // namespace theme
