# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# Unit tests (Catch2), one executable for all modules: every tests/<module>/*_test.cpp is picked up automatically, so
# modules can add tests without editing this file. Tests that need the player's own game data are skipped unless
# their environment variable is set (MOO2_LBX_DIR, OPENMOO2_RNG_RECORDING, OPENMOO2_CAPTURE_MAINMENU / OPENMOO2_CAPTURE_RACESEL).
find_package(Catch2 3 CONFIG REQUIRED)
include(Catch)

file(GLOB_RECURSE OPENMOO2_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*_test.cpp")
# quiet_crt_dialogs.cpp: no assertion or abort message boxes from Windows debug builds (tests run unattended).
add_executable(openmoo2_tests ${OPENMOO2_TEST_SOURCES} quiet_crt_dialogs.cpp stack_report.cpp stack_depth.cpp
               log_reset.cpp look_reset.cpp missing_nebulae.cpp net/stay_here.cpp work_time.cpp)
# Link every module library that exists (modules register themselves in the global property).
get_property(OPENMOO2_MODULES GLOBAL PROPERTY OPENMOO2_MODULE_TARGETS)
target_link_libraries(openmoo2_tests PRIVATE ${OPENMOO2_MODULES} Catch2::Catch2WithMain)
# The tests of the closed room look inside it.
find_package(openmoo2-lua CONFIG REQUIRED)
target_link_libraries(openmoo2_tests PRIVATE openmoo2-lua::lua)
# The tests of the module net look at its libraries.
if(NOT APPLE)
    target_link_libraries(openmoo2_tests PRIVATE GameNetworkingSockets::static unofficial-sodium::sodium)
    # The tests of the module net as a small program of their own, for tests/net/without_checks.py (#2457).
    option(OPENMOO2_NET_ALONE "Build the tests of the module net alone, for without_checks.py" OFF)
    if(OPENMOO2_NET_ALONE)
        # The script takes checks out and leaves things behind that nobody uses: no reason to stop.
        if(NOT MSVC)
            target_compile_options(openmoo2_net PRIVATE -Wno-error)
        endif()
        add_executable(net_alone_tests net/word_door_test.cpp net/library_line_test.cpp net/stay_here.cpp)
        target_link_libraries(net_alone_tests PRIVATE openmoo2::net openmoo2::content GameNetworkingSockets::static
                              unofficial-sodium::sodium Catch2::Catch2WithMain)
        openmoo2_configure_target(net_alone_tests)
        # Both sets of the script, one after the other, because they change the same sources. Only on GitHub's machines.
        find_package(Python3 COMPONENTS Interpreter)
        if(Python3_FOUND AND UNIX AND DEFINED ENV{GITHUB_ACTIONS})
            add_test(NAME net_without_checks COMMAND "${Python3_EXECUTABLE}" -I
                     "${CMAKE_CURRENT_SOURCE_DIR}/net/without_checks.py" "${PROJECT_BINARY_DIR}")
            add_test(NAME net_without_checks_line COMMAND "${Python3_EXECUTABLE}" -I
                     "${CMAKE_CURRENT_SOURCE_DIR}/net/without_checks.py" "${PROJECT_BINARY_DIR}" line)
            set_tests_properties(net_without_checks net_without_checks_line PROPERTIES TIMEOUT 3600 RESOURCE_LOCK net_sources)
            set_tests_properties(net_without_checks_line PROPERTIES ENVIRONMENT "OPENMOO2_NETWORK_TESTS=1")
        endif()
    endif()
endif()
openmoo2_configure_target(openmoo2_tests)
if(MSVC)
    target_sources(openmoo2_tests PRIVATE long_paths.manifest)
endif()
# The room for scripts with a realloc that can refuse: only a program of its own can replace it.
set(OPENMOO2_ROOM_DIR "${PROJECT_SOURCE_DIR}/src/scripting")
add_executable(openmoo2_script_refusal_tests scripting/refusal/refused_requests.cpp quiet_crt_dialogs.cpp
               "${OPENMOO2_ROOM_DIR}/src/campaign_api.cpp" "${OPENMOO2_ROOM_DIR}/src/lua_engine.cpp"
               "${OPENMOO2_ROOM_DIR}/src/room.cpp" "${OPENMOO2_ROOM_DIR}/src/room_library.cpp"
               "${OPENMOO2_ROOM_DIR}/src/script_host.cpp" "${OPENMOO2_ROOM_DIR}/src/script_text.cpp"
               "${OPENMOO2_ROOM_DIR}/src/page.cpp")
set_source_files_properties("${OPENMOO2_ROOM_DIR}/src/room.cpp" PROPERTIES COMPILE_OPTIONS
    "$<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include>;${CMAKE_CURRENT_SOURCE_DIR}/scripting/review/refuse_memory.hpp")
target_include_directories(openmoo2_script_refusal_tests PRIVATE "${OPENMOO2_ROOM_DIR}/include")
target_link_libraries(openmoo2_script_refusal_tests PRIVATE openmoo2::core openmoo2-lua::lua Catch2::Catch2WithMain)
openmoo2_configure_target(openmoo2_script_refusal_tests)
catch_discover_tests(openmoo2_script_refusal_tests)
# A stand-in for the library that refuses (#1878): beside the tests, which load it by its path.
add_library(openmoo2_refusing_openal MODULE platform/stand_in/refusing_library.cpp)
set_target_properties(openmoo2_refusing_openal PROPERTIES PREFIX "")
openmoo2_configure_target(openmoo2_refusing_openal)
add_dependencies(openmoo2_tests openmoo2_refusing_openal)
set_property(SOURCE platform/spatial_mixer_test.cpp app/sound_library_test.cpp APPEND PROPERTY COMPILE_DEFINITIONS
             OPENMOO2_REFUSING_LIBRARY="$<TARGET_FILE_NAME:openmoo2_refusing_openal>")
# The sound thread asks for no memory (#1878): counted with an operator new of its own, which on Linux the library uses, too.
# The thread sanitizer brings an operator new of its own (preset linux-clang-thread).
if(NOT OPENMOO2_SANITIZE STREQUAL "thread")
    add_executable(openmoo2_sound_thread_tests platform/sound_thread/no_memory.cpp quiet_crt_dialogs.cpp)
    target_link_libraries(openmoo2_sound_thread_tests PRIVATE openmoo2::platform openmoo2::content Catch2::Catch2WithMain)
    openmoo2_configure_target(openmoo2_sound_thread_tests)
    catch_discover_tests(openmoo2_sound_thread_tests)
endif()
# What a script gave when it is not what was recorded: into the build, never into the folder the program is started from.
set_property(SOURCE scripting/room/room_same_result_test.cpp APPEND PROPERTY COMPILE_DEFINITIONS
             OPENMOO2_TEST_BUILD_DIR="${CMAKE_CURRENT_BINARY_DIR}")
# The data-gated viewer test reads the reference compositions from docs/.
target_compile_definitions(openmoo2_tests PRIVATE OPENMOO2_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
openmoo2_spatial_library_here()
catch_discover_tests(openmoo2_tests)
# Catch2 cases are registered at test time, so the silent environment (no sound, no window, the list of known leaks) is
# given in a file that ctest reads after their lists: catch_discover_tests cuts a list in PROPERTIES into pieces (#1549).
# The long tests start first: test_costs.cmake gives them the property COST, by the MD5 of their name (docs/ci-runners.md,
# "Long tests first"; renewed by scripts/ci/test_costs.py). A line for a test that is gone does nothing.
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/silent_tests.cmake" @ONLY CONTENT [==[
include("@CMAKE_CURRENT_SOURCE_DIR@/test_costs.cmake")
string(ASCII 2 open)  # Catch2 writes [ and ] of a name in its list like this
string(ASCII 3 close)
# The tests of the network line open ports (tests/net/library_line_test.cpp): on Linux and on servers, which set CI. On
# somebody's Windows computer the firewall could ask with a window, so there they are skipped.
set(line_tests)
if(NOT "@WIN32@" OR DEFINED ENV{CI})
    set(line_tests ";OPENMOO2_LINE_TESTS=set:1")
endif()
# A few of them use the address of the computer in its network, which others can reach: only on the machines of GitHub.
if(DEFINED ENV{GITHUB_ACTIONS})
    string(APPEND line_tests ";OPENMOO2_NETWORK_TESTS=set:1")
endif()
foreach(name IN LISTS openmoo2_script_refusal_tests_TESTS openmoo2_sound_thread_tests_TESTS openmoo2_tests_TESTS)
    string(REPLACE "${open}" "[" name "${name}")
    string(REPLACE "${close}" "]" name "${name}")
    set_tests_properties("${name}" PROPERTIES ENVIRONMENT_MODIFICATION
        "SDL_AUDIO_DRIVER=set:dummy;SDL_AUDIODRIVER=set:dummy;OPENMOO2_MUTE=set:1;SDL_VIDEO_DRIVER=set:offscreen;LSAN_OPTIONS=set:suppressions=@CMAKE_CURRENT_SOURCE_DIR@/lsan.supp:print_suppressions=0;TSAN_OPTIONS=set:suppressions=@CMAKE_CURRENT_SOURCE_DIR@/tsan.supp${line_tests}")
    string(MD5 key "${name}")
    if(DEFINED openmoo2_cost_${key})
        set_tests_properties("${name}" PROPERTIES COST "${openmoo2_cost_${key}}")
    endif()
endforeach()
]==])
set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES "${CMAKE_CURRENT_BINARY_DIR}/silent_tests.cmake")
add_test(NAME silent_environment
         COMMAND "${CMAKE_COMMAND}" "-DCTEST=${CMAKE_CTEST_COMMAND}" "-DBUILD=${CMAKE_CURRENT_BINARY_DIR}" "-DCONFIG=$<CONFIG>"
                 -P "${CMAKE_CURRENT_SOURCE_DIR}/silent_env.cmake")
