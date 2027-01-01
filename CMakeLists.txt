# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# OpenMOO2: remake of Master of Orion II (ADR 0003, 0004, 0005). Build: see docs/building.md.
cmake_minimum_required(VERSION 3.28)

# The one place of the version number: main menu, --version, logs, crash reports, saves and packages take it from here.
# Until 1.0 it is 0.N.F (#2642): N = the number of the batch that brings the program to main, F = a further fix in it.
project(OpenMOO2
    VERSION 0.169.0
    DESCRIPTION "Open-source remake of Master of Orion II: Battle at Antares"
    LANGUAGES C CXX)  # C only for libFLAC, libvorbis and its reader (src/formats)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)   # for clang-tidy and editors

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(OpenMOO2Options)
include(OpenMOO2WindowsProgram)
include(OpenMOO2SpatialLibrary)
if(MSVC)
    enable_language(RC)
endif()

option(OPENMOO2_BUILD_TESTS "Build the test suites" ON)

# The libraries of network play (src/net, #2483) are looked for here and only here: every program that links the module net
# must see them, and the network library cannot be looked for twice: that one not on macOS (docs/design/network-library.md).
find_package(unofficial-sodium CONFIG REQUIRED)
if(NOT APPLE)
    find_package(GameNetworkingSockets CONFIG REQUIRED)
endif()

add_subdirectory(src)

# The release layout (`cmake --install`): input of the Windows setup and the AppImage.
include(OpenMOO2Install)

if(OPENMOO2_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
    # No test ever plays sound or opens a window on the machine (second safety net besides the code's own headless
    # mode). Appended, so a test's own ENVIRONMENT stays.
    set(OPENMOO2_SILENT_TEST_ENV "SDL_AUDIO_DRIVER=set:dummy" "SDL_AUDIODRIVER=set:dummy" "OPENMOO2_MUTE=set:1"
                                 "SDL_VIDEO_DRIVER=set:offscreen"
                                 # LeakSanitizer: allocations of system libraries that SDL loads (see the file)
                                 "LSAN_OPTIONS=set:suppressions=${CMAKE_CURRENT_SOURCE_DIR}/tests/lsan.supp:print_suppressions=0")
    function(openmoo2_silence_tests dir)
        get_property(dir_tests DIRECTORY "${dir}" PROPERTY TESTS)
        if(dir_tests)
            set_property(TEST ${dir_tests} DIRECTORY "${dir}" APPEND PROPERTY ENVIRONMENT_MODIFICATION
                         ${OPENMOO2_SILENT_TEST_ENV})
        endif()
        get_property(subdirs DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
        foreach(sub IN LISTS subdirs)
            openmoo2_silence_tests("${sub}")
        endforeach()
    endfunction()
    openmoo2_silence_tests("${CMAKE_CURRENT_SOURCE_DIR}")
endif()
