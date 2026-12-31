# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# core: basic building blocks shared by every module (no SDL, no file-system policy, no game rules): logging, crash
# handler, SHA-256, version. Adapted from OpenA4.
configure_file(src/version.cpp.in ${CMAKE_CURRENT_BINARY_DIR}/version.cpp @ONLY)
# The number of the build (#943) follows the sources: looked at in every build, written only when it changes.
add_custom_target(openmoo2_build_number
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${PROJECT_SOURCE_DIR}" "-DOUT=${CMAKE_CURRENT_BINARY_DIR}/build_number.cpp"
            -P "${PROJECT_SOURCE_DIR}/cmake/BuildNumber.cmake"
    BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/build_number.cpp"
    COMMENT "Number of the build" VERBATIM)

find_package(spdlog CONFIG REQUIRED)
find_package(cpptrace CONFIG REQUIRED)

openmoo2_add_module(core SOURCES
    ${CMAKE_CURRENT_BINARY_DIR}/version.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/build_number.cpp
    src/log.cpp
    src/scopes.cpp
    src/crash.cpp
    src/pack.cpp
    src/sha256.cpp
    src/safe_file.cpp
    src/folder_lock.cpp
    src/rule_file.cpp
    src/rule_changes.cpp
    src/run_on_stack.cpp
    src/utf8.cpp
    src/read_file.cpp
    src/long_path.cpp
    src/game_format.cpp
    src/german_names.cpp
    src/own_words.cpp
    src/build_lists.cpp
    src/scouts.cpp
    src/battle_panel.cpp
    src/comfort_settings.cpp
    src/config_file.cpp
    src/config_old_texts.cpp
    src/private_file.cpp
    src/config_lines.cpp
    src/config_write.cpp
    src/system_info.cpp
    src/key_bindings.cpp
    src/key_texts.cpp
    src/font_letters.cpp
    src/json.cpp
    src/json_words.cpp
    src/json_write.cpp
    src/message_log.cpp
    src/map_notes.cpp)

add_dependencies(openmoo2_core openmoo2_build_number)

# spdlog and cpptrace stay private: other modules log through openmoo2/core/log.hpp only (ADR 0011).
target_link_libraries(openmoo2_core PRIVATE spdlog::spdlog cpptrace::cpptrace)
if(WIN32)
    target_link_libraries(openmoo2_core PRIVATE dbghelp   # MiniDumpWriteDump
                                                 advapi32)  # the rights of private_file.cpp
endif()
# Log lines show source paths relative to the repository root (other builds than Debug carry no root at all, see
# openmoo2_configure_target).
target_compile_definitions(openmoo2_core PRIVATE $<$<CONFIG:Debug>:OPENMOO2_SOURCE_ROOT="${PROJECT_SOURCE_DIR}/">)
