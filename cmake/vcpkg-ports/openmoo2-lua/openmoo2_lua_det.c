// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Deterministic helpers of the Lua build (see openmoo2_lua_user.h), adapted from OpenA4. Compiled as C++ like Lua.
#define LUA_CORE

#include <math.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lua.h"
#include "ldebug.h"
#include "ldo.h"
#include "lgc.h"
#include "lstate.h"
#include "lstring.h"
#include "ltm.h"
#include "openmoo2_lua.h"

double openmoo2_lua_numpow(lua_State *L, double a, double b) {
  double r = 1.0;
  double x = a;
  unsigned long long n;
  int negative;
  if (b == 2.0) return a * a;
  /* NaN fails both comparisons; 2^63 is the first value that no longer fits the loop counter. */
  if (!(fabs(b) < 9223372036854775808.0) || b != floor(b))
    luaG_runerror(L, "exponent must be an integer in the scripts (got %f); use math.sqrt for roots", b);
  negative = b < 0.0;
  n = (unsigned long long)(negative ? -b : b);
  openmoo2_lua_work(4); /* up to 126 multiplications */
  while (n != 0) {
    if (n & 1u) r *= x;
    n >>= 1;
    if (n != 0) x *= x;
  }
  return negative ? 1.0 / r : r;
}

double openmoo2_lua_str2number(const char *s, char **end) {
  /* strtod skips what the language of the system calls a space, so it gets the text behind the spaces. */
  const char *start = s;
  char *stop;
  double value;
  while (openmoo2_lua_class((unsigned char)*start, 's')) start++;
  if (openmoo2_lua_class((unsigned char)*start, 'd') || *start == '+' || *start == '-' || *start == '.') {
    value = strtod(start, &stop);
  } else { /* no number at all */
    value = 0.0;
    stop = (char *)start;
  }
  if (end != NULL) *end = (stop == start) ? (char *)s : stop; /* nothing read: as strtod says it */
  return value;
}

int openmoo2_lua_nonfinite2str(char *buff, size_t size, double n) {
  /* NaN and infinities print differently on MSVC ("-nan(ind)") and glibc ("-nan"). */
  if (n != n) return snprintf(buff, size, "nan"); /* also no sign: 0/0 is -nan on x86 but +nan on ARM */
  if (n == HUGE_VAL) return snprintf(buff, size, "inf");
  if (n == -HUGE_VAL) return snprintf(buff, size, "-inf");
  return 0;
}

lua_State *openmoo2_lua_newstate(lua_Alloc allocate, void *userdata) {
  return lua_newstate(allocate, userdata, 0x4D4F4F32u);
}

void openmoo2_lua_disable_weak_tables(lua_State *L) {
  /* The GC finds '__mode' by pointer comparison with this interned short string. Replacing it with a long string
     object that no table key can ever be pointer-equal to makes every '__mode' field invisible to the GC, also one
     a script adds after setmetatable(). Weak tables would make results depend on when the GC runs. */
  TString *ts = luaS_createlngstrobj(L, 6);
  memcpy(getlngstr(ts), "__mode", 6);
  luaC_fix(L, obj2gco(ts));
  G(L)->tmname[TM_MODE] = ts;
}

void openmoo2_lua_end(lua_State *L) {
  G(L)->ending = 1;
  G(L)->gcstp |= GCSTPUSR; /* no steps of the collector either */
}

void openmoo2_lua_leave(lua_State *L) {
  luaD_throw(L, LUA_ERRMEM);
}

size_t openmoo2_lua_full_collections(lua_State *L) {
  return G(L)->fullgcs;
}

static openmoo2_lua_StepFunction step_function = NULL;

void openmoo2_lua_set_step_function(openmoo2_lua_StepFunction function) {
  step_function = function;
}

void openmoo2_lua_match_steps(lua_State *L, size_t steps) {
  if (step_function != NULL) step_function(L, steps);
}

static openmoo2_lua_CompareFunction compare_function = NULL;

void openmoo2_lua_set_compare_function(openmoo2_lua_CompareFunction function) {
  compare_function = function;
}

void openmoo2_lua_compare_bytes(size_t bytes) {
  if (compare_function != NULL) compare_function(bytes);
}

// Class of a character by ASCII alone; `kind` is the letter of Lua's pattern class ("%a", "%d", ...).
int openmoo2_lua_class(int c, char kind) {
  const int lower = c >= 'a' && c <= 'z';
  const int upper = c >= 'A' && c <= 'Z';
  const int digit = c >= '0' && c <= '9';
  const int graph = c > 32 && c < 127;
  switch (kind) {
    case 'a': return lower || upper;
    case 'c': return (c >= 0 && c < 32) || c == 127;
    case 'd': return digit;
    case 'g': return graph;
    case 'l': return lower;
    case 'p': return graph && !(lower || upper || digit);
    case 's': return c == ' ' || (c >= 9 && c <= 13);
    case 'u': return upper;
    case 'w': return lower || upper || digit;
    case 'x': return digit || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    default: return 0;
  }
}
