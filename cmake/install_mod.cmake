# Copies the mod into the mods folder of every runner that is installed.
#   cmake -DMOD=<GTA6-Manual-Transmission.dll> "-DRUNNERS=<folder>|<folder>" -P install_mod.cmake
string(REPLACE "|" ";" RUNNERS "${RUNNERS}")
cmake_path(GET MOD FILENAME name)
set(installed 0)
foreach(runner IN LISTS RUNNERS)
    # The folder alone does not count: runners leave empty ones behind. Darner's program is elsewhere, but it
    # keeps its data there.
    file(GLOB programs "${runner}/*.exe" "${runner}/bin/*.exe" "${runner}/data/*")
    if(NOT programs)
        continue()
    endif()
    file(MAKE_DIRECTORY "${runner}/mods")
    file(COPY_FILE "${MOD}" "${runner}/mods/${name}" RESULT failed)
    if(failed)
        message(FATAL_ERROR "Could not copy the mod to ${runner}/mods: ${failed}. Close the game first.")
    endif()
    message(STATUS "Installed in ${runner}/mods")
    math(EXPR installed "${installed} + 1")
endforeach()
if(NOT installed)
    string(REPLACE ";" "\n  " looked "${RUNNERS}")
    message(FATAL_ERROR "No runner found. Looked in:\n  ${looked}\nSet VODKA_DIR, VODKA_CONTINUED_DIR, DARNER_DIR, LARP_DIR, LMB_DIR or VICTORY_DIR, or start the game and use mt-inject.")
endif()
