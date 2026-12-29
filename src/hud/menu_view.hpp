#pragma once

#include "hud/gauge.hpp"
#include "menu/menu.hpp"

// Draws the in-game menu in the look of the game's own pause menu.
namespace menu_view {

struct Animation {
    float shown{};      // 0 closed .. 1 open
    float cursor{-1.0f}; // row the highlight is at, eased
    int top{};          // first row in view, on pages that do not fit
    float scroll{};     // the same, eased
    std::string title;
    menu::View last;    // still drawn while it fades out
};

// True while something is on screen.
bool draw(const menu::View& view, Animation& animation);

// A short tip in the top left corner, as the game shows its own.
void draw_hint(const std::string& text, float alpha);

struct LessonAnimation {
    float shown{};
    float fresh{};      // 1 when there is a new list .. 0
    float beside{};     // taken on the left of the gauge
    menu::Lesson::Tip last; // still drawn while it fades out
};

// The step of the driving lesson, beside the gauge. True while something is on screen.
bool draw_lesson(const menu::Lesson::Tip& tip, const gauge::Place& gauge, LessonAnimation& animation);

} // namespace menu_view