set_tests_properties(silent_environment PROPERTIES TIMEOUT 600)

# A small program of its own with the tests of core and of the readers of files, the player's own pictures among them
# (#1401). The server builds it with the preset windows-checked beside its complete debug build, because MSVC once
# dropped a check only where it optimises (docs/design/own-pictures.md, "A check that the compiler dropped"). Only
# built when it is named; all its tests are in openmoo2_tests, too. Left out: the tests that need the original's files.
file(GLOB OPENMOO2_READER_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/core/*_test.cpp"
     "${CMAKE_CURRENT_SOURCE_DIR}/formats/*_test.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/audio/own_sound_test.cpp")
list(FILTER OPENMOO2_READER_TEST_SOURCES EXCLUDE REGEX "_data_test\\.cpp$")
add_executable(openmoo2_reader_tests EXCLUDE_FROM_ALL ${OPENMOO2_READER_TEST_SOURCES} quiet_crt_dialogs.cpp log_reset.cpp work_time.cpp)
target_link_libraries(openmoo2_reader_tests PRIVATE openmoo2::core openmoo2::formats openmoo2::audio Catch2::Catch2WithMain)
openmoo2_configure_target(openmoo2_reader_tests)
if(MSVC)
    target_sources(openmoo2_reader_tests PRIVATE long_paths.manifest)
endif()
target_compile_definitions(openmoo2_reader_tests PRIVATE OPENMOO2_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

# The library for sounds with a place lies beside the tests (#1878); without it theirs would only be skipped.
add_test(NAME spatial_library COMMAND openmoo2_tests "[.spatial-library]")

# The number of the build is that of its sources (#943); a hidden test, since only here both belong together.
add_test(NAME build_number COMMAND openmoo2_tests "[.build-number]")

find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    # Layer order and SDL3 rule (ADR 0005); also run by CI directly.
    add_test(NAME layer_check COMMAND "${Python3_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/scripts/ci/check_layers.py")
    # Which of the two modes src/app asks (docs/design/modes.md); also run by CI directly.
    add_test(NAME mode_check
             COMMAND "${Python3_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/scripts/ci/check_mode_questions.py")
    # The C++ field tables of the save layer are generated from the Python reference tool; they must be current.
    add_test(NAME save_field_tables COMMAND "${Python3_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/scripts/gen_save_fields.py" --check)
    if(UNIX AND NOT APPLE)  # opens ports: not on Windows, where the firewall could ask with a window
        # A stranger sends nonsense to the port of the host while a guest talks to him (a hidden test, #2483).
        add_test(NAME network_stranger COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/net/nonsense.py"
                 --test "$<TARGET_FILE:openmoo2_tests>")
        set_tests_properties(network_stranger PROPERTIES TIMEOUT 120)
        # Several computers out of one, each with a network of its own (#2595). It opens a port that others reach, so it
        # does something on GitHub's machines only.
        add_test(NAME network_two_computers COMMAND "${Python3_EXECUTABLE}" -I
                 "${CMAKE_CURRENT_SOURCE_DIR}/net/two_computers.py" "$<TARGET_FILE:openmoo2_tests>")
        set_tests_properties(network_two_computers PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
    endif()
    if(WIN32)  # scripts for Windows PowerShell: the Python job of CI runs on Linux and skips these (#1549)
        add_test(NAME build_script COMMAND "${Python3_EXECUTABLE}" -I -m unittest discover
                 -s "${PROJECT_SOURCE_DIR}/scripts/ci" -p test_packaging.py -k BuildScriptTest)
        add_test(NAME build_script_functions COMMAND "${Python3_EXECUTABLE}" -I -m unittest discover
                 -s "${PROJECT_SOURCE_DIR}/scripts/ci" -p test_build_ps1.py)
        add_test(NAME build_script_vcpkg COMMAND "${Python3_EXECUTABLE}" -I -m unittest discover
                 -s "${PROJECT_SOURCE_DIR}/scripts/ci" -p test_vcpkg_commit.py)
        set_tests_properties(build_script build_script_functions build_script_vcpkg PROPERTIES
                             TIMEOUT 900 FAIL_REGULAR_EXPRESSION "skipped=;Ran 0 tests")
    endif()
else()
    message(WARNING "Python 3 not found: the layer_check test is not registered (CI runs the script itself)")
endif()

# Every start of the program names the rule tables of these sources: from a build folder elsewhere it would find those of
# another checkout, and a test would say something about that one.
set(OPENMOO2_OWN_RULES "${PROJECT_SOURCE_DIR}/data/rules")
# The time limits below only end a program that hangs: on a busy machine a debug build takes ten seconds to its first
# picture and a minute for a crash report (#2435).
# Starts the real programs headless for a few frames and checks they exit with 0 (Classic and Modern, no window on the
# desktop, no sound).
foreach(mode classic modern)
    add_test(NAME smoke_openmoo2_${mode}
             COMMAND openmoo2 --rules "${OPENMOO2_OWN_RULES}" --headless --frames 5 --${mode} --window 1280x960 --log warn --skip-intro --mute)
    set_tests_properties(smoke_openmoo2_${mode} PROPERTIES TIMEOUT 600)
endforeach()
# Scripted input end to end through the real program: Escape at tick 2 ends the test picture after the tick-1 shot.
# --frames is far beyond that: the run has to be ended by the key, not by the number of frames (#1549).
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/smoke-input-script.txt" "at 2 key escape\n")
add_test(NAME smoke_openmoo2_input_script
         COMMAND "${CMAKE_COMMAND}" "-DEXPECT=left the main loop after [0-9] frames"
                 "-DMAKES=${CMAKE_CURRENT_BINARY_DIR}/smoke-input-script.png" -P "${CMAKE_CURRENT_SOURCE_DIR}/expect_output.cmake"
                 -- $<TARGET_FILE:openmoo2> --rules "${OPENMOO2_OWN_RULES}" --headless --mute --skip-intro --log app=info
                 --frames 2000 --window 640x480 --input-script "${CMAKE_CURRENT_BINARY_DIR}/smoke-input-script.txt"
                 --snap-at 1 "${CMAKE_CURRENT_BINARY_DIR}/smoke-input-script.png")
set_tests_properties(smoke_openmoo2_input_script PROPERTIES TIMEOUT 600)
# A configuration file in the old encoding of Windows, with an umlaut in a folder's name, does not keep the program from
# starting (#1045).
string(ASCII 252 OPENMOO2_OLD_UMLAUT)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/smoke-old-encoding.ini"
     "[gameplay]\nsave_dir = ${CMAKE_CURRENT_BINARY_DIR}/M${OPENMOO2_OLD_UMLAUT}ller\n")
add_test(NAME smoke_openmoo2_old_encoding
         COMMAND openmoo2 --rules "${OPENMOO2_OWN_RULES}" --headless --mute --skip-intro --log warn --frames 3 --window 640x480
                 --settings "${CMAKE_CURRENT_BINARY_DIR}/smoke-old-encoding.ini")
set_tests_properties(smoke_openmoo2_old_encoding PROPERTIES TIMEOUT 600)
# First start (#292): a headless start without game data never opens the import screen (its log line would show);
# --import-screen opens it on request, draws it and writes the picture, with a data folder that does not exist yet.
add_test(NAME smoke_openmoo2_no_import_screen_headless
         COMMAND openmoo2 --rules "${OPENMOO2_OWN_RULES}" --headless --mute --skip-intro --frames 3 --window 640x480 --log app=info)
set_tests_properties(smoke_openmoo2_no_import_screen_headless PROPERTIES TIMEOUT 600
                     FAIL_REGULAR_EXPRESSION "import screen: data folder")
# The line waited for comes after the window, the drawing and the picture; the picture has to be there (#1549).
add_test(NAME smoke_openmoo2_import_screen_on_request
         COMMAND "${CMAKE_COMMAND}" "-DEXPECT=import screen closed without a game"
                 "-DMAKES=${CMAKE_CURRENT_BINARY_DIR}/import-screen.png" -P "${CMAKE_CURRENT_SOURCE_DIR}/expect_output.cmake"
                 -- $<TARGET_FILE:openmoo2> --rules "${OPENMOO2_OWN_RULES}" --headless --mute --import-screen
                 --import-source "${CMAKE_CURRENT_BINARY_DIR}/no-such-game" --data "${CMAKE_CURRENT_BINARY_DIR}/import-screen-data"
                 --language de --frames 3 --window 640x480 --snap "${CMAKE_CURRENT_BINARY_DIR}/import-screen.png" --log app=info)
set_tests_properties(smoke_openmoo2_import_screen_on_request PROPERTIES TIMEOUT 600)
# The documented way to a crash report (#451): report and small log are written, without folders.
add_test(NAME smoke_openmoo2_test_crash
         COMMAND "${CMAKE_COMMAND}" "-DGAME=$<TARGET_FILE:openmoo2>" "-DRULES=${OPENMOO2_OWN_RULES}" "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/test-crash"
                 "-DSANITIZE=${OPENMOO2_SANITIZE}"
                 -P "${CMAKE_CURRENT_SOURCE_DIR}/crash_option.cmake")
set_tests_properties(smoke_openmoo2_test_crash PROPERTIES TIMEOUT 9000)  # 15 programs, 600 s each
# The lock of the test programs as somebody has it who starts one by hand: without the variables that ctest gives the
# tests (silent_tests.cmake), so nothing at all may be opened (#2595).
add_test(NAME network_lock COMMAND openmoo2_tests "[lock]")
# Two real programs on this computer play a network game (#2482). It opens a port: not on somebody's Windows computer,
# where the firewall could ask with a window (the script skips it then).
if(NOT APPLE)
    add_test(NAME smoke_openmoo2_two_programs
             COMMAND "${CMAKE_COMMAND}" "-DGAME=$<TARGET_FILE:openmoo2>" "-DTESTS=$<TARGET_FILE:openmoo2_tests>" "-DRULES=${OPENMOO2_OWN_RULES}"
                     "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/two-programs" -P "${CMAKE_CURRENT_SOURCE_DIR}/two_programs.cmake")
    set_tests_properties(smoke_openmoo2_two_programs PROPERTIES TIMEOUT 900 SKIP_REGULAR_EXPRESSION "two programs: skipped")
endif()
# Test runs never touch the player's folders (#556): the program with a made-up user folder.
add_test(NAME smoke_openmoo2_player_folders
         COMMAND "${CMAKE_COMMAND}" "-DGAME=$<TARGET_FILE:openmoo2>" "-DRULES=${OPENMOO2_OWN_RULES}" "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/player-folders"
                 -P "${CMAKE_CURRENT_SOURCE_DIR}/player_folders.cmake")
# The test takes about 5 s; the limit is for a computer that is very busy (player_folders.cmake).
set_tests_properties(smoke_openmoo2_player_folders PROPERTIES TIMEOUT 900)
if(Python3_FOUND AND NOT APPLE)
    add_test(NAME smoke_package_layout
             COMMAND "${CMAKE_COMMAND}" "-DBUILD=${PROJECT_BINARY_DIR}" "-DSOURCES=${PROJECT_SOURCE_DIR}" "-DPYTHON=${Python3_EXECUTABLE}"
                     "-DSYSTEM=$<IF:$<BOOL:${WIN32}>,windows,linux>" "-DCONFIG=$<CONFIG>" "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/package-layout"
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/package_layout.cmake")
    set_tests_properties(smoke_package_layout PROPERTIES TIMEOUT 1800)
endif()
add_test(NAME smoke_openmoo2_viewer_help
         COMMAND "${CMAKE_COMMAND}" "-DEXPECT=--compose" -P "${CMAKE_CURRENT_SOURCE_DIR}/expect_output.cmake"
                 -- $<TARGET_FILE:openmoo2-viewer> --help)
set_tests_properties(smoke_openmoo2_viewer_help PROPERTIES TIMEOUT 600)
add_test(NAME smoke_openmoo2_tool
         COMMAND "${CMAKE_COMMAND}" "-DEXPECT=\"ok\": true" -P "${CMAKE_CURRENT_SOURCE_DIR}/expect_output.cmake"
                 -- $<TARGET_FILE:openmoo2-tool> --json version show)
set_tests_properties(smoke_openmoo2_tool PROPERTIES TIMEOUT 600)

# The long tests among those added by name here get their COST too (those of Catch2 get it above, at test time).
include("${CMAKE_CURRENT_SOURCE_DIR}/test_costs.cmake")
get_property(OPENMOO2_NAMED_TESTS DIRECTORY PROPERTY TESTS)
foreach(name IN LISTS OPENMOO2_NAMED_TESTS)
    # The race detector's list of foreign libraries, for every program that a test starts (#2736); the tests of the
    # test program get it above.
    set_property(TEST "${name}" APPEND PROPERTY ENVIRONMENT
                 "TSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/tsan.supp")
    string(MD5 key "${name}")
    if(DEFINED openmoo2_cost_${key})
        set_tests_properties("${name}" PROPERTIES COST "${openmoo2_cost_${key}}")
    endif()
endforeach()

# libFuzzer targets of the parsers (clang only): the linux-clang-sanitize preset builds them; each is also a ctest
# "fuzz-smoke.<name>" (a short run with a fixed seed from the committed synthetic seed files). Manual campaign:
# run the target with a corpus folder and -max_total_time.
option(OPENMOO2_BUILD_FUZZERS "Build the libFuzzer targets (needs a compiler that supports -fsanitize=fuzzer)" OFF)
set(OPENMOO2_FUZZ_SMOKE_SECONDS "5" CACHE STRING "Length of each fuzz-smoke ctest in seconds")
if(OPENMOO2_BUILD_FUZZERS)
    include(CheckCXXSourceCompiles)
    set(CMAKE_REQUIRED_FLAGS "-fsanitize=fuzzer")
    check_cxx_source_compiles("#include <cstdint>\n#include <cstddef>\nextern \"C\" int LLVMFuzzerTestOneInput(const std::uint8_t*, std::size_t) { return 0; }" OPENMOO2_HAVE_LIBFUZZER)
    unset(CMAKE_REQUIRED_FLAGS)
    if(OPENMOO2_HAVE_LIBFUZZER)
        # Coverage instrumentation in the parsers too, else libFuzzer only sees the target's own file.
        target_compile_options(openmoo2_scripting PRIVATE -fsanitize=fuzzer-no-link)
        target_compile_options(openmoo2_formats PRIVATE -fsanitize=fuzzer-no-link)
        target_compile_options(openmoo2_save PRIVATE -fsanitize=fuzzer-no-link)
        target_compile_options(openmoo2_campaign PRIVATE -fsanitize=fuzzer-no-link)
        target_compile_options(openmoo2_package PRIVATE -fsanitize=fuzzer-no-link)
        target_compile_options(openmoo2_mods PRIVATE -fsanitize=fuzzer-no-link)
        target_compile_options(openmoo2_editor PRIVATE -fsanitize=fuzzer-no-link)
        target_compile_options(openmoo2_net PRIVATE -fsanitize=fuzzer-no-link)
        # Only the readers of these two large layers.
        foreach(reader commands commands_design commands_diplomacy commands_empire commands_fleet commands_leaders
                       design_order)
            set_property(SOURCE "${PROJECT_SOURCE_DIR}/src/sim/src/${reader}.cpp" TARGET_DIRECTORY openmoo2_sim
                         APPEND PROPERTY COMPILE_OPTIONS -fsanitize=fuzzer-no-link)
        endforeach()
        set_property(SOURCE "${PROJECT_SOURCE_DIR}/src/app/src/replay_record.cpp" TARGET_DIRECTORY openmoo2_app
                     APPEND PROPERTY COMPILE_OPTIONS -fsanitize=fuzzer-no-link)
        # Of the large modules only the readers (#1045): the rest would make every test of this build slower.
        foreach(reader IN ITEMS core/json core/json_write core/build_lists core/config_file core/config_lines core/config_write core/map_notes core/message_log core/rule_changes
                                core/rule_file core/scouts core/utf8 audio/own_sound sim/hall_of_fame sim/last_race sim/tactical_moves
                                app/build_lists app/display_store app/net_messages app/open_windows app/scouts app/turn_record)
            get_filename_component(module "${reader}" DIRECTORY)
            get_filename_component(file "${reader}" NAME)
            set_property(SOURCE "${PROJECT_SOURCE_DIR}/src/${module}/src/${file}.cpp" TARGET_DIRECTORY openmoo2_${module}
                         APPEND PROPERTY COMPILE_OPTIONS -fsanitize=fuzzer-no-link)
            if(NOT EXISTS "${PROJECT_SOURCE_DIR}/src/${module}/src/${file}.cpp")
                message(FATAL_ERROR "tests/CMakeLists.txt: the reader src/${module}/src/${file}.cpp is gone")
            endif()
        endforeach()
        function(openmoo2_add_fuzzer name source)
            cmake_parse_arguments(PARSE_ARGV 2 arg "" "" "LIBS;SEEDS")
            add_executable(${name} ${source})
            target_link_libraries(${name} PRIVATE ${arg_LIBS})
            openmoo2_configure_target(${name})
            target_compile_options(${name} PRIVATE -fsanitize=fuzzer,address,undefined)
            target_link_options(${name} PRIVATE -fsanitize=fuzzer,address,undefined)
            set(work "${CMAKE_CURRENT_BINARY_DIR}/fuzz-smoke/${name}")
            file(MAKE_DIRECTORY "${work}/corpus")
            set(seeds "")
            foreach(dir IN LISTS arg_SEEDS)
                list(APPEND seeds "${PROJECT_SOURCE_DIR}/${dir}")
            endforeach()
            # New inputs go into the first corpus folder (in the build tree); the seed folders stay untouched.
            add_test(NAME fuzz-smoke.${name}
                     COMMAND ${name} -seed=1 -max_total_time=${OPENMOO2_FUZZ_SMOKE_SECONDS} -timeout=20 -rss_limit_mb=2048
                             -max_len=65536 -print_final_stats=1 "-artifact_prefix=${work}/" "${work}/corpus" ${seeds}
                     WORKING_DIRECTORY "${work}")
            set_tests_properties(fuzz-smoke.${name} PROPERTIES LABELS fuzz-smoke TIMEOUT 300)
        endfunction()
        openmoo2_add_fuzzer(fuzz_script fuzz/script_fuzz.cpp LIBS openmoo2::scripting SEEDS tests/fuzz/script-seeds)
        openmoo2_add_fuzzer(fuzz_lbx fuzz/lbx_fuzz.cpp LIBS openmoo2::formats SEEDS tests/fuzz/lbx-seeds)
        openmoo2_add_fuzzer(fuzz_disc fuzz/disc_fuzz.cpp LIBS openmoo2::formats SEEDS tests/fuzz/disc-seeds)
        openmoo2_add_fuzzer(fuzz_disc_open fuzz/disc_open_fuzz.cpp LIBS openmoo2::formats SEEDS tests/fuzz/disc_open-seeds)
        openmoo2_add_fuzzer(fuzz_zip fuzz/zip_fuzz.cpp LIBS openmoo2::formats SEEDS tests/fuzz/zip-seeds)
        openmoo2_add_fuzzer(fuzz_gfx fuzz/gfx_fuzz.cpp LIBS openmoo2::formats SEEDS tests/fuzz/gfx-seeds)
        openmoo2_add_fuzzer(fuzz_smk fuzz/smk_fuzz.cpp LIBS openmoo2::formats SEEDS tests/fuzz/smk-seeds)
        openmoo2_add_fuzzer(fuzz_save fuzz/save_fuzz.cpp LIBS openmoo2::save SEEDS tests/fuzz/save-seeds)
        openmoo2_add_fuzzer(fuzz_remake_save fuzz/remake_save_fuzz.cpp LIBS openmoo2::save SEEDS tests/fuzz/remake_save-seeds)
        openmoo2_add_fuzzer(fuzz_sidecar fuzz/sidecar_fuzz.cpp LIBS openmoo2::save SEEDS tests/fuzz/sidecar-seeds)
        openmoo2_add_fuzzer(fuzz_replay fuzz/replay_fuzz.cpp LIBS openmoo2::app SEEDS tests/fuzz/replay-seeds)
        openmoo2_add_fuzzer(fuzz_order fuzz/order_fuzz.cpp LIBS openmoo2::sim SEEDS tests/fuzz/order-seeds)
        openmoo2_add_fuzzer(fuzz_campaign fuzz/campaign_fuzz.cpp LIBS openmoo2::campaign SEEDS tests/fuzz/campaign-seeds)
        openmoo2_add_fuzzer(fuzz_campaign_file fuzz/campaign_file_fuzz.cpp LIBS openmoo2::campaign
                            SEEDS tests/fuzz/campaign-file-seeds)
        openmoo2_add_fuzzer(fuzz_campaign_script fuzz/campaign_script_fuzz.cpp LIBS openmoo2::campaign openmoo2::content
                            openmoo2::save Catch2::Catch2 SEEDS tests/fuzz/campaign-script-seeds)
        target_compile_definitions(fuzz_campaign_script PRIVATE OPENMOO2_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
        openmoo2_add_fuzzer(fuzz_mod fuzz/mod_fuzz.cpp LIBS openmoo2::mods SEEDS tests/fuzz/mod-seeds)
        openmoo2_add_fuzzer(fuzz_mod_script fuzz/mod_script_fuzz.cpp LIBS openmoo2::mods openmoo2::content
                            openmoo2::save Catch2::Catch2 SEEDS tests/fuzz/mod-script-seeds)
        target_compile_definitions(fuzz_mod_script PRIVATE OPENMOO2_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
        openmoo2_add_fuzzer(fuzz_net_channel fuzz/net_channel_fuzz.cpp LIBS openmoo2::net SEEDS tests/fuzz/net-channel-seeds)
        openmoo2_add_fuzzer(fuzz_net_word fuzz/net_word_fuzz.cpp LIBS openmoo2::net unofficial-sodium::sodium SEEDS tests/fuzz/net-word-seeds)
        openmoo2_add_fuzzer(fuzz_net_message fuzz/net_message_fuzz.cpp LIBS openmoo2::app SEEDS tests/fuzz/net-message-seeds)
        openmoo2_add_fuzzer(fuzz_document fuzz/document_fuzz.cpp LIBS openmoo2::editor SEEDS tests/fuzz/campaign-seeds)
        openmoo2_add_fuzzer(fuzz_text_table fuzz/text_table_fuzz.cpp LIBS openmoo2::editor
                            SEEDS tests/fuzz/text-table-seeds)
        openmoo2_add_fuzzer(fuzz_text fuzz/text_fuzz.cpp LIBS openmoo2::formats SEEDS tests/fuzz/text-seeds)
        openmoo2_add_fuzzer(fuzz_links fuzz/links_fuzz.cpp LIBS openmoo2::save SEEDS tests/fuzz/links-seeds)
        openmoo2_add_fuzzer(fuzz_lines fuzz/lines_fuzz.cpp LIBS openmoo2::app SEEDS tests/fuzz/lines-seeds)
        openmoo2_add_fuzzer(fuzz_settings fuzz/settings_fuzz.cpp LIBS openmoo2::app SEEDS tests/fuzz/settings-seeds)
        openmoo2_add_fuzzer(fuzz_png fuzz/png_fuzz.cpp LIBS openmoo2::formats SEEDS tests/fuzz/png-seeds)
        openmoo2_add_fuzzer(fuzz_picture fuzz/picture_fuzz.cpp LIBS openmoo2::formats SEEDS tests/fuzz/picture-seeds)
        openmoo2_add_fuzzer(fuzz_sound fuzz/sound_fuzz.cpp LIBS openmoo2::audio SEEDS tests/fuzz/sound-seeds)
        target_compile_options(openmoo2_flac PRIVATE -fsanitize=fuzzer-no-link)
        target_compile_options(openmoo2_vorbis PRIVATE -fsanitize=fuzzer-no-link)
        # The same with libFLAC built once more, for this program alone: with the name below it does not look at check
        # sums, which hardly any made-up block would have.
        openmoo2_add_fuzzer(fuzz_flac fuzz/sound_fuzz.cpp LIBS openmoo2::audio SEEDS tests/fuzz/sound-seeds)
        get_target_property(flac_sources openmoo2_flac SOURCES)
        list(TRANSFORM flac_sources PREPEND "${PROJECT_SOURCE_DIR}/src/formats/" REGEX "^src/")
        add_library(openmoo2_flac_believes OBJECT ${flac_sources})
        target_include_directories(openmoo2_flac_believes SYSTEM PRIVATE $<TARGET_PROPERTY:openmoo2_flac,INCLUDE_DIRECTORIES>)
        target_compile_definitions(openmoo2_flac_believes PRIVATE $<TARGET_PROPERTY:openmoo2_flac,COMPILE_DEFINITIONS>
                                   FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION)
        target_compile_options(openmoo2_flac_believes PRIVATE $<TARGET_PROPERTY:openmoo2_flac,COMPILE_OPTIONS>)
        target_sources(fuzz_flac PRIVATE $<TARGET_OBJECTS:openmoo2_flac_believes>)  # goes before the library's
    else()
        message(WARNING "OPENMOO2_BUILD_FUZZERS is ON but the compiler does not support -fsanitize=fuzzer; skipping")
    endif()
endif()

# Parity of the C++ save reader with the Python reference (savecmp.py), data-gated: registered only when MOO2_SAVE_DIR
# is set at configure time (the player's own saves; they are never copied into the repository).
if(Python3_FOUND AND DEFINED ENV{MOO2_SAVE_DIR})
    add_test(NAME save_parity_python
             COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/save/parity_check.py"
                     $<TARGET_FILE:openmoo2-tool> "${PROJECT_SOURCE_DIR}/original/tools/turncmp/savecmp.py"
                     "$ENV{MOO2_SAVE_DIR}")
    set_tests_properties(save_parity_python PROPERTIES TIMEOUT 300 LABELS data)
endif()
