// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// OpenMOO2's additions to Lua 5.5, adapted from OpenA4 (installed next to lua.h; compiled as C++, so no extern "C").
#ifndef OPENMOO2_LUA_H
#define OPENMOO2_LUA_H

#include "lua.h"

// lua_newstate with a constant seed for the string hashes (Lua's own mixes time and an address in), so pairs() visits
// keys in the same order on every run and PC.
lua_State *openmoo2_lua_newstate(lua_Alloc allocate, void *userdata);

// Turns weak tables off for this state: the garbage collector ignores every '__mode' from now on. Call it once after
// openmoo2_lua_newstate, before any script runs.
void openmoo2_lua_disable_weak_tables(lua_State *L);

// For a hook that is about to raise an error: keeps hooks on for the code that runs while the error travels
// (message handlers, coroutines).
void openmoo2_lua_allow_hooks(lua_State *L);

// Work of the pattern matcher (find, match, gmatch, gsub) that the count hook cannot see: every match step, scanned
// character and compared byte is reported here (one function for the process; NULL = none). It may raise a Lua error.
typedef void (*openmoo2_lua_StepFunction)(lua_State *L, size_t steps);
void openmoo2_lua_set_step_function(openmoo2_lua_StepFunction function);

// Bytes compared by '==' and '<' of long strings and by table keys (one function for the process; NULL = none).
// Called without a lua_State; it must not raise an error.
typedef void (*openmoo2_lua_CompareFunction)(size_t bytes);
void openmoo2_lua_set_compare_function(openmoo2_lua_CompareFunction function);

#endif
