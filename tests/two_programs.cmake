# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# Starts the program twice on this computer (#2482, #2595): one opens a game of two people, the other joins it with the
# code of its seat, and both are played by the same scripted clicks. Afterwards the game of the first one has to be some
# turns further. Meanwhile a third program guesses at codes until nobody listens to it any more. Made-up data, no window,
# no sound, folders of the test's own; the line is on 127.0.0.1.
if(CMAKE_HOST_WIN32 AND NOT DEFINED ENV{CI})
    message(STATUS "two programs: skipped, the firewall of this computer could ask with a window")
    return()
endif()
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/host" "${WORK}/guest")
set(ENV{OPENMOO2_NET_FILES} "${WORK}")
set(ENV{OPENMOO2_LINE_TESTS} 1) # the one who guesses calls 127.0.0.1 (tests/net/stay_here.cpp)
set(ENV{OPENMOO2_MUTE} 1)
set(ENV{SDL_VIDEO_DRIVER} offscreen)
set(ENV{SDL_AUDIO_DRIVER} dummy)
execute_process(COMMAND "${TESTS}" "[net-files]" RESULT_VARIABLE made OUTPUT_VARIABLE said ERROR_VARIABLE said)
if(NOT made EQUAL 0)
    message(FATAL_ERROR "two programs: the files were not made\n${said}")
endif()
# A click that closes a window or a call, then TURN, again and again. Whoever does not play has nothing to click on.
set(frames 9000)
set(clicks "")
foreach(tick RANGE 100 ${frames} 100)
    math(EXPR turn "${tick} + 50")
    string(APPEND clicks "at ${tick} click 320 300\nat ${turn} click 576 455\n")
endforeach()
file(WRITE "${WORK}/clicks.txt" "${clicks}")
math(EXPR frames "${frames} + 200")
string(RANDOM LENGTH 4 ALPHABET 0123456789 four)
set(port "2${four}")
set(both --rules "${RULES}" --headless --mute --skip-intro --data "${WORK}/data" --window 640x480
    --input-script "${WORK}/clicks.txt" --frames ${frames} --log warn,app=info,start=info)
set(ENV{OPENMOO2_NET_PLACE} "127.0.0.1:${port}")
# All three run side by side.
execute_process(
    COMMAND "${GAME}" ${both} --settings "${WORK}/host/settings.ini" --save-dir "${WORK}/host" --load "${WORK}/START.omsave"
            --save-to "${WORK}/END.omsave" --host ${port} --net-seats 1 --codes "${WORK}/codes.txt"
    COMMAND "${GAME}" ${both} --settings "${WORK}/guest/settings.ini" --save-dir "${WORK}/guest" --join 127.0.0.1:${port}
            --code "@${WORK}/codes.txt"
    COMMAND "${TESTS}" "[net-guesses]"
    RESULTS_VARIABLE ends OUTPUT_VARIABLE said ERROR_VARIABLE log TIMEOUT 800)
file(WRITE "${WORK}/log.txt" "${log}\n${said}")
string(LENGTH "${log}" size)
if(size GREATER 12000)
    math(EXPR from "${size} - 12000")
    string(SUBSTRING "${log}" ${from} -1 log)
endif()
if(NOT ends STREQUAL "0;0;0")
    message(FATAL_ERROR "two programs: they ended with ${ends}\n${log}")
endif()
if(EXISTS "${WORK}/codes.txt")
    message(FATAL_ERROR "two programs: the file with the codes stayed behind")
endif()
execute_process(COMMAND "${TESTS}" "[net-check]" RESULT_VARIABLE played OUTPUT_VARIABLE said ERROR_VARIABLE said)
message(STATUS "${said}")
if(NOT played EQUAL 0)
    message(FATAL_ERROR "two programs: the game did not go on\n${log}")
endif()
