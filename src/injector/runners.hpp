#pragma once

#include <string_view>

// The programs that run the game. Pure logic, unit tested.
namespace runners {

// Darner's launcher and the program with the game (native\darner.exe) have the same name. Only the second has this library.
inline constexpr std::wstring_view kDarner = L"darner.exe", kDarnerLibrary = L"darner_native.dll";

inline constexpr std::wstring_view kPrograms[]{
    L"vodka.exe", L"vodka-continued.exe",
    L"larp.exe", L"larp-znver5.exe", // LARP and LarpMoreBetter (LMB)
    L"victory-amd.exe",              // VIctory Bogdy
    kDarner,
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
