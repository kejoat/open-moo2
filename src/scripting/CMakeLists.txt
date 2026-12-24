# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# scripting: scripts of campaigns (#159, docs/design/scripting.md). The list of functions and the host need no Lua. The
# closed room that runs Lua is built only with OPENMOO2_LUA, which needs the overlay port cmake/vcpkg-ports/openmoo2-lua.
option(OPENMOO2_LUA "Build the closed room for Lua scripts (needs the port openmoo2-lua)" OFF)

set(sources src/campaign_api.cpp src/script_host.cpp)
if(OPENMOO2_LUA)
    find_package(openmoo2-lua CONFIG REQUIRED)
    list(APPEND sources src/room.cpp src/room_library.cpp src/lua_engine.cpp)
endif()
openmoo2_add_module(scripting SOURCES ${sources} DEPS openmoo2::core)
if(OPENMOO2_LUA)
    # Private: nobody else sees Lua, not even its headers.
    target_link_libraries(openmoo2_scripting PRIVATE openmoo2-lua::lua)
endif()
