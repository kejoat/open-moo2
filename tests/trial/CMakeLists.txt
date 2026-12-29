# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# Trial of the network library (#2457, docs/design/network-library.md). No part of the game and of its tests: it is built
# only by hand, alone (the line and the sizes) or with the game (hook.cmake: two programs play a whole game).
cmake_minimum_required(VERSION 3.28)
if(NOT PROJECT_NAME)
    project(OpenMOO2NetworkTrial LANGUAGES C CXX)
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
list(PREPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
set(root "${CMAKE_CURRENT_SOURCE_DIR}/../..")
find_package(GameNetworkingSockets CONFIG REQUIRED)
find_package(Catch2 3 CONFIG REQUIRED)

# The sizes: the same small program without the library and with it.
add_executable(trial_size_without size.cpp)
add_executable(trial_size_with size.cpp)
target_compile_definitions(trial_size_with PRIVATE TRIAL_WITH_LIBRARY)
target_link_libraries(trial_size_with PRIVATE GameNetworkingSockets::static)

find_package(unofficial-sodium CONFIG QUIET)
if(TARGET unofficial-sodium::sodium)
    add_library(trial_line STATIC library_line.cpp code_word.cpp)
    target_link_libraries(trial_line PUBLIC GameNetworkingSockets::static unofficial-sodium::sodium)
    if(TRIAL_WITH_GAME)
        target_link_libraries(trial_line PUBLIC openmoo2::net)
    else()
        target_sources(trial_line PRIVATE "${root}/src/net/src/channel.cpp" "${root}/src/net/src/wire.cpp"
                                          "${root}/src/core/src/sha256.cpp")
        target_include_directories(trial_line PUBLIC "${root}/src/net/include" "${root}/src/core/include")
    endif()
    add_executable(trial_line_tests line_trial.cpp)
    target_link_libraries(trial_line_tests PRIVATE trial_line Catch2::Catch2WithMain)
    # The layer of the code word alone, without the network library: what the other way of section 9 would weigh.
    add_executable(trial_size_sodium size.cpp code_word.cpp)
    target_compile_definitions(trial_size_sodium PRIVATE TRIAL_WITH_WORD)
    target_include_directories(trial_size_sodium PRIVATE "${root}/src/net/include" "${root}/src/core/include")
    target_link_libraries(trial_size_sodium PRIVATE unofficial-sodium::sodium)
    if(TRIAL_WITH_GAME)
        set(modules app ui content save sim formats core)
        list(TRANSFORM modules PREPEND openmoo2::)
        add_executable(trial_game game_trial.cpp)
        target_link_libraries(trial_game PRIVATE trial_line ${modules} Catch2::Catch2WithMain)
        target_compile_definitions(trial_game PRIVATE OPENMOO2_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    endif()
endif()
