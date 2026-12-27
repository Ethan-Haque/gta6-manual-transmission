#pragma once

// The code this mod looks for in the game, Scarlett 1.0.2.1. What each function does is told where it is hooked,
// in physics_hook.cpp. Whole prologues, so that other builds, where the arguments may differ, are refused.
namespace patterns {

inline constexpr const char* kUpdateClutchPattern =
    "41 57 41 56 41 54 56 57 55 53 48 81 EC C0 00 00 00 C5 78 29 BC 24 B0 00 00 00 "
    "C5 78 29 B4 24 A0 00 00 00 C5 78 29 AC 24 90 00 00 00 C5 78 29 A4 24 80 00 00 00 "
    "C5 78 29 5C 24 70 C5 78 29 54 24 60 C5 78 29 4C 24 50 C5 78 29 44 24 40 "
    "C5 F8 29 7C 24 30 C5 F8 29 74 24 20 48 89 CE";

inline constexpr const char* kUpdateGearPattern =
    "56 48 83 EC 70 C5 78 29 4C 24 60 C5 78 29 44 24 50 C5 F8 29 7C 24 40 C5 F8 29 74 24 30 "
    "C5 7A 10 84 24 B0 00 00 00 80 B9 F0 00 00 00 01 74 2B 80 B9 F5 00 00 00 01 74 75";

inline constexpr const char* kStepVehiclePattern =
    "41 57 41 56 41 54 56 57 55 53 48 83 EC 60 C5 78 29 44 24 50 C5 F8 29 7C 24 40 "
    "C5 F8 29 74 24 30 48 8B 59 08 C5 F8 28 F3";

inline constexpr const char* kUpdateBrakesPattern =
    "41 57 41 56 41 55 41 54 56 57 55 53 48 81 EC 58 01 00 00 C5 78 29 BC 24 40 01 00 00 "
    "C5 78 29 B4 24 30 01 00 00 C5 78 29 AC 24 20 01 00 00 C5 78 29 A4 24 10 01 00 00 "
    "C5 78 29 9C 24 00 01 00 00 C5 78 29 94 24 F0 00 00 00 C5 78 29 8C 24 E0 00 00 00 "
    "C5 78 29 84 24 D0 00 00 00 C5 F8 29 BC 24 C0 00 00 00 C5 F8 29 B4 24 B0 00 00 00 48 8B 41 08";

inline constexpr const char* kStepEnginePattern =
    "41 57 41 56 41 55 41 54 56 57 55 53 48 81 EC 78 01 00 00 C5 78 29 BC 24 60 01 00 00 "
    "C5 78 29 B4 24 50 01 00 00 C5 78 29 AC 24 40 01 00 00 C5 78 29 A4 24 30 01 00 00 "
    "C5 78 29 9C 24 20 01 00 00 C5 78 29 94 24 10 01 00 00 C5 78 29 8C 24 00 01 00 00 "
    "C5 78 29 84 24 F0 00 00 00 C5 F8 29 BC 24 E0 00 00 00 C5 F8 29 B4 24 D0 00 00 00 "
    "C7 44 24 7C 00 00 00 00 C5 78 28 D3 C5 78 28 CA C5 78 28 C1";

inline constexpr const char* kMatchSpeedPattern =
    "8B 81 C4 00 00 00 48 8B 51 28 C5 FA 10 41 78 C5 FA 59 14 82 8B 81 CC 00 00 00 "
    "C5 FA 59 C1 C5 FA 59 04 82 C5 FA 5E C2 C3";

// Its start is a common one: long enough to be the only match.
inline constexpr const char* kSteerWheelsPattern =
    "41 57 41 56 41 55 41 54 56 57 55 53 48 81 EC 28 01 00 00 C5 78 29 BC 24 10 01 00 00 "
    "C5 78 29 B4 24 00 01 00 00 C5 78 29 AC 24 F0 00 00 00 C5 78 29 A4 24 E0 00 00 00 "
    "C5 78 29 9C 24 D0 00 00 00 C5 78 29 94 24 C0 00 00 00 C5 78 29 8C 24 B0 00 00 00 "
    "C5 78 29 84 24 A0 00 00 00 C5 F8 29 BC 24 90 00 00 00 C5 F8 29 B4 24 80 00 00 00 "
    "48 8B 41 08 48 89 CE C5 F8 28 F3 C5 F9 6F FA C5 79 6F C1 48 83 E0 F0 8B 88 9C 00 00 00 E8";

inline constexpr const char* kSoundStatePattern =
    "41 57 41 56 56 57 55 53 48 83 EC 28 48 8B 41 10 48 89 CF 48 89 D6 48 8B 48 40 E8 ?? ?? ?? ?? "
    "8B A8 9C 00 00 00 48 89 C3 89 E9 E8 ?? ?? ?? ?? 48 85 C0 74 33 8B 88 D4 00 00 00 89 4E 18";

// The vehicle GUID resolver: resolves the GUID, then checks the Vehicle type id 0xF820AAA9.
inline constexpr const char* kVehicleResolverPattern =
    "56 48 83 EC 20 E8 ?? ?? ?? ?? 48 85 C0 74 1E 48 89 C6 48 8B 00 BA A9 AA 20 F8 "
    "48 89 F1 FF 50 08 84 C0 74 09 48 89 F0 48 83 C4 20 5E C3 31 F6 EB F3";

} // namespace patterns
