# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# net: what two programs of a network game say to each other as bytes (docs/design/network-messages.md, #1971): the
# checked reader and writer, whole messages over a line that takes packets, and the two interfaces a library for the
# connection and a service for finding each other stand behind (S52). It knows nothing of the game, opens no line itself.
openmoo2_add_module(net SOURCES src/channel.cpp src/wire.cpp DEPS openmoo2::core)
# The libraries of network play (#2483, docs/design/network-library.md): private, nobody else sees them
# (scripts/ci/check_layers.py). Not on macOS, which is only compiled: the network library refuses libsodium on ARM.
if(NOT APPLE)
    find_package(unofficial-sodium CONFIG REQUIRED)
    find_package(GameNetworkingSockets CONFIG REQUIRED)
    target_link_libraries(openmoo2_net PRIVATE GameNetworkingSockets::static unofficial-sodium::sodium)
endif()
