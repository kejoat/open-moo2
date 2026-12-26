// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// OpenMOO2's additions to Lua 5.5, adapted from OpenA4 (installed next to lua.h; compiled as C++, so no extern "C").
#ifndef OPENMOO2_LUA_H
#define OPENMOO2_LUA_H

#include "lua.h"

// lua_newstate with a constant seed for the string hashes (Lua's own mixes time and an address in), so pairs() visits
// keys in the same order on every run and PC.
lua_State* openmoo2_lua_newstate(lua_Alloc allocate, void* userdata);

// Turns weak tables off for this state: the garbage collector ignores every '__mode' from now on. Call it once after
// openmoo2_lua_newstate, before any script runs.
void openmoo2_lua_disable_weak_tables(lua_State* L);

// The script is over, whatever it catches: from now on a request of memory that is refused starts no collection of
// garbage, no collection starts by itself, and the functions of variables marked with <close> are no longer called.
void openmoo2_lua_end(lua_State* L);

// Leaves the running code after openmoo2_lua_end, as Lua does when it has no memory: nothing is put on the stack and no
// message handler is called, so it is safe wherever Lua can ask for memory. Does not return.
void openmoo2_lua_leave(lua_State* L);

// Number of full collections of garbage so far; each looks through the whole memory of the state.
size_t openmoo2_lua_full_collections(lua_State* L);

// Work that the count hook cannot see, one step per instruction it is worth: the pattern matcher, the loops of the
// table library, next(). One function for the process; NULL = none. It may call openmoo2_lua_leave, so it also ends
// these loops.
typedef void (*openmoo2_lua_StepFunction)(lua_State* L, size_t steps);
void openmoo2_lua_set_step_function(openmoo2_lua_StepFunction function);

// The same where no error may be raised, in bytes (16 are one instruction): compared texts, copied values, steps of
// searches, errors. One function for the process; NULL = none. Called without a lua_State; it must not raise an error,
// but it may call openmoo2_lua_end.
typedef void (*openmoo2_lua_CompareFunction)(size_t bytes);
void openmoo2_lua_set_compare_function(openmoo2_lua_CompareFunction function);

#endif
