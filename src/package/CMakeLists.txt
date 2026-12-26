# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# package: the files of strangers that change the game (docs/design/mods.md section 5, campaign-next.md section 6): one
# archive that is read and never unpacked, its limits and allowed names, the head `package` and the words of its author.
# Knows nothing of rules or maps; campaign and mods stand on it and never on each other.
openmoo2_add_module(package SOURCES src/archive.cpp src/head.cpp src/names.cpp src/words.cpp
                    DEPS openmoo2::core openmoo2::formats)
