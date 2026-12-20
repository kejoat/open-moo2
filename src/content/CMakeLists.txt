# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# content: edition database, source discovery, identification and importer of the player's own game data (issue #30).
# Reads only data files (*.LBX), never executables or rule tables (ADR 0001 amendment). The edition table is generated
# by scripts/gen_edition_table.py (names, sizes and hashes only). DataFiles (#61) is the game's read-only view of the
# imported data folder.
openmoo2_add_module(content
    SOURCES
        src/data_files.cpp
        src/edition.cpp
        src/first_start.cpp
        src/galaxy_inputs.cpp
        src/new_game_data.cpp
        src/importer.cpp
        src/message_text.cpp
        src/prepared.cpp
        src/rule_set.cpp
        src/paths.cpp
        src/source.cpp
        src/warnings.cpp
    DEPS openmoo2::sim openmoo2::formats openmoo2::core)
if(WIN32)
    target_link_libraries(openmoo2_content PUBLIC advapi32)   # registry (GOG install path, Steam path)
endif()
