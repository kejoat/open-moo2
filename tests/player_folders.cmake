# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# Test runs leave the player's folders alone (#556): the real program runs with a made-up user folder, once ended by
# --frames and once told apart from a person only by SDL's invisible driver (that one is stopped after a few seconds).
# Nothing may appear in the made-up folder or beside the program. Run with -DGAME=<openmoo2> -DRULES=<data/rules> -DWORK=<folder>.
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/user/OpenMOO2/saves")
file(WRITE "${WORK}/user/OpenMOO2/saves/SAVE10.omsave" "the player's game")
foreach(name APPDATA LOCALAPPDATA HOME XDG_CONFIG_HOME XDG_DATA_HOME)
    set(ENV{${name}} "${WORK}/user")
endforeach()
unset(ENV{OPENMOO2_CONFIG_DIR})
unset(ENV{OPENMOO2_DATA_DIR})
set(ENV{SDL_VIDEO_DRIVER} "dummy")
set(ENV{SDL_AUDIO_DRIVER} "dummy")
get_filename_component(program_dir "${GAME}" DIRECTORY)
file(GLOB_RECURSE before "${WORK}/user/*")
file(GLOB beside_before "${program_dir}/*.ini" "${program_dir}/logs")
execute_process(COMMAND "${GAME}" --rules "${RULES}" --mute --skip-intro --frames 5 --window 640x480 --log info
                RESULT_VARIABLE code OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 600)
if(NOT code STREQUAL "0")
    message(FATAL_ERROR "the run with --frames ended with ${code}\n${out}${err}")
endif()
if(NOT "${out}${err}" MATCHES "a test run \\(by its options\\)")
    message(FATAL_ERROR "the log does not say that this is a test run\n${out}${err}")
endif()
# This run never ends by itself, so the time limit always stops it: the longer ones are for a computer on which the
# program has not said its first lines after 5 s (#1549).
foreach(seconds IN ITEMS 5 30 120)
    execute_process(COMMAND "${GAME}" --rules "${RULES}" --mute --skip-intro --window 640x480 --log info
                    RESULT_VARIABLE code OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT ${seconds})
    if("${out}${err}" MATCHES "a test run \\(video driver 'dummy'\\)")
        break()
    endif()
    message(STATUS "not said after ${seconds} s")
endforeach()
if(NOT "${out}${err}" MATCHES "a test run \\(video driver 'dummy'\\)")
    message(FATAL_ERROR "the invisible driver was not noticed (${code})\n${out}${err}")
endif()
file(GLOB_RECURSE after "${WORK}/user/*")
file(GLOB beside_after "${program_dir}/*.ini" "${program_dir}/logs")
if(NOT before STREQUAL after OR NOT beside_before STREQUAL beside_after)
    message(FATAL_ERROR "a test run wrote files: ${after} ${beside_after}")
endif()
file(READ "${WORK}/user/OpenMOO2/saves/SAVE10.omsave" save)
if(NOT save STREQUAL "the player's game")
    message(FATAL_ERROR "a test run wrote over the save of the player")
endif()
