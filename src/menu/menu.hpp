#pragma once

#include "config.hpp"
#include "dev_state.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// The in-game menu: its pages, and moving through them. Pure logic, unit tested; hud/menu_view.cpp
// draws it. Runs on the game thread and changes the settings directly; the developer pages
// (dev_pages.cpp) show a DebugState. What the menu cannot do itself it answers with a MenuAction for the mod to carry out.
namespace menu {

// XINPUT_GAMEPAD_* masks of the buttons the menu uses.
constexpr std::uint16_t kUp = 0x0001, kDown = 0x0002, kLeft = 0x0004, kRight = 0x0008, kA = 0x1000, kB = 0x2000,
    kX = 0x4000, kY = 0x8000;
constexpr std::uint16_t kDirections = kUp | kDown | kLeft | kRight;

// What is held right now. The runner turns the keyboard into a pad too, so an arrow key arrives
// both as a key and as a pad button.
struct Input {
    bool open_key{};
    bool up{}, down{}, left{}, right{}, select{}, back{}, reset{}; // keys
    std::uint16_t pad{};                                  // buttons, before the mod hides any
    std::uint16_t open_combo{};                           // buttons that open the menu together, 0 for none
    std::uint16_t layer{};                                // a combo with this one opens at once: it does nothing else
    bool open_dev_key{};                                  // these two open the developer pages
    std::uint16_t open_dev_combo{};
    std::vector<keys::Binding> held;                      // everything held, only filled while listening()
};

struct MenuAction {
    enum class Kind { AutomapStart, AutomapApply, AutomapStop, EngineTest, Record, StopTest, AssignField, ClearField,
        ScanStart, ScanFilter, ScanClear, Freeze, Unfreeze, ReloadSettings, RumbleTest,
        CheckUpdate, GetUpdate, ReportProblem, SuggestIdea, OpenLogFolder };
    Kind kind{};
    mod::Field field{};                          // AssignField, ClearField
    FieldSpec spec;                              // AssignField, Freeze, Unfreeze
    ValueType type{ValueType::F32};              // ScanStart
    re::Filter filter{};                         // ScanFilter
    double a{}, b{};                             // ScanFilter; the value of Freeze is a
};

// What the scanner's pages are set to.
struct ScanSettings {
    ValueType type{ValueType::F32};
    double a{1.0}, b{};
    int step{3};          // index of how much left and right change a value: 1
};

struct Place {
    int page{};
    int cursor{};
    int field{};          // for the page of one field
    FieldSpec spec;       // for the page of one candidate
};

struct Row {
    std::string label;
    std::string value;
    std::string glyphs;   // the value as pictures of keys and buttons, see hud/glyphs.hpp; empty if it has none
    std::string help;
    float fill{-1.0f};    // 0..1 for a slider, negative for none
    bool adjustable{};    // left and right change it
    bool opens{};         // leads to another page
    bool dim{};           // has no effect at the moment
    // Only of the row the cursor is on, for the line at the bottom:
    std::string press;    // what select does, empty for nothing
    std::string reset;    // the same for the reset button
};

struct View {
    bool open{};
    bool pad{};           // show controller buttons in the hints
    std::string title;
    std::vector<Row> rows;
    int cursor{};
    int depth{};          // 0 on the first page
    bool listening{};     // waits for a new key or button: the others do nothing
};

class Menu {
public:
    struct Result {
        bool changed{};       // a setting changed
        std::optional<MenuAction> action; // for the mod to do
    };
    // `allowed`: the player is in the world. Opens, moves and closes the menu.
    Result update(const Input& input, float dt, bool allowed, Config& config, const mod::DebugState& state = {});
    void close();
    [[nodiscard]] bool is_open() const noexcept { return !stack_.empty(); }
    [[nodiscard]] View view(const Config& config, const mod::DebugState& state = {}) const;
    // A page with live values of scan candidates is open.
    [[nodiscard]] bool shows_candidates() const noexcept;
    // Pad buttons that belong to the menu now: neither the game nor the gearbox may see them. A
    // button stays captured until it is let go, so the press that closes the menu does nothing else.
    [[nodiscard]] std::uint16_t captured() const noexcept { return captured_; }

    // Waiting for a new key or button, or for it to be let go: nothing pressed now is for driving.
    [[nodiscard]] bool listening() const noexcept { return listen_ != Listen::No; }

private:
    // Release: until everything is let go. Press: for something new. Settle: for a key that comes a moment after the
    // pad button the runner makes of it. Drain: until the new one is let go.
    enum class Listen { No, Release, Press, Settle, Drain };
    bool update_listening(const Input& input, float dt, Config& config);
    // Buttons held together for a moment; true once per hold.
    struct Combo {
        float time{};
        bool held{}, done{};
        bool update(const Input& input, std::uint16_t buttons, float dt);
    };
    std::vector<Place> stack_;
    ScanSettings scan_;
    Combo open_combo_, dev_combo_;
    std::uint16_t held_{};       // logical buttons of the last update
    std::uint16_t captured_{};
    bool open_key_held_{}, dev_key_held_{}, pad_mode_{};
    float repeat_{};
    Listen listen_{};
    float listen_time_{};
    keys::Binding heard_{};
    std::string note_;            // shown instead of the help until the cursor moves
};

} // namespace menu
