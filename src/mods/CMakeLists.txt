# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# mods: data mods (docs/design/mods.md, #158, Remake only): the reader of mod.json and of the numbers with its checks,
# the order of the switched-on mods and what they make of the rule tables. No SDL, no pictures, no folder of its own.
openmoo2_add_module(mods SOURCES src/mod.cpp src/order.cpp
                    DEPS openmoo2::core openmoo2::formats openmoo2::package openmoo2::sim)
