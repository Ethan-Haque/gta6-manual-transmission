cmake_minimum_required(VERSION 3.24)
project(gta6_manual_transmission LANGUAGES C CXX)

if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Build with MSVC for x64: cmake -S . -B build -A x64")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
add_compile_options(/W4 /permissive- /utf-8)

include(FetchContent)
# We build MinHook and ImGui with our own targets, so populate their sources only.
if(POLICY CMP0169)
    cmake_policy(SET CMP0169 OLD)
endif()
FetchContent_Declare(minhook
    GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
    GIT_TAG v1.3.4
    GIT_SHALLOW TRUE)
FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.91.9
    GIT_SHALLOW TRUE)
FetchContent_GetProperties(minhook)
if(NOT minhook_POPULATED)
    FetchContent_Populate(minhook)
endif()
FetchContent_GetProperties(imgui)
if(NOT imgui_POPULATED)
    FetchContent_Populate(imgui)
endif()

add_library(minhook STATIC
    ${minhook_SOURCE_DIR}/src/buffer.c
    ${minhook_SOURCE_DIR}/src/hook.c
    ${minhook_SOURCE_DIR}/src/trampoline.c
    ${minhook_SOURCE_DIR}/src/hde/hde64.c)
target_include_directories(minhook PUBLIC ${minhook_SOURCE_DIR}/include)
target_compile_options(minhook PRIVATE /W0)

add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx12.cpp)
target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_compile_options(imgui PRIVATE /W0)

# Pure logic with no game or Windows-API dependencies beyond the CRT: unit tested.
add_library(mt_core STATIC
    src/core/ini.cpp
    src/core/pattern.cpp
    src/core/field_spec.cpp
    src/trans/gearbox.cpp
    src/trans/pedals.cpp
    src/input/keys.cpp
    src/re/scanner.cpp
    src/re/automap.cpp
    src/re/probe.cpp
    src/menu/menu.cpp
    src/menu/dev_pages.cpp
    src/config.cpp)
target_include_directories(mt_core PUBLIC src)

add_library(gta6_mt SHARED
    src/dllmain.cpp
    src/mod.cpp
    src/core/log.cpp
    src/core/fault_guard.cpp
    src/core/memory.cpp
    src/game/natives.cpp
    src/game/entity.cpp
    src/game/drivetrain.cpp
    src/game/pad_hook.cpp
    src/game/game_state.cpp
    src/game/physics_hook.cpp
    src/input/input.cpp
    src/input/wheel.cpp
    src/hud/overlay.cpp
    src/hud/renderer_dx12.cpp
    src/hud/menu_view.cpp
    src/hud/theme.cpp
    src/hud/gauge.cpp
    src/hud/panel.cpp
    src/exports.def)
target_link_libraries(gta6_mt PRIVATE mt_core minhook imgui xinput)
# /EHa: C++ destructors also run when fault_guard catches a hardware fault in game code.
target_compile_options(gta6_mt PRIVATE /EHa)

add_executable(mt-inject src/injector/main.cpp)
target_include_directories(mt-inject PRIVATE src)

# Dev only: renders the HUD and menu with sample data to PNG files, without the game.
#   cmake --build build --config Release --target hud_preview
add_executable(hud_preview EXCLUDE_FROM_ALL
    tools/hud_preview.cpp
    src/hud/theme.cpp
    src/hud/gauge.cpp
    src/hud/menu_view.cpp
    src/hud/panel.cpp)
target_link_libraries(hud_preview PRIVATE mt_core imgui d3d11 ole32 windowscodecs)

enable_testing()
add_executable(mt_tests
    tests/test_main.cpp
    tests/gearbox_tests.cpp
    tests/parsing_tests.cpp
    tests/scanner_tests.cpp
    tests/automap_tests.cpp
    tests/pedals_tests.cpp
    tests/probe_tests.cpp
    tests/clutch_tests.cpp
    tests/launch_tests.cpp
    tests/downshift_tests.cpp
    tests/slide_tests.cpp
    tests/rumble_tests.cpp
    tests/car_feel_tests.cpp
    tests/starter_tests.cpp
    tests/parking_tests.cpp
    tests/engine_sound_tests.cpp
    tests/free_rev_tests.cpp
    tests/drive_input_tests.cpp
    tests/gear_hold_tests.cpp
    tests/menu_tests.cpp
    tests/runner_keys_tests.cpp
    tests/runners_tests.cpp
    tests/wheel_tests.cpp
    tests/device_tests.cpp
    tests/hdr_tests.cpp
    tests/stretch_tests.cpp)
target_link_libraries(mt_tests PRIVATE mt_core)
add_test(NAME mt_tests COMMAND mt_tests)

# Puts the mod where a runner loads it with the game (close the game first).
set(VODKA_DIR "$ENV{LOCALAPPDATA}/VODKA" CACHE PATH "Folder with vodka.exe")
set(LARP_DIR "$ENV{LOCALAPPDATA}/CNF-Larp-AMD" CACHE PATH "LARP folder that holds mods")
set(VICTORY_DIR "$ENV{LOCALAPPDATA}/VIctoryBogdy" CACHE PATH "Folder with victory-amd.exe")
function(add_install_mod target directory)
    add_custom_target(${target}
        COMMAND ${CMAKE_COMMAND} -E make_directory "${directory}/mods"
        COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:gta6_mt> "${directory}/mods/gta6_mt.dll"
        DEPENDS gta6_mt VERBATIM)
endfunction()
add_install_mod(install_mod "${VODKA_DIR}")
add_install_mod(install_mod_larp "${LARP_DIR}")
add_install_mod(install_mod_victory "${VICTORY_DIR}")

# Hot reload: swaps the mod in the running game for this build. A failed build leaves the old one in.
add_custom_target(reload
    COMMAND mt-inject reload
    DEPENDS gta6_mt mt-inject VERBATIM)

install(TARGETS gta6_mt mt-inject RUNTIME DESTINATION .)
install(FILES README.md THIRD_PARTY_NOTICES.md DESTINATION .)
