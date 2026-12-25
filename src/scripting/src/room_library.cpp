// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The library of the closed room (adapted from OpenA4): a list of what is allowed, everything else is taken away.
// Functions whose work Lua's count does not see are wrapped and charge it first. Not here at all: io, os, debug,
// package, load, require, coroutine, string.dump/pack, and every mathematical function that may round differently.
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include "room.hpp"

namespace openmoo2::scripting {

namespace {

constexpr std::uint64_t kFmodCost = 16;  // as for '%' in the port patch lvm-float-rest

// Calls the wrapped function (upvalue 1) with all arguments and returns all its results.
int call_original(lua_State* lua) {
    const int count = lua_gettop(lua);
    lua_pushvalue(lua, lua_upvalueindex(1));
    lua_insert(lua, 1);
    lua_call(lua, count, LUA_MULTRET);
    return lua_gettop(lua);
}

void charge(lua_State* lua, std::uint64_t amount) {
    Room::of(lua).charge(lua, amount);
}

// --- base ---

// Kinds that have an address and no other name.
bool has_address(int type) {
    return type == LUA_TTABLE || type == LUA_TFUNCTION || type == LUA_TUSERDATA || type == LUA_TLIGHTUSERDATA ||
           type == LUA_TTHREAD;
}

// Pushes the value as text. Lua would write the address of tables and functions, which differs from run to run.
void push_text(lua_State* lua, int index) {
    const int type = lua_type(lua, index);
    if (has_address(type) && luaL_getmetafield(lua, index, "__tostring") == LUA_TNIL) {
        lua_pushstring(lua, lua_typename(lua, type));
        return;
    }
    if (has_address(type)) {
        lua_pop(lua, 1);  // the __tostring just found; luaL_tolstring calls it
    }
    luaL_tolstring(lua, index, nullptr);
}

int room_tostring(lua_State* lua) {
    luaL_checkany(lua, 1);
    push_text(lua, 1);
    return 1;
}

// Reading a number from a long text is one call.
int room_tonumber(lua_State* lua) {
    if (lua_type(lua, 1) == LUA_TSTRING) {
        charge(lua, lua_rawlen(lua, 1) / 4);
    }
    return call_original(lua);
}

int room_getmetatable(lua_State* lua) {
    luaL_checkany(lua, 1);
    // Only tables: the metatable of the texts belongs to the room.
    if (lua_type(lua, 1) != LUA_TTABLE) {
        lua_pushnil(lua);
        return 1;
    }
    return call_original(lua);
}

int room_setmetatable(lua_State* lua) {
    if (lua_type(lua, 2) == LUA_TTABLE) {
        // Finalizers and weak tables would run when garbage is collected: not the same on every PC.
        for (const char* field : {"__gc", "__mode"}) {
            lua_pushstring(lua, field);
            const bool present = lua_rawget(lua, 2) != LUA_TNIL;
            lua_pop(lua, 1);
            if (present) {
                return luaL_error(lua, "setmetatable: '%s' is not allowed", field);
            }
        }
    }
    return call_original(lua);
}

int room_rawset(lua_State* lua) {
    luaL_checktype(lua, 1, LUA_TTABLE);
    if (has_address(lua_type(lua, 2))) {
        return luaL_error(lua, "a %s cannot be a key of a table", luaL_typename(lua, 2));
    }
    // The tables of the game are locked through __metatable, which rawset would go around.
    if (luaL_getmetafield(lua, 1, "__metatable") != LUA_TNIL) {
        return luaL_error(lua, "rawset: the table is read-only");
    }
    return call_original(lua);
}

int room_print(lua_State* lua) {
    const int count = lua_gettop(lua);
    std::string line;
    for (int i = 1; i <= count; ++i) {
        push_text(lua, i);
        std::size_t length = 0;
        const char* text = lua_tolstring(lua, -1, &length);
        Room::of(lua).charge_bytes(lua, length);
        if (line.size() <= kMaxPrintBytes) {  // the rest would be cut anyway
            line += i > 1 ? "\t" : "";
            line.append(text, std::min(length, kMaxPrintBytes + 4));  // the last character stays whole
        }
        lua_pop(lua, 1);
    }
    charge(lua, 100);
    Room::of(lua).print(line);
    return 0;
}

// The handler of xpcall. When the script is being ended it is skipped: it would only be ended again and again.
int room_message_handler(lua_State* lua) {
    if (Room::of(lua).aborting()) {
        lua_settop(lua, 1);
        return 1;
    }
    return call_original(lua);
}

int room_xpcall(lua_State* lua) {
    luaL_checkany(lua, 2);
    lua_pushvalue(lua, 2);
    lua_pushcclosure(lua, room_message_handler, 1);
    lua_replace(lua, 2);
    return call_original(lua);
}

// --- string and utf8 ---

int room_string_rep(lua_State* lua) {
    std::size_t length = 0;
    std::size_t separator = 0;
    luaL_checklstring(lua, 1, &length);
    const lua_Integer count = luaL_checkinteger(lua, 2);
    luaL_optlstring(lua, 3, "", &separator);
    if (count <= 0 || length + separator == 0) {
        // Lua itself would go round `count` times even for empty pieces.
        lua_pushliteral(lua, "");
        return 1;
    }
    // Larger results are refused by the allocator before anything is copied.
    const auto pieces = static_cast<std::uint64_t>(count);
    if (length + separator <= Room::of(lua).limits().memory / pieces) {
        charge(lua, pieces + pieces * (length + separator) / kBytesPerInstruction);
    }
    return call_original(lua);
}

// find, match, gmatch, gsub: the lengths first; every step of the matcher is charged by itself (room.cpp).
int room_string_scan(lua_State* lua) {
    std::size_t subject = 0;
    std::size_t pattern = 0;
    luaL_checklstring(lua, 1, &subject);
    luaL_checklstring(lua, 2, &pattern);
    charge(lua, (subject + pattern) / 4);
    return call_original(lua);
}

// A position as the library reads it: negative counts from the end, then within 0..length.
std::uint64_t string_position(lua_Integer position, std::size_t length) {
    if (position >= 0) {
        return std::min(static_cast<std::uint64_t>(position), static_cast<std::uint64_t>(length));
    }
    const std::uint64_t back = 0U - static_cast<std::uint64_t>(position);
    return back > length ? 0 : length - back + 1;
}

std::uint64_t byte_span(std::uint64_t first, std::uint64_t last) {
    first = std::max<std::uint64_t>(first, 1);
    return last < first ? 0 : last - first + 1;
}

int room_utf8_len(lua_State* lua) {
    std::size_t length = 0;
    luaL_checklstring(lua, 1, &length);
    const std::uint64_t first = string_position(luaL_optinteger(lua, 2, 1), length);
    const std::uint64_t last = string_position(luaL_optinteger(lua, 3, -1), length);
    charge(lua, byte_span(first, last) / 4);
    return call_original(lua);
}

// string.byte and utf8.codepoint give one value per byte or character.
int room_string_values(lua_State* lua) {
    std::size_t length = 0;
    luaL_checklstring(lua, 1, &length);
    const lua_Integer raw_first = luaL_optinteger(lua, 2, 1);
    const std::uint64_t first = string_position(raw_first, length);
    const std::uint64_t last = string_position(luaL_optinteger(lua, 3, raw_first), length);
    charge(lua, byte_span(first, last));
    return call_original(lua);
}

// Goes over the characters to the one that is asked for and then over the rest of that character: all continuation
// bytes after it, whichever way it went.
int room_utf8_offset(lua_State* lua) {
    std::size_t length = 0;
    luaL_checklstring(lua, 1, &length);
    const lua_Integer n = luaL_checkinteger(lua, 2);
    const lua_Integer fallback = n >= 0 ? 1 : static_cast<lua_Integer>(length) + 1;
    const std::uint64_t start = string_position(luaL_optinteger(lua, 3, fallback), length + 1);
    const std::uint64_t forwards = byte_span(start, length);
    const std::uint64_t backwards = byte_span(1, start);
    charge(lua, (n > 0 ? forwards : n < 0 ? 2 * backwards : backwards + forwards) / 4);
    return call_original(lua);
}

// One step of utf8.codes skips the continuation bytes, which can be the whole text when a script calls it by hand.
int room_utf8_codes_step(lua_State* lua) {
    std::size_t length = 0;
    const char* text = luaL_checklstring(lua, 1, &length);
    const auto at = static_cast<std::uint64_t>(lua_tointeger(lua, 2));
    std::uint64_t end = at;
    while (end < length && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U) {
        ++end;
    }
    charge(lua, (end - std::min(at, end)) / 4);
    return call_original(lua);
}

int room_utf8_codes(lua_State* lua) {
    const int results = call_original(lua);
    if (results >= 1 && lua_iscfunction(lua, 1) != 0) {
        lua_pushvalue(lua, 1);
        lua_pushcclosure(lua, guarded<room_utf8_codes_step>, 1);
        lua_replace(lua, 1);
    }
    return results;
}

// What writing one value costs, in instructions: fractions can have 400 digits, anything else at most 100 signs.
constexpr std::uint64_t kFormatFloatCost = 100;
constexpr std::uint64_t kFormatOtherCost = 8;

// string.format: no addresses (%p, and %s of a table), no NaN or infinity, which every C library writes differently, no
// '#' for %g (%e and %f have a fixed number of digits).
int room_string_format(lua_State* lua) {
    std::size_t length = 0;
    const char* raw = luaL_checklstring(lua, 1, &length);
    const std::string_view format(raw, length);
    std::uint64_t cost = length / 4;
    const int last = lua_gettop(lua);
    int argument = 1;
    for (std::size_t i = 0; i < format.size(); ++i) {
        if (format[i] != '%') {
            continue;
        }
        ++i;
        if (i < format.size() && format[i] == '%') {
            continue;
        }
        bool hash = false;
        while (i < format.size() && std::string_view("-+ #0123456789.").find(format[i]) != std::string_view::npos) {
            hash = hash || format[i] == '#';
            ++i;
        }
        if (i >= format.size()) {
            break;  // Lua reports the broken format
        }
        if (++argument > last) {
            break;  // Lua reports the missing argument
        }
        if (format[i] == 'p') {
            return luaL_error(lua, "string.format: '%%p' is not allowed");
        }
        if (hash && (format[i] == 'g' || format[i] == 'G')) {
            return luaL_error(lua, "string.format: '#' is not allowed for '%%%c'", format[i]);
        }
        // Also a text can be infinite: '1e999'.
        const bool fraction = std::string_view("aAeEfFgG").find(format[i]) != std::string_view::npos;
        if (fraction && lua_isnumber(lua, argument) != 0 && !std::isfinite(lua_tonumber(lua, argument))) {
            return luaL_error(lua, "string.format: argument %d is NaN or infinite", argument);
        }
        cost += fraction || format[i] == 'q' ? kFormatFloatCost : kFormatOtherCost;
        if (format[i] == 's' && has_address(lua_type(lua, argument))) {
            push_text(lua, argument);
            lua_replace(lua, argument);
        }
        if (lua_type(lua, argument) == LUA_TSTRING) {
            // Read as a whole, even when only a part is written; %q writes some bytes with several signs each.
            const std::uint64_t size = lua_rawlen(lua, argument);
            cost += format[i] == 'q' ? size : size / kBytesPerInstruction;
        }
    }
    charge(lua, cost);
    return call_original(lua);
}

// --- table ---

// The other functions for tables charge every element by themselves (port patches). Asking for the length here first
// would be wrong: __len of the script may give another answer the second time (#657).
// Checks its arguments in a fixed order.
int room_table_create(lua_State* lua) {
    const auto slots = [](lua_Integer size) { return size > 0 ? static_cast<std::uint64_t>(size) : 0; };
    const std::uint64_t in_order = slots(luaL_checkinteger(lua, 1));
    const std::uint64_t others = slots(luaL_optinteger(lua, 2, 0));
    charge(lua, in_order + others);
    return call_original(lua);
}

// --- math ---

// The rest of two fractions takes one step for every bit between them in some C libraries.
// Checks its arguments in a fixed order.
int room_math_fmod(lua_State* lua) {
    charge(lua, kFmodCost);
    luaL_checknumber(lua, 1);
    luaL_checknumber(lua, 2);
    return call_original(lua);
}

// --- setup ---

// Takes everything out of the table on top of the stack that is not in the list.
void keep_only(lua_State* lua, std::initializer_list<std::string_view> allowed) {
    const int table = lua_gettop(lua);
    std::vector<std::string> remove;
    lua_pushnil(lua);
    while (lua_next(lua, table) != 0) {
        lua_pop(lua, 1);
        std::size_t length = 0;
        // Only text keys exist in Lua's own library; lua_tolstring would change a number in place.
        const char* key = lua_type(lua, -1) == LUA_TSTRING ? lua_tolstring(lua, -1, &length) : "";
        const std::string_view name(key, length);
        if (std::ranges::find(allowed, name) == allowed.end()) {
            remove.emplace_back(name);
        }
    }
    for (const std::string& name : remove) {
        lua_pushnil(lua);
        lua_setfield(lua, table, name.c_str());
    }
}

// Replaces a function of the table on top of the stack by a wrapper that has the original as upvalue 1.
void wrap(lua_State* lua, const char* name, lua_CFunction wrapper) {
    const int table = lua_gettop(lua);
    lua_getfield(lua, table, name);
    lua_pushcclosure(lua, wrapper, 1);
    lua_setfield(lua, table, name);
}

void open(lua_State* lua, const char* name, lua_CFunction opener) {
    luaL_requiref(lua, name, opener, 1);
    lua_pop(lua, 1);
}

// Lua looks through its list of libraries for the name of a function in an error message. The list gets copies of the
// tables: a script can neither fill nor empty them (#658).
void copy_loaded_libraries(lua_State* lua) {
    lua_newtable(lua);
    const int copies = lua_gettop(lua);
    luaL_getsubtable(lua, LUA_REGISTRYINDEX, LUA_LOADED_TABLE);
    for (const char* name : {LUA_GNAME, LUA_STRLIBNAME, LUA_TABLIBNAME, LUA_UTF8LIBNAME, LUA_MATHLIBNAME}) {
        lua_newtable(lua);
        lua_getfield(lua, copies + 1, name);
        lua_pushnil(lua);
        while (lua_next(lua, -2) != 0) {
            lua_pushvalue(lua, -2);
            lua_insert(lua, -2);
            lua_rawset(lua, -5);  // copy, table, key, key, value
        }
        lua_pop(lua, 1);
        lua_setfield(lua, copies, name);
    }
    lua_pushvalue(lua, copies);
    lua_setfield(lua, LUA_REGISTRYINDEX, LUA_LOADED_TABLE);
    lua_settop(lua, copies - 1);
}

}  // namespace

void open_room_library(lua_State* lua) {
    open(lua, LUA_GNAME, luaopen_base);
    open(lua, LUA_STRLIBNAME, luaopen_string);
    open(lua, LUA_TABLIBNAME, luaopen_table);
    open(lua, LUA_UTF8LIBNAME, luaopen_utf8);
    open(lua, LUA_MATHLIBNAME, luaopen_math);

    lua_pushglobaltable(lua);
    keep_only(lua, {"assert",       "error",    "ipairs",   "next",     "pairs",  "pcall",  "xpcall", "select",
                    "type",         "tostring", "tonumber", "rawequal", "rawget", "rawset", "rawlen", "getmetatable",
                    "setmetatable", "print",    "_G",       "_VERSION", "string", "table",  "utf8",   "math"});
    wrap(lua, "tonumber", guarded<room_tonumber>);
    wrap(lua, "getmetatable", guarded<room_getmetatable>);
    wrap(lua, "setmetatable", guarded<room_setmetatable>);
    wrap(lua, "rawset", guarded<room_rawset>);
    wrap(lua, "xpcall", room_xpcall);
    lua_pushcfunction(lua, guarded<room_tostring>);
    lua_setfield(lua, -2, "tostring");
    lua_pushcfunction(lua, guarded<room_print>);
    lua_setfield(lua, -2, "print");

    lua_getfield(lua, -1, LUA_STRLIBNAME);
    keep_only(lua, {"byte", "char", "find", "format", "gmatch", "gsub", "len", "lower", "match", "rep", "reverse",
                    "sub", "upper"});
    wrap(lua, "rep", guarded<room_string_rep>);
    for (const char* scan : {"find", "match", "gmatch", "gsub"}) {
        wrap(lua, scan, guarded<room_string_scan>);
    }
    wrap(lua, "byte", guarded<room_string_values>);
    wrap(lua, "format", guarded<room_string_format>);
    lua_pop(lua, 1);

    lua_getfield(lua, -1, LUA_UTF8LIBNAME);
    keep_only(lua, {"char", "charpattern", "codes", "codepoint", "len", "offset"});
    wrap(lua, "len", guarded<room_utf8_len>);
    wrap(lua, "codepoint", guarded<room_string_values>);
    wrap(lua, "offset", guarded<room_utf8_offset>);
    wrap(lua, "codes", guarded<room_utf8_codes>);
    lua_pop(lua, 1);

    lua_getfield(lua, -1, LUA_TABLIBNAME);
    keep_only(lua, {"concat", "create", "insert", "move", "pack", "remove", "sort", "unpack"});
    wrap(lua, "create", guarded<room_table_create>);
    lua_pop(lua, 1);

    // Exact on every platform (IEEE 754 fixes the square root); no random numbers, no sin, exp, log.
    lua_getfield(lua, -1, LUA_MATHLIBNAME);
    keep_only(lua, {"abs", "ceil", "floor", "fmod", "huge", "max", "maxinteger", "min", "mininteger", "pi", "sqrt",
                    "tointeger", "type", "ult"});
    wrap(lua, "fmod", guarded<room_math_fmod>);
    lua_pop(lua, 2);
    copy_loaded_libraries(lua);
}

}  // namespace openmoo2::scripting
