# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# scripting: scripts of campaigns (#159, docs/design/scripting.md): the list of functions, the host that starts and stops
# a script, and the closed room that runs Lua (overlay port cmake/vcpkg-ports/openmoo2-lua).
find_package(openmoo2-lua CONFIG REQUIRED)
openmoo2_add_module(scripting SOURCES src/campaign_api.cpp src/script_host.cpp src/script_text.cpp src/page.cpp src/room.cpp
    src/room_library.cpp src/lua_engine.cpp DEPS openmoo2::core)
# Private: nobody else sees Lua, not even its headers.
target_link_libraries(openmoo2_scripting PRIVATE openmoo2-lua::lua)
