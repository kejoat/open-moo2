// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Overrides for Lua 5.5, included by lua.h through LUA_USER_H while the library itself is compiled (adapted from
// OpenA4). Every line removes a difference between runs, platforms or languages of the system.
#ifndef OPENMOO2_LUA_USER_H
#define OPENMOO2_LUA_USER_H

// Before the macros below, so that they never touch the declarations of the C library.
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

// table.sort: no random pivot for large arrays, else equal elements end up in another order from run to run.
#define l_randomizePivot(L) 0u

// Powers: C's pow() may round differently. Whole exponents by square-and-multiply, any other exponent is an error.
double openmoo2_lua_numpow(lua_State* L, double a, double b);
#define luai_numpow(L, a, b) openmoo2_lua_numpow(L, a, b)

// NaN and infinities as text (lobject-float-text.patch). Returns 0 for a finite value, which Lua converts itself.
int openmoo2_lua_nonfinite2str(char* buff, size_t size, double n);

// Hex floats: without this macro Lua uses its own exact formatter instead of sprintf.
#undef lua_number2strx

// Numbers are read by the same function on every system, and only ASCII spaces may stand in front of them.
double openmoo2_lua_str2number(const char* s, char** end);
#undef lua_str2number
#define lua_str2number(s, p) openmoo2_lua_str2number((s), (p))
#undef lua_strx2number
#define lua_strx2number(s, p) openmoo2_lua_str2number((s), (p))

// Longest text that is read as a number (lobject-number-text.patch). The longest that Lua itself writes has 411
// letters.
#define OPENMOO2_MAX_NUMBER_TEXT 500

// Work reported by the patches, see openmoo2_lua.h: the first may raise an error, the others never do.
void openmoo2_lua_match_steps(lua_State* L, size_t steps);
void openmoo2_lua_compare_bytes(size_t bytes);
// The same in instructions.
#define openmoo2_lua_work(steps) openmoo2_lua_compare_bytes((size_t)(steps) * 16)

// Order of strings and classes of characters: bytes and ASCII, whatever language the system or a library has set
// (setlocale by a dialog library would otherwise change '<', "%a" and upper()).
#undef strcoll
#define strcoll(a, b) strcmp((a), (b))
int openmoo2_lua_class(int c, char kind);
#undef isalpha
#define isalpha(c) openmoo2_lua_class((c), 'a')
#undef iscntrl
#define iscntrl(c) openmoo2_lua_class((c), 'c')
#undef isdigit
#define isdigit(c) openmoo2_lua_class((c), 'd')
#undef isgraph
#define isgraph(c) openmoo2_lua_class((c), 'g')
#undef islower
#define islower(c) openmoo2_lua_class((c), 'l')
#undef ispunct
#define ispunct(c) openmoo2_lua_class((c), 'p')
#undef isspace
#define isspace(c) openmoo2_lua_class((c), 's')
#undef isupper
#define isupper(c) openmoo2_lua_class((c), 'u')
#undef isalnum
#define isalnum(c) openmoo2_lua_class((c), 'w')
#undef isxdigit
#define isxdigit(c) openmoo2_lua_class((c), 'x')
#undef toupper
#define toupper(c) (openmoo2_lua_class((c), 'l') ? (c) - 32 : (c))
#undef tolower
#define tolower(c) (openmoo2_lua_class((c), 'u') ? (c) + 32 : (c))

#endif
