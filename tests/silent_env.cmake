# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# Every test ctest knows gets the silent environment from ctest itself, not only from build.ps1 and build.sh (#1549):
# each variable has to stand as often in the ENVIRONMENT_MODIFICATION lists as there are tests. Run with -DCTEST=<ctest>
# -DBUILD=<tests build folder> [-DCONFIG=<configuration>] -P silent_env.cmake.
set(config)
if(CONFIG)
    set(config -C "${CONFIG}")
endif()
execute_process(COMMAND "${CTEST}" --test-dir "${BUILD}" ${config} --show-only=json-v1
                RESULT_VARIABLE code OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT code STREQUAL "0")
    message(FATAL_ERROR "ctest --show-only ended with '${code}'\n${err}")
endif()
string(JSON count LENGTH "${out}" tests)
if(count LESS 2)
    message(FATAL_ERROR "ctest knows only ${count} tests\n${out}")
endif()
string(LENGTH "${out}" whole)
# The tests of the network line must not be skipped where they may run (silent_tests.cmake in CMakeLists.txt).
if((NOT CMAKE_HOST_WIN32 OR DEFINED ENV{CI}) AND NOT out MATCHES "\"OPENMOO2_LINE_TESTS=set:1")
    message(FATAL_ERROR "no test gets OPENMOO2_LINE_TESTS: the tests of the network line would all be skipped")
endif()
foreach(wanted IN ITEMS "SDL_AUDIO_DRIVER=set:dummy" "SDL_AUDIODRIVER=set:dummy" "OPENMOO2_MUTE=set:1"
                        "SDL_VIDEO_DRIVER=set:offscreen" "LSAN_OPTIONS=set:suppressions=")
    string(REPLACE "\"${wanted}" "" rest "${out}")
    string(LENGTH "${rest}" left)
    string(LENGTH "\"${wanted}" each)
    math(EXPR found "(${whole} - ${left}) / ${each}")
    if(found LESS count)
        message(FATAL_ERROR "${found} of ${count} tests get ${wanted}")
    endif()
endforeach()
message(STATUS "all ${count} tests get the silent environment")
