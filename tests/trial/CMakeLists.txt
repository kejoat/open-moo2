# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# Two programs that play a whole game over the line of network play (run_two.sh, #2457), and the tests of the module net as a
# small program of their own (tests/net/without_checks.py). Only with -DOPENMOO2_NET_TRIAL=ON; it goes when the game itself
# can be started as host and guest (#2482).
add_executable(trial_game game_trial.cpp)
target_link_libraries(trial_game PRIVATE ${OPENMOO2_MODULES} Catch2::Catch2WithMain)
target_compile_definitions(trial_game PRIVATE OPENMOO2_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
openmoo2_configure_target(trial_game)

# without_checks.py takes checks out and leaves things behind that nobody uses: no reason to stop.
if(NOT MSVC)
    target_compile_options(openmoo2_net PRIVATE -Wno-error)
endif()
add_executable(trial_net_tests ../net/word_door_test.cpp ../net/library_line_test.cpp)
target_link_libraries(trial_net_tests PRIVATE openmoo2::net openmoo2::content GameNetworkingSockets::static
                      unofficial-sodium::sodium Catch2::Catch2WithMain)
openmoo2_configure_target(trial_net_tests)
