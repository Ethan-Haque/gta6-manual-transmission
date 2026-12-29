# GTA6-Manual-Transmission.dll for VODKA, Vodka Continued, Darner, LARP, LMB and VIctory Bogdy, and the tools around it.
FetchContent_Declare(minhook
    GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
    GIT_TAG v1.3.4
    GIT_SHALLOW TRUE)
FetchContent_GetProperties(minhook)
if(NOT minhook_POPULATED)
    FetchContent_Populate(minhook)
endif()

add_library(minhook STATIC
    ${minhook_SOURCE_DIR}/src/buffer.c
    ${minhook_SOURCE_DIR}/src/hook.c
    ${minhook_SOURCE_DIR}/src/trampoline.c
    ${minhook_SOURCE_DIR}/src/hde/hde64.c)
target_include_directories(minhook PUBLIC ${minhook_SOURCE_DIR}/include)
target_compile_options(minhook PRIVATE /W0)

target_sources(imgui PRIVATE ${imgui_SOURCE_DIR}/backends/imgui_impl_dx12.cpp)
target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR}/backends)

configure_file(cmake/version.rc.in version.rc @ONLY)
add_library(gta6_mt SHARED
    "${CMAKE_CURRENT_BINARY_DIR}/version.rc"
    ${MT_SHARED_SOURCES}
    src/dllmain.cpp
    src/core/fault_guard.cpp
    src/core/memory.cpp
    src/game/natives.cpp
    src/game/pad_hook.cpp
    src/input/wheel.cpp
    src/hud/renderer_dx12.cpp
    src/platform/windows/hooks.cpp
    src/platform/windows/input.cpp
    src/platform/windows/platform.cpp
    src/platform/windows/start.cpp
    src/platform/windows/trigger_effects.cpp
    src/platform/windows/web.cpp
    src/exports.def)
# The runners list a mod by its file name.
set_target_properties(gta6_mt PROPERTIES OUTPUT_NAME GTA6-Manual-Transmission)
target_link_libraries(gta6_mt PRIVATE mt_core minhook imgui xinput winhttp shell32 ole32)
# /EHa: C++ destructors also run when fault_guard catches a hardware fault in game code.
target_compile_options(gta6_mt PRIVATE /EHa)

add_executable(hooks_tests tests/test_main.cpp tests/hooks_tests.cpp src/platform/windows/hooks.cpp)
target_include_directories(hooks_tests PRIVATE src)
target_link_libraries(hooks_tests PRIVATE minhook)
add_test(NAME hooks_tests COMMAND hooks_tests)

add_executable(darner_input_tests tests/test_main.cpp tests/darner_input_tests.cpp src/game/pad_hook.cpp src/core/memory.cpp src/core/fault_guard.cpp)
target_link_libraries(darner_input_tests PRIVATE mt_core)
target_compile_options(darner_input_tests PRIVATE /EHa)
add_test(NAME darner_input_tests COMMAND darner_input_tests)

add_executable(tequila_input_tests tests/test_main.cpp tests/tequila_input_tests.cpp src/game/pad_hook.cpp src/core/memory.cpp src/core/fault_guard.cpp)
target_link_libraries(tequila_input_tests PRIVATE mt_core)
target_compile_options(tequila_input_tests PRIVATE /EHa)
add_test(NAME tequila_input_tests COMMAND tequila_input_tests)

add_executable(mt-inject src/injector/main.cpp)
target_include_directories(mt-inject PRIVATE src)

# Dev only: renders the HUD and menu with sample data to PNG files, without the game.
#   cmake --build build --config Release --target hud_preview
add_executable(hud_preview EXCLUDE_FROM_ALL
    tools/hud_preview.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp
    src/hud/theme.cpp
    src/hud/gauge.cpp
    src/hud/gauge_looks.cpp
    src/hud/inputs.cpp
    src/hud/menu_view.cpp
    src/hud/glyphs.cpp
    src/hud/panel.cpp)
target_link_libraries(hud_preview PRIVATE mt_core imgui d3d11 ole32 windowscodecs)

# Dev only: the sound of one program, for films (tools/drive/film.py).
#   cmake --build build --config Release --target capture_audio
add_executable(capture_audio EXCLUDE_FROM_ALL tools/capture_audio.cpp)
target_link_libraries(capture_audio PRIVATE mmdevapi ole32)

# Puts the mod where a runner loads it with the game (close the game first).
set(LARP_DIR "$ENV{LOCALAPPDATA}/CNF-Larp-AMD" CACHE PATH "LARP folder that holds mods")
set(LMB_DIR "$ENV{LOCALAPPDATA}/larp-more-better" CACHE PATH "Folder with LMB's larp-launcher.exe")
set(VICTORY_DIR "$ENV{LOCALAPPDATA}/VIctoryBogdy" CACHE PATH "Folder with victory-amd.exe")
# Darner reads the mods folder there wherever its program is.
set(DARNER_DIR "$ENV{LOCALAPPDATA}/darner" CACHE PATH "Darner's folder with data and mods")
set(VODKA_CONTINUED_DIR "$ENV{LOCALAPPDATA}/vodka-continued" CACHE PATH "Folder with vodka-continued.exe")
set(VODKA_DIR "$ENV{LOCALAPPDATA}/VODKA" CACHE PATH "Folder with vodka.exe")
function(add_install_mod target)
    string(REPLACE ";" "|" runners "${ARGN}")
    add_custom_target(${target}
        COMMAND ${CMAKE_COMMAND} -DMOD=$<TARGET_FILE:gta6_mt> "-DRUNNERS=${runners}"
            -P "${CMAKE_SOURCE_DIR}/cmake/install_mod.cmake"
        DEPENDS gta6_mt VERBATIM)
endfunction()
add_install_mod(install_mod "${VODKA_DIR}" "${VODKA_CONTINUED_DIR}" "${DARNER_DIR}" "${LARP_DIR}" "${LMB_DIR}" "${VICTORY_DIR}") # every one that is there
add_install_mod(install_mod_darner "${DARNER_DIR}")
add_install_mod(install_mod_vodka_continued "${VODKA_CONTINUED_DIR}")
add_install_mod(install_mod_larp "${LARP_DIR}")
add_install_mod(install_mod_lmb "${LMB_DIR}")
add_install_mod(install_mod_victory "${VICTORY_DIR}")
add_install_mod(install_mod_vodka "${VODKA_DIR}")

# Hot reload: swaps the mod in the running game for this build. A failed build leaves the old one in.
add_custom_target(reload
    COMMAND mt-inject reload
    DEPENDS gta6_mt mt-inject VERBATIM)

# mt-inject is for development only: the runners load the mod themselves.
install(TARGETS gta6_mt RUNTIME DESTINATION .)
install(FILES README.md LICENSE THIRD_PARTY_NOTICES.md DESTINATION .)
install(DIRECTORY docs DESTINATION .)
