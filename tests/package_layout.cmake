# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# The layout of a package on every build, not only when packages are made (#2530, #2531, #2533): installs the programs into a
# folder of the test, compares it with the list of packaging/contents.py and makes a first start out of it. Run with
# -DBUILD=<build folder> -DSOURCES=<sources> -DPYTHON=<python> -DSYSTEM=windows|linux -DCONFIG=<configuration> -DWORK=<folder>.
file(REMOVE_RECURSE "${WORK}")
function(must what)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE code OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT code STREQUAL "0")
        message(FATAL_ERROR "${what} (${code})\n${out}${err}")
    endif()
    string(REGEX MATCH "(contents|first start): [0-9]+[^\n]*" said "${out}")
    message(STATUS "${what}: ${said}")
endfunction()
must("cmake --install" "${CMAKE_COMMAND}" --install "${BUILD}" --prefix "${WORK}/usr" --config "${CONFIG}")
must("the files of a package" "${PYTHON}" -I "${SOURCES}/packaging/contents.py" stage "${WORK}/usr" --build "${BUILD}"
     --system ${SYSTEM} --list "${WORK}/contents.txt")
file(GLOB program "${WORK}/usr/bin/openmoo2" "${WORK}/usr/bin/openmoo2.exe")
must("a first start" "${PYTHON}" -I "${SOURCES}/packaging/first_start.py" --german -- "${program}")
file(REMOVE_RECURSE "${WORK}")
