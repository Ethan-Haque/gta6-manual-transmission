# libgta6_mt.so for PengVIn, and its package: cmake --install build --prefix dist
add_library(gta6_mt SHARED
    ${MT_SHARED_SOURCES}
    src/platform/pengvin/entry.cpp
    src/platform/pengvin/host.cpp
    src/platform/pengvin/platform.cpp
    src/platform/pengvin/fonts.cpp
    src/platform/pengvin/memory.cpp
    src/platform/pengvin/fault_guard.cpp
    src/platform/pengvin/hooks.cpp
    src/platform/pengvin/natives.cpp
    src/platform/pengvin/input.cpp
    src/platform/pengvin/pad.cpp
    src/platform/pengvin/trigger_effects.cpp
    src/platform/pengvin/web.cpp
    src/platform/pengvin/renderer.cpp)
target_include_directories(gta6_mt SYSTEM PRIVATE third_party/pengvin)
target_link_libraries(gta6_mt PRIVATE mt_core imgui ${CMAKE_DL_LIBS})
file(GLOB MT_FONT_FILES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/assets/fonts/*.ttf")
set_source_files_properties(src/platform/pengvin/fonts.cpp PROPERTIES
    COMPILE_DEFINITIONS "MT_FONTS=\"${CMAKE_SOURCE_DIR}/assets/fonts\""
    OBJECT_DEPENDS "${MT_FONT_FILES}")
# The C++ runtime goes in, so that the mod does not depend on the one of the distribution; only the entry is exported.
target_link_options(gta6_mt PRIVATE -static-libstdc++ -static-libgcc -Wl,--exclude-libs,ALL -Wl,--no-undefined)

set(MT_PACKAGE gta6-manual-transmission)
install(TARGETS gta6_mt LIBRARY DESTINATION ${MT_PACKAGE})
configure_file(cmake/mod.toml.in mod.toml @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/mod.toml" README.md LICENSE THIRD_PARTY_NOTICES.md DESTINATION ${MT_PACKAGE})
install(FILES assets/fonts/OFL.txt DESTINATION ${MT_PACKAGE}) # of the fonts inside the library
install(DIRECTORY docs DESTINATION ${MT_PACKAGE})

# Loads the real library into a make-believe PengVIn with a make-believe game. Each case is a process of its own,
# since the library, as in PengVIn, starts only once.
add_executable(pengvin_host_test tests/pengvin_host_test.cpp)
target_include_directories(pengvin_host_test PRIVATE src)
target_include_directories(pengvin_host_test SYSTEM PRIVATE third_party/pengvin)
target_link_libraries(pengvin_host_test PRIVATE mt_core ${CMAKE_DL_LIBS})
foreach(case refuse_abi refuse_old refuse_image refuse_code look arguments controller drive inputs create passenger locked keyboard getting_out open_wheel fault rumble triggers triggers_unsent update_new update_same update_failed update_off feedback)
    add_test(NAME pengvin_${case} COMMAND pengvin_host_test $<TARGET_FILE:gta6_mt> ${case})
    set_tests_properties(pengvin_${case} PROPERTIES TIMEOUT 60)
endforeach()
