# Pro Evolution Soccer 5, native. Build with engine/tools/port.py, which generates the
# dispatch table and drives this file. (From engine/templates/game.)

cmake_minimum_required(VERSION 3.20)
project(pes5_port LANGUAGES CXX RC)     # RC: the icon and version

set(PS2_GENERATED_DIR "" CACHE PATH "dispatch.cpp, from engine/tools/port.py")

# The C and C++ runtime linked in (/MT): the executable runs on a Windows
# without the Visual C++ redistributable - every library here built so too.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
# Source files' names (__FILE__) from the repository's root, not the folder it
# was built in: a release names no one's folders.
if(MSVC)
    get_filename_component(repo_root ${CMAKE_CURRENT_LIST_DIR}/../../.. ABSOLUTE)
    file(TO_NATIVE_PATH "${repo_root}/" repo_root_native)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        # clang-cl (engine/tools/port.py's default when LLVM is installed):
        # the same paths taken off - its own flag, both ways a path is written -
        # and no multiply-add fused into one rounding (MSVC fuses none): the
        # game's floats, and the software GS's, as MSVC's build has them.
        add_compile_options("/clang:-ffile-prefix-map=${repo_root}/=" "/clang:-ffile-prefix-map=${repo_root_native}="
                            "/clang:-ffp-contract=off")
    else()
        add_compile_options("/d1trimfile:${repo_root_native}")
    endif()
endif()

add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../../../engine/host ${CMAKE_BINARY_DIR}/ps2host)

ps2_add_port(pes5
    GAME ${CMAKE_CURRENT_LIST_DIR}/..
    GENERATED ${PS2_GENERATED_DIR}
    TRANSLATED ${CMAKE_CURRENT_LIST_DIR}/../src/lifted
    SOURCES ${CMAKE_CURRENT_LIST_DIR}/overrides.cpp)

# https.ovl's 0x0091B4A0 keeps MSVC at /O2 on its file for over an hour, against
# two seconds without. Only the network mode runs that code.
set_source_files_properties(${PS2_GENERATED_DIR}/overlay_https_lifted_003.cpp PROPERTIES COMPILE_OPTIONS /Od)
set_source_files_properties(${CMAKE_CURRENT_LIST_DIR}/overrides.cpp PROPERTIES COMPILE_OPTIONS /utf-8)    # panel_words.h

# A Windows save directory is mounted before PES starts.  Treat it as an
# already connected, formatted card from its first query, rather than showing
# the console-only "new memory card" setup screen.  The generic host keeps
# the console behaviour for other ports.
target_compile_definitions(pes5 PRIVATE PS2HOST_PRECONNECTED_MEMORY_CARD=1)

# Seed the no-arguments Windows launcher once.  Do not overwrite it on later
# CMake runs: pc_settings.ini is deliberately player-editable (in particular
# save_directory) and lives beside the executable rather than in the source
# tree.
set(pes5_settings_destination "${CMAKE_BINARY_DIR}/pc_settings.ini")
if (NOT EXISTS "${pes5_settings_destination}")
    configure_file(${CMAKE_CURRENT_LIST_DIR}/pc_settings.ini
                   "${pes5_settings_destination}" COPYONLY)
endif()
