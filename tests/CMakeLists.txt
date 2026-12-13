# Unit tests (Catch2), one executable for all modules: every tests/<module>/*_test.cpp is picked up automatically, so
# modules can add tests without editing this file. Tests that need the player's own game data are skipped unless
# OPENMOO2_GAME_DIR is set (none exist yet).
find_package(Catch2 3 CONFIG REQUIRED)
include(Catch)

file(GLOB_RECURSE OPENMOO2_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*_test.cpp")
add_executable(openmoo2_tests ${OPENMOO2_TEST_SOURCES})
# Link every module library that exists (modules register themselves in the global property).
get_property(OPENMOO2_MODULES GLOBAL PROPERTY OPENMOO2_MODULE_TARGETS)
target_link_libraries(openmoo2_tests PRIVATE ${OPENMOO2_MODULES} Catch2::Catch2WithMain)
openmoo2_configure_target(openmoo2_tests)
# Catch2 cases are registered at test time, so the silent environment (no sound, no window) is given here.
catch_discover_tests(openmoo2_tests PROPERTIES ENVIRONMENT_MODIFICATION
                     "SDL_AUDIO_DRIVER=set:dummy;SDL_AUDIODRIVER=set:dummy;OPENMOO2_MUTE=set:1;SDL_VIDEO_DRIVER=set:offscreen;LSAN_OPTIONS=set:suppressions=${CMAKE_CURRENT_SOURCE_DIR}/lsan.supp:print_suppressions=0")

find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    # Layer order and SDL3 rule (ADR 0005); also run by CI directly.
    add_test(NAME layer_check COMMAND "${Python3_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/scripts/ci/check_layers.py")
else()
    message(WARNING "Python 3 not found: the layer_check test is not registered (CI runs the script itself)")
endif()

# Starts the real programs headless for a few frames and checks they exit with 0 (Classic and Modern, no window on the
# desktop, no sound).
foreach(mode classic modern)
    add_test(NAME smoke_openmoo2_${mode}
             COMMAND openmoo2 --headless --frames 5 --${mode} --window 1280x960 --log warn)
    set_tests_properties(smoke_openmoo2_${mode} PROPERTIES TIMEOUT 60)
endforeach()
add_test(NAME smoke_openmoo2_tool COMMAND openmoo2-tool --json version show)
set_tests_properties(smoke_openmoo2_tool PROPERTIES PASS_REGULAR_EXPRESSION "\"ok\": true")
