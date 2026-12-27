#pragma once

#include "menu/menu.hpp"

#include <functional>
#include <optional>
#include <string>
#include <vector>

// How the menu's pages are described. Only for menu.cpp and dev_pages.cpp.
namespace menu {

enum PageId { kMain, kAssists, kFeel, kCars, kHud, kControls, kGears, kPad, kHelp, kAbout,
    kDeveloper, kAutomap, kFields, kField, kScanner, kCandidates, kCandidate, kFrozen, kDiagnostics };

struct Item {
    std::string label;
    std::string help;
    std::function<std::string(const Config&)> value;
    std::function<std::string(const Config&)> glyphs; // the same as pictures, see hud/glyphs.hpp
    std::function<void(Config&, int)> change;   // -1 left, 1 right, 0 select
    std::function<float(const Config&)> fill;
    std::function<const char*(const Config&)> dim; // why it has no effect at the moment, null if it has
    std::function<void(Config&)> reset;         // back to the default
    int page{-1};                               // select opens this page
    int field{};                                // ... about this field
    FieldSpec spec;                             // ... or this value
    bool select_only{};
    std::function<std::vector<keys::Binding>&(Bindings&)> binding; // select waits for a new key or button
    // What a press asks the mod to do, or changes in the scanner's own settings.
    std::function<std::optional<MenuAction>(int)> act;
    std::function<void(ScanSettings&, int)> tune;
    bool adjustable{};                          // `act` or `tune` works with left and right
    bool closes{};                              // the menu closes when `act` does something
};

struct Page {
    std::string title;
    std::vector<Item> items;
};

Item link(std::string label, std::string help, int page);
Item info(std::string label, std::string value, std::string help = {});
// `closes`: the menu closes when it is pressed.
Item button(std::string label, std::string help, MenuAction action, bool enabled = true, bool closes = false);
// `place` tells which field or value a page is about.
Page dev_page(const Place& place, const ScanSettings& scan, const mod::DebugState& state);

} // namespace menu
