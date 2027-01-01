# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# editor: the campaign editor without its pages (docs/design/campaign-editor-steps.md, #288): the document with commands
# and undo, ids, the folder with its copies, mistakes in plain words; the chart of its stations with what can be done
# there; for the guide the plan of a map, numbers that fit its galaxy, and the work on it. No SDL, no pictures.
openmoo2_add_module(editor SOURCES src/document.cpp src/ids.cpp src/kept_version.cpp src/copies.cpp src/storage.cpp src/plain_words.cpp
                    src/galaxy_facts.cpp src/plan.cpp src/advice.cpp src/chart.cpp src/chart_edit.cpp src/chart_awards.cpp
                    src/chart_check.cpp src/named_texts.cpp src/show_me.cpp src/text_table.cpp src/own_text.cpp src/text_rule.cpp
                    src/rule_forms.cpp src/rule_parts.cpp
                    src/rules.cpp src/rule_edit.cpp src/story.cpp src/work.cpp
                    DEPS openmoo2::core openmoo2::formats openmoo2::campaign)
