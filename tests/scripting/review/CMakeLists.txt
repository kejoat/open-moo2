# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# Review build (#636), apart from the game: patched Lua AND the closed room under AddressSanitizer and
# UndefinedBehaviorSanitizer, with Lua's own assertions. Needs clang; downloads nothing.
#   cmake -G Ninja -S tests/scripting/review -B DIR -DCMAKE_CXX_COMPILER=clang++ -DLUA_SRC=<patched source> [-DHARD=ON]
# LUA_SRC: Lua 5.5.1 with the patches and extra files of cmake/vcpkg-ports/openmoo2-lua. HARD moves the stack and collects
# all garbage at every chance (Lua's own HARDSTACKTESTS and HARDMEMTESTS). STUBS: folder with a log without spdlog.
cmake_minimum_required(VERSION 3.25)
project(room_review LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
option(HARD "Move the stack and collect garbage at every chance" OFF)
set(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../..")
add_compile_options(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
add_link_options(-fsanitize=address,undefined)
add_subdirectory("${LUA_SRC}" lua)
option(CHECKS "Lua's own assertions (they find the long '__mode' text at once)" ON)
if(CHECKS)
    target_compile_definitions(lua PRIVATE LUAI_ASSERT LUA_USE_APICHECK)
endif()
if(HARD)
    target_compile_definitions(lua PRIVATE HARDSTACKTESTS HARDMEMTESTS)
endif()
add_executable(room_fuzz room_fuzz.cpp "${STUBS}/log_stub.cpp" "${ROOT}/src/scripting/src/campaign_api.cpp"
    "${ROOT}/src/scripting/src/script_host.cpp" "${ROOT}/src/scripting/src/script_text.cpp" "${ROOT}/src/scripting/src/room.cpp"
    "${ROOT}/src/scripting/src/room_library.cpp" "${ROOT}/src/scripting/src/lua_engine.cpp" "${ROOT}/src/scripting/src/page.cpp")
# The room's own realloc goes through the fuzzer, which can refuse it.
set_source_files_properties("${ROOT}/src/scripting/src/room.cpp" PROPERTIES COMPILE_OPTIONS
    "-include;${CMAKE_CURRENT_SOURCE_DIR}/refuse_memory.hpp")
target_include_directories(room_fuzz PRIVATE "${STUBS}" "${ROOT}/src/scripting/include" "${ROOT}/src/scripting/src"
    "${ROOT}/src/core/include" "${LUA_SRC}")
target_link_libraries(room_fuzz PRIVATE lua)
