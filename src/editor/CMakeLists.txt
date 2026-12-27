# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# editor: the campaign editor without its pages (docs/design/campaign-editor-steps.md, #288): the document with commands
# and undo, ids, the folder with its copies, mistakes in plain words. No SDL, no pictures.
openmoo2_add_module(editor SOURCES src/document.cpp src/ids.cpp src/copies.cpp src/storage.cpp src/plain_words.cpp
                    DEPS openmoo2::core openmoo2::campaign)
