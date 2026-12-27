# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# editor: the campaign editor without its pages (docs/design/campaign-editor-steps.md, #288): the document with commands
# and undo, ids, the folder with its copies, mistakes in plain words; for the guide the plan of a campaign of one map,
# numbers that fit its galaxy, and the work on it. No SDL, no pictures.
openmoo2_add_module(editor SOURCES src/document.cpp src/ids.cpp src/copies.cpp src/storage.cpp src/plain_words.cpp
                    src/galaxy_facts.cpp src/plan.cpp src/advice.cpp src/work.cpp
                    DEPS openmoo2::core openmoo2::campaign)
