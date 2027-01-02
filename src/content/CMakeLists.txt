# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# content: edition database, source discovery, identification and importer of the player's own game data (issue #30).
# Reads only data files (*.LBX), never executables or rule tables (ADR 0001 amendment). The edition table is generated
# by scripts/gen_edition_table.py (names, sizes and hashes only). DataFiles (#61) is the game's read-only view of the
# imported data folder.
openmoo2_add_module(content
    SOURCES
        src/data_files.cpp
        src/data_language.cpp
        src/edition.cpp
        src/error.cpp
        src/exchange.cpp
        src/first_start.cpp
        src/computer_places.cpp
        src/galaxy_inputs.cpp
        src/new_game_data.cpp
        src/importer.cpp
        src/message_text.cpp
        src/prepared.cpp
        src/rule_set.cpp
        src/paths.cpp
        src/picture_book.cpp
        src/source.cpp
        src/warnings.cpp
    DEPS openmoo2::sim openmoo2::formats openmoo2::core)

# The rule tables this program is built with, as one number: the program tells the player's own tables from them (#936,
# shipped_rule_set() in rule_set.cpp makes the same number of the files it finds).
file(GLOB rule_files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/data/rules/classic-1.31/*.rules")
list(SORT rule_files)
set(rule_text "")
foreach(rule_file IN LISTS rule_files)
    file(READ "${rule_file}" text)
    get_filename_component(name "${rule_file}" NAME)
    string(APPEND rule_text "${name}\n${text}")
endforeach()
string(REPLACE "\r" "" rule_text "${rule_text}")
string(SHA256 rules_number "${rule_text}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${rule_files})
set_source_files_properties(src/rule_set.cpp PROPERTIES COMPILE_DEFINITIONS "OPENMOO2_SHIPPED_RULES=\"${rules_number}\"")

if(WIN32)
    target_link_libraries(openmoo2_content PUBLIC advapi32)   # registry (GOG install path, Steam path)
endif()
