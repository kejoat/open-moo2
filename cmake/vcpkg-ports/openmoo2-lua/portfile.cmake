# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# Lua 5.5 for the closed room of the scripts (ADR 0009, docs/design/scripting.md), adapted from OpenA4's port: compiled
# as C++ (Lua errors are C++ exceptions, so destructors run), fixed hash seed and sort pivot, strict floating point.
# The overrides come in through LUA_USER_H (openmoo2_lua_user.h) and one extra source file (openmoo2_lua_det.c). Lua's
# own sources are changed by small patches only. Taken over from OpenA4:
#   lstrlib-match-steps   the pattern matcher reports its steps, so backtracking and long scans cost instructions
#   lvm-compare-bytes     comparisons of strings report the bytes they compare, for the same reason
#   lobject-float-text    "nan" and "inf" are written the same with every C library
#   lauxlib-buffer-copy   long results become regular strings, so the allocator sees and limits them
# New here, each closes a way to hide work from the count, or a result that differs from run to run:
#   lvm-keys-and-chains   tables and functions cannot be keys (order by address); chains of metatables end after 100 and
#                         report every step
#   ltable-next-rehash    next() reports every place it looks at, a table that is built anew reports its size
#   lobject-number-text   numbers from texts and texts from numbers have a price; a text of more than 500 letters is no
#                         number, because some C libraries read only its first 768 digits
#   ltm-varargs           copying "..." and the parameters before it reports the number of values
#   ltablib-sort-steps    table.sort reports every comparison
#   ltable-chains, lstring-chains   keys and texts made to have the same hash: chains report every eight steps; '#' of a
#                         table without order reports every key it asks for
#   lstrlib-class-repl    classes "[...]" and replacements are reported every time they are read
#   ltablib-element-steps insert, remove, move, concat and unpack report every element and can be ended there
#   ldebug-errors         an error has a price, higher inside of other calls of C, and so has looking for names and lines
#                         for its message
#   lstrlib-match-errors  an error out of a pattern costs more the deeper the search was
#   ldo-copied-values     results and arguments that are handed on report their number
#   lfunc-upvalue-search  a new function reports how long it looked for the variables it shares
#   lvm-float-rest        '%' of fractions has a price
#   lparser-searches      the compiler reports searches through names, labels and jumps, and ends at the limit
#   lcode-fixed-keys      the compiler uses fixed values instead of addresses as keys, else the count of instructions
#                         differs from run to run
#   lgc-removed-texts     a text that is removed as a key lives until its table is built anew: next() finds it always, not
#                         only when an equal text happens to have the same address
#   lstate-ending         when a script is over, nothing of it runs any more and its memory is not collected again; closing
#                         a variable is counted
# For the authors of scripts: every fault in a text names its line.
#   lcode-powers          a power that is an error here (2^0.5) is not calculated while compiling: the error comes when the
#                         line runs, and a script that never runs it loads
#   lparser-levels        too many levels of brackets, blocks or functions are an error of the text
# Known faults of 5.5.1 (www.lua.org/bugs.html, read on 2026-12-26), repaired in our own words:
#   lapi-message-memory   number 9: no memory for the text of an error is a memory error, not a message made of wrong values
#   ltm-varargs-overflow  number 10: a function whose "..." did not fit onto the stack has none. Only the library debug
#                         could read the wrong ones, and the room has none
# The others are left: 4 to 6, 8 and 12 need coroutines, weak tables, finalizers or files, which are missing in the room;
# 1 needs settings of the collector; 2, 3, 7 and 11 give the same result on every system or are replaced here.
vcpkg_check_linkage(ONLY_STATIC_LIBRARY)

vcpkg_download_distfile(ARCHIVE
    URLS "https://www.lua.org/ftp/lua-${VERSION}.tar.gz"
    FILENAME "lua-${VERSION}.tar.gz"
    SHA512 1c8cb3d7194732d7685f80a30e0804cb24dc6aee1f8d1383bb9fd5d0699b84c70b823e686555dfa8fd61a32f32c0c687a8419ff4aa285f39d4f3bf3d5cd635c0
)
vcpkg_extract_source_archive(SOURCE_PATH ARCHIVE "${ARCHIVE}" PATCHES
    lstrlib-match-steps.patch
    lvm-compare-bytes.patch
    lobject-float-text.patch
    lauxlib-buffer-copy.patch
    lvm-keys-and-chains.patch
    ltable-next-rehash.patch
    lobject-number-text.patch
    ltm-varargs.patch
    ltablib-sort-steps.patch
    ltable-chains.patch
    lstring-chains.patch
    lstrlib-class-repl.patch
    ltablib-element-steps.patch
    ldebug-errors.patch
    lcode-fixed-keys.patch
    lvm-float-rest.patch
    ldo-copied-values.patch
    lfunc-upvalue-search.patch
    lparser-searches.patch
    lapi-message-memory.patch
    lstate-ending.patch
    lgc-removed-texts.patch
    lstrlib-match-errors.patch
    ltm-varargs-overflow.patch
    lcode-powers.patch
    lparser-levels.patch
)

file(COPY
    "${CMAKE_CURRENT_LIST_DIR}/CMakeLists.txt"
    "${CMAKE_CURRENT_LIST_DIR}/openmoo2_lua_user.h"
    "${CMAKE_CURRENT_LIST_DIR}/openmoo2_lua.h"
    "${CMAKE_CURRENT_LIST_DIR}/openmoo2_lua_det.c"
    DESTINATION "${SOURCE_PATH}")

vcpkg_cmake_configure(SOURCE_PATH "${SOURCE_PATH}")
vcpkg_cmake_install()
vcpkg_copy_pdbs()
vcpkg_cmake_config_fixup(PACKAGE_NAME openmoo2-lua CONFIG_PATH share/openmoo2-lua)
file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include")

# The licence is the last section of doc/readme.html.
file(READ "${SOURCE_PATH}/doc/readme.html" readme)
string(REGEX REPLACE "^.*<H2><A NAME=\"license\">License</A></H2>" "" license "${readme}")
string(REGEX REPLACE [[<A HREF="([^"]+)">([^<]*)</A>]] "\\2 [\\1]" license "${license}")
string(REGEX REPLACE "<[^>]*>" "" license "${license}")
string(REPLACE "&copy;" "(C)" license "${license}")
string(REPLACE "&ndash;" "-" license "${license}")
string(REGEX REPLACE "Last update:.*$" "" license "${license}")
string(REGEX REPLACE "\n\n+" "\n\n" license "${license}")
file(WRITE "${CURRENT_PACKAGES_DIR}/share/${PORT}/copyright" "${license}")
file(INSTALL "${CMAKE_CURRENT_LIST_DIR}/usage" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")
