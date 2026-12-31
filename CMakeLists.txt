cmake_minimum_required(VERSION 3.24)
project(gta6_manual_transmission VERSION 0.1.5 LANGUAGES C CXX) # the only place with the version; a release tag must match it

# Windows: GTA6-Manual-Transmission.dll for the Windows runners. Linux: libgta6_mt.so for PengVIn.
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT (MSVC OR CMAKE_SYSTEM_NAME STREQUAL "Linux"))
    message(FATAL_ERROR "Build with MSVC for x64 (cmake -S . -B build -A x64), or on x86-64 Linux")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
    add_compile_options(/W4 /permissive- /utf-8)
else()
    if(NOT CMAKE_BUILD_TYPE)
        set(CMAKE_BUILD_TYPE Release)
    endif()
    if(NOT CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo|MinSizeRel|Debug)$")
        message(WARNING "CMake does not know the build type \"${CMAKE_BUILD_TYPE}\", so nothing is optimised. Use -DCMAKE_BUILD_TYPE=Release.")
    endif()
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    set(CMAKE_CXX_VISIBILITY_PRESET hidden)
    set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
    add_compile_options(-Wall -Wextra -Wno-unknown-pragmas -Wno-missing-field-initializers)
endif()

include(FetchContent)
# We build MinHook and ImGui with our own targets, so populate their sources only.
if(POLICY CMP0169)
    cmake_policy(SET CMP0169 OLD)
endif()
FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.91.9
    GIT_SHALLOW TRUE)
FetchContent_GetProperties(imgui)
if(NOT imgui_POPULATED)
    FetchContent_Populate(imgui)
endif()

add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp)
target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR})
target_compile_options(imgui PRIVATE $<IF:$<BOOL:${MSVC}>,/W0,-w>)

# Pure logic with no game or Windows-API dependencies beyond the CRT: unit tested.
add_library(mt_core STATIC
    src/core/ini.cpp
    src/core/update.cpp
    src/core/pattern.cpp
    src/core/field_spec.cpp
    src/trans/gearbox.cpp
    src/trans/character.cpp
    src/trans/car_catalog.cpp
    src/trans/pedals.cpp
    src/input/keys.cpp
    src/input/pad_router.cpp
    src/re/scanner.cpp
    src/re/automap.cpp
    src/re/probe.cpp
    src/dev/drive_script.cpp
    src/dev/driver.cpp
    src/menu/menu.cpp
    src/menu/lesson.cpp
    src/menu/dev_pages.cpp
    src/config.cpp)
target_include_directories(mt_core PUBLIC src)

# The mod itself, except for what depends on the system and the runner.
set(MT_SHARED_SOURCES
    src/mod.cpp
    src/core/find_unique.cpp
    src/core/log.cpp
    src/game/entity.cpp
    src/game/drivetrain.cpp
    src/game/game_state.cpp
    src/game/physics_hook.cpp
    src/input/input.cpp
    src/hud/overlay.cpp
    src/hud/menu_view.cpp
    src/hud/glyphs.cpp
    src/hud/theme.cpp
    src/hud/gauge.cpp
    src/hud/gauge_looks.cpp
    src/hud/inputs.cpp
    src/hud/panel.cpp)

# Drives the car by script and makes cars to test (docs/test-driver.md). Not for players: the releases are built without.
option(MT_TEST_DRIVER "Put the test driver into the mod" ON)
if(MT_TEST_DRIVER)
    list(APPEND MT_SHARED_SOURCES src/dev/session.cpp src/dev/memory_dump.cpp src/game/spawn.cpp)
endif()

set_source_files_properties(src/mod.cpp src/platform/windows/web.cpp src/platform/pengvin/web.cpp PROPERTIES COMPILE_DEFINITIONS "MT_VERSION=\"${PROJECT_VERSION}\"")

enable_testing()
if(MSVC)
    include(cmake/windows.cmake)
else()
    include(cmake/pengvin.cmake)
endif()
if(MT_TEST_DRIVER)
    target_compile_definitions(gta6_mt PRIVATE MT_TEST_DRIVER)
endif()

add_executable(mt_tests
    tests/test_main.cpp
    tests/gearbox_tests.cpp
    tests/parsing_tests.cpp
    tests/image_match_tests.cpp
    tests/scanner_tests.cpp
    tests/automap_tests.cpp
    tests/pedals_tests.cpp
    tests/pad_router_tests.cpp
    tests/probe_tests.cpp
    tests/driver_tests.cpp
    tests/clutch_tests.cpp
    tests/launch_tests.cpp
    tests/downshift_tests.cpp
    tests/slide_tests.cpp
    tests/tyres_tests.cpp
    tests/rumble_tests.cpp
    tests/trigger_feel_tests.cpp
    tests/car_feel_tests.cpp
    tests/character_tests.cpp
    tests/gear_set_tests.cpp
    tests/redline_tests.cpp
    tests/starter_tests.cpp
    tests/theft_tests.cpp
    tests/parking_tests.cpp
    tests/left_steering_tests.cpp
    tests/getting_out_tests.cpp
    tests/handbrake_tests.cpp
    tests/at_wheel_tests.cpp
    tests/placement_tests.cpp
    tests/engine_sound_tests.cpp
    tests/engine_brake_tests.cpp
    tests/free_rev_tests.cpp
    tests/drive_input_tests.cpp
    tests/gear_hold_tests.cpp
    tests/limited_tests.cpp
    tests/not_driven_tests.cpp
    tests/menu_tests.cpp
    tests/motion_tests.cpp
    tests/lesson_tests.cpp
    tests/runner_keys_tests.cpp
    tests/runners_tests.cpp
    tests/key_route_tests.cpp
    tests/view_layer_tests.cpp
    tests/dpad_hold_tests.cpp
    tests/corner_signals_tests.cpp
    tests/phone_use_tests.cpp
    tests/wheel_tests.cpp
    tests/device_tests.cpp
    tests/hdr_tests.cpp
    tests/hook_switch_tests.cpp
    tests/control_gate_tests.cpp
    tests/stretch_tests.cpp
    tests/corner_tests.cpp
    tests/update_tests.cpp)
target_link_libraries(mt_tests PRIVATE mt_core)
target_compile_definitions(mt_tests PRIVATE MT_DRIVE_SCRIPTS="${CMAKE_SOURCE_DIR}/tools/drive/scripts")
add_test(NAME mt_tests COMMAND mt_tests)
