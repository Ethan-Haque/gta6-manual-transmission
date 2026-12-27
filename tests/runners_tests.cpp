#include "test.hpp"

#include "injector/runners.hpp"

TEST(runners_are_known_by_name) {
    for (const auto name : {L"vodka.exe", L"vodka-continued.exe", L"darner.exe", L"larp.exe", L"larp-znver5.exe", L"victory-amd.exe"}) CHECK(runners::is_runner(name));
    CHECK(runners::is_runner(L"VODKA.EXE"));
    CHECK(runners::is_runner(L"Larp-Znver5.exe"));
}

TEST(launchers_are_not_runners) {
    for (const auto name : {L"vodka-launcher.exe", L"vodka-continued-launcher.exe", L"larp-launcher.exe", L"larp", L"xlarp.exe", L"explorer.exe", L""})
        CHECK(!runners::is_runner(name));
}
