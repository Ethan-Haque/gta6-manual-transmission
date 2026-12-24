#pragma once

#include "config.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// The in-game menu: its pages, and moving through them. Pure logic, unit tested; hud/menu_view.cpp
// draws it. Runs on the game thread and changes the settings directly.
namespace menu {

// XINPUT_GAMEPAD_* masks of the buttons the menu uses.
constexpr std::uint16_t kUp = 0x0001, kDown = 0x0002, kLeft = 0x0004, kRight = 0x0008, kA = 0x1000, kB = 0x2000,
    kX = 0x4000, kY = 0x8000;
constexpr std::uint16_t kDirections = kUp | kDown | kLeft | kRight;

// What is held right now. The runner turns the keyboard into a pad too, so an arrow key arrives
// both as a key and as a pad button.
struct Input {
    bool open_key{};
    bool up{}, down{}, left{}, right{}, select{}, back{}; // keys
    std::uint16_t pad{};                                  // buttons, before the mod hides any
    std::uint16_t open_combo{};                           // buttons that open the menu together, 0 for none
};

struct Row {
    std::string label;
    std::string value;
    std::string help;
    float fill{-1.0f};    // 0..1 for a slider, negative for none
    bool adjustable{};    // left and right change it
    bool opens{};         // leads to another page
    bool dim{};           // has no effect at the moment
};

struct View {
    bool open{};
    bool pad{};           // show controller buttons in the hints
    std::string title;
    std::vector<Row> rows;
    int cursor{};
    int depth{};          // 0 on the first page
};

class Menu {
public:
    struct Result {
        bool changed{};       // a setting changed
        bool toggle_panel{};  // the developer panel was picked
    };
    // `allowed`: the player is in the world. Opens, moves and closes the menu.
    Result update(const Input& input, float dt, bool allowed, Config& config);
    void close();
    [[nodiscard]] bool is_open() const noexcept { return !stack_.empty(); }
    [[nodiscard]] View view(const Config& config) const;
    // Pad buttons that belong to the menu now: neither the game nor the gearbox may see them. A
    // button stays captured until it is let go, so the press that closes the menu does nothing else.
    [[nodiscard]] std::uint16_t captured() const noexcept { return captured_; }

private:
    struct Place { int page; int cursor; };
    std::vector<Place> stack_;
    std::uint16_t held_{};       // logical buttons of the last update
    std::uint16_t captured_{};
    bool open_key_held_{}, combo_done_{}, pad_mode_{};
    float combo_time_{};
    float repeat_{};
};

} // namespace menu
