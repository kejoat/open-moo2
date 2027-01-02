# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# mods: data mods (docs/design/mods.md, #158, Remake only): the reader of mod.json and of the numbers with its checks,
# the order of the switched-on mods, what they make of the rule tables, and their scripts in a game (#2801). No SDL,
# no pictures, no folder of its own.
openmoo2_add_module(mods SOURCES src/mod.cpp src/order.cpp src/script.cpp src/script_moments.cpp src/script_names.cpp src/script_sights.cpp src/script_trial.cpp
                            src/trial_sights.cpp src/window.cpp
                    DEPS openmoo2::core openmoo2::formats openmoo2::package openmoo2::scripting openmoo2::sim)
