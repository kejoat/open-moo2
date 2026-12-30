# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# What the program writes when it fails (#451, #1337, #1338, #1339, #1340): the hidden options --test-crash and --test-error
# end it, a crash report and the small log are there, and no file holds a folder of the test, of the program or of the
# rules. Run with -DGAME=<openmoo2> -DRULES=<data/rules> -DWORK=<folder>.
file(REMOVE_RECURSE "${WORK}")
set(ENV{OPENMOO2_CONFIG_DIR} "${WORK}/config")
# Where the reports of a program go that can write nowhere else.
file(MAKE_DIRECTORY "${WORK}/Jane Doe temp")
foreach(name IN ITEMS TMP TEMP TMPDIR)
    set(ENV{${name}} "${WORK}/Jane Doe temp")
endforeach()
get_filename_component(program "${GAME}" DIRECTORY)
get_filename_component(rules "${RULES}" ABSOLUTE)

# One run that must fail with a report in `folder`; `wanted` is a text of the report. The rest are further options.
function(fails what folder wanted)
    file(MAKE_DIRECTORY "${WORK}/Jane Doe data" "${WORK}/Jane Doe work")
    execute_process(COMMAND "${GAME}" --rules "${RULES}" --headless --mute --skip-intro --frames 5 --window 640x480
                            --data "${WORK}/Jane Doe data" --save-dir "${WORK}/Jane Doe saves" ${ARGN}
                    WORKING_DIRECTORY "${WORK}/Jane Doe work" RESULT_VARIABLE code OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 600)
    if(code STREQUAL "0")
        message(FATAL_ERROR "${what}: ended with code 0\n${out}${err}")
    endif()
    file(GLOB reports "${folder}/crash-*.txt")
    list(LENGTH reports count)
    if(NOT count EQUAL 1)
        message(FATAL_ERROR "${what}: ${count} crash reports instead of one (code ${code})\n${out}${err}")
    endif()
    file(READ "${reports}" text)
    if(NOT text MATCHES "${wanted}" OR NOT text MATCHES "game: none" OR NOT text MATCHES "End of report")
        message(FATAL_ERROR "${what}: the report has not '${wanted}', the game or the end:\n${text}")
    endif()
    file(GLOB logs "${WORK}/config/logs/*.log" "${WORK}/Jane Doe log/*.log" "${WORK}/Jane Doe work/*.log")
    foreach(log IN LISTS logs)
        file(READ "${log}" lines)
        string(APPEND text "${lines}")
    endforeach()
    foreach(private IN ITEMS "${WORK}" "${program}" "${rules}")
        file(TO_NATIVE_PATH "${private}" native)
        foreach(spelling IN ITEMS "${private}" "${native}")
            string(FIND "${text}" "${spelling}" found)
            if(NOT found EQUAL -1)
                message(FATAL_ERROR "${what}: the folder '${spelling}' is in the report or a log:\n${text}")
            endif()
        endforeach()
    endforeach()
    file(REMOVE_RECURSE "${folder}")
endfunction()

fails("a crash" "${WORK}/config/logs/crash" "App info" --test-crash)
file(READ "${WORK}/config/logs/openmoo2.log" small)
if(NOT small MATCHES "command line:")
    message(FATAL_ERROR "the small log has no start line:\n${small}")
endif()
# An error that leaves the main loop: the reason names a file, without its folder.
fails("an error" "${WORK}/config/logs/crash" "reason:   unhandled error: --test-error: cannot open 'openmoo2.ini'"
      --test-error)
# The same beside the window, where the game runs on a thread of its own (#2408): the report still names the reason.
# The error waits for the first picture of the window, and frames are ticks there: a busy machine is through with five of
# them before. So only the error ends that run.
set(ENV{SDL_VIDEO_DRIVER} "dummy")
fails("a crash beside the window" "${WORK}/config/logs/crash" "reason:   std::terminate" --real-time --test-crash)
fails("an error beside the window" "${WORK}/config/logs/crash"
      "reason:   unhandled error: --test-error: cannot open 'openmoo2.ini'" --real-time --test-error --frames 1000000)
unset(ENV{SDL_VIDEO_DRIVER})
# A thread beside the game's (#2537): the import screen's look for copies, the turn, the check of the data's edition, and what
# has a stack of a stated size (the game's loop beside the window, a campaign's script). The
# report names the error, or the full stack. With a sanitizer that one belongs to the sanitizer, which says so itself.
foreach(place IN ITEMS errand turn edition stack)
    set(more)
    if(place STREQUAL "errand")
        set(more --import-screen --import-source "${WORK}/Jane Doe game")
    elseif(place STREQUAL "stack")
        set(more --real-time)
        set(ENV{SDL_VIDEO_DRIVER} "dummy")
    endif()
    fails("an error nobody catches, in '${place}'" "${WORK}/config/logs/crash" "reason: [^\n]*--test-crash-in ${place}"
          --test-crash-in ${place} ${more})
    if(NOT SANITIZE)
        fails("a full stack in '${place}'" "${WORK}/config/logs/crash" "reason: [^\n]*(STACK_OVERFLOW|SIGSEGV)"
              --test-crash-in ${place}:overflow ${more})
    endif()
endforeach()
unset(ENV{SDL_VIDEO_DRIVER})
# The detailed log of one run has its reports beside it (docs/logging.md) and tells where the rules are.
fails("a run with --log-file" "${WORK}/Jane Doe log/crash" "App info" --test-crash --log debug --log-file
      "${WORK}/Jane Doe log/bug.log")
# The same with a name alone: the folder the program was started in is hidden as well (#1400).
fails("a run with --log-file and no folder" "${WORK}/Jane Doe work/crash" "App info" --test-crash --log debug
      --log-file bug.log)
# No folder for the logs: the report goes to the temporary folder.
file(REMOVE_RECURSE "${WORK}/config/logs")
file(WRITE "${WORK}/config/logs" "a file where the folder should be")
fails("a crash without a log folder" "${WORK}/Jane Doe temp/openmoo2-crash*" "App info" --test-crash)
