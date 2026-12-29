# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# Writes the number of a build (#943, docs/building.md): the first ten digits of a SHA-256 over the program's sources,
# its rule tables and what its libraries are made of (vcpkg.json, our own recipes with their patches), so that two builds between two releases can be told apart. It needs no git, and line ends do not count:
# the same sources have the same number on every system. Runs at every build; the file only changes with the number.
# Call: cmake -DROOT=<source folder> -DOUT=<file.cpp> -P BuildNumber.cmake
file(GLOB_RECURSE files LIST_DIRECTORIES false RELATIVE "${ROOT}"
     "${ROOT}/src/*.cpp" "${ROOT}/src/*.hpp" "${ROOT}/src/*.inc" "${ROOT}/src/*.in" "${ROOT}/src/*.c" "${ROOT}/data/rules/*.rules"
     "${ROOT}/cmake/vcpkg-ports/*")
list(APPEND files "vcpkg.json")
list(SORT files COMPARE STRING CASE SENSITIVE)
set(all "")
foreach(name IN LISTS files)
    file(READ "${ROOT}/${name}" text)
    string(REPLACE "\r" "" text "${text}")
    string(SHA256 number "${text}")
    string(APPEND all "${name} ${number}\n")
endforeach()
string(SHA256 number "${all}")
string(SUBSTRING "${number}" 0 10 number)
set(source "// Generated at every build by cmake/BuildNumber.cmake.
#include \"openmoo2/core/version.hpp\"

std::string_view openmoo2::build_number() noexcept {
    return \"${number}\";
}
")
set(before "")
if(EXISTS "${OUT}")
    file(READ "${OUT}" before)
endif()
if(NOT before STREQUAL source)
    file(WRITE "${OUT}" "${source}")
endif()
