#pragma once

#include <string_view>

// The programs that run the game. Pure logic, unit tested.
namespace runners {

inline constexpr std::wstring_view kPrograms[]{
    L"vodka.exe",
    L"larp.exe", L"larp-znver5.exe", // LARP and LarpMoreBetter (LMB)
    L"victory-amd.exe",              // VIctory Bogdy
};

constexpr wchar_t lower(wchar_t c) { return c >= L'A' && c <= L'Z' ? static_cast<wchar_t>(c + (L'a' - L'A')) : c; }

// Whole names only: the launchers (vodka-launcher.exe) do not hold the game.
constexpr bool is_runner(std::wstring_view program) {
    for (const auto known : kPrograms) {
        if (known.size() != program.size()) continue;
        bool same = true;
        for (std::size_t i = 0; i < known.size(); ++i) same = same && lower(program[i]) == known[i];
        if (same) return true;
    }
    return false;
}

} // namespace runners
