# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# net: what two programs of a network game say to each other as bytes (docs/design/network-messages.md, #1971): the
# checked reader and writer, whole messages over a line that takes packets, and the two interfaces a library for the
# connection and a service for finding each other stand behind (S52). It knows nothing of the game, opens no line itself.
# The line of network play (#2483, docs/design/network-library.md): its libraries are private, nobody else sees them
# (scripts/ci/check_layers.py); found in the root CMakeLists.txt. Not on macOS, which is only compiled: the network
# library refuses libsodium on ARM. no_line.cpp stands in for both there.
set(line_sources src/no_line.cpp)
if(NOT APPLE)
    set(line_sources src/code_word.cpp src/library_line.cpp src/word_door.cpp)
endif()
openmoo2_add_module(net SOURCES src/address.cpp src/cards.cpp src/channel.cpp src/wire.cpp ${line_sources} DEPS openmoo2::core)
if(WIN32)
    target_link_libraries(openmoo2_net PRIVATE iphlpapi)  # the list of the network cards (cards.cpp)
endif()
if(NOT APPLE)
    target_link_libraries(openmoo2_net PRIVATE GameNetworkingSockets::static unofficial-sodium::sodium)
endif()
