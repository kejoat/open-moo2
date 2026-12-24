// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The library of the closed room (adapted from OpenA4): a list of what is allowed, everything else is taken away.
// Functions whose work Lua's count does not see are wrapped and charge it first. Not here at all: io, os, debug,
// package, load, require, coroutine, string.dump/pack, and every mathematical function that may round differently.
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "room.hpp"

namespace openmoo2::scripting {

namespace {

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

// Number of whole numbers in [first, last], 0 if there are none, without overflow.
std::uint64_t span_length(lua_Integer first, lua_Integer last) {
    return last < first ? 0 : static_cast<std::uint64_t>(last) - static_cast<std::uint64_t>(first) + 1;
}

// Length as the table functions see it; __len of the script may run and is counted itself.
std::uint64_t table_length(lua_State* lua, int index) {
    const lua_Integer length = luaL_len(lua, index);
    return length > 0 ? static_cast<std::uint64_t>(length) : 0;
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
            line.append(text, std::min(length, kMaxPrintBytes + 1));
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

int room_utf8_offset(lua_State* lua) {
    std::size_t length = 0;
    luaL_checklstring(lua, 1, &length);
    const lua_Integer n = luaL_checkinteger(lua, 2);
    const lua_Integer fallback = n >= 0 ? 1 : static_cast<lua_Integer>(length) + 1;
    const std::uint64_t start = string_position(luaL_optinteger(lua, 3, fallback), length + 1);
    charge(lua, (n > 0 ? byte_span(start, length) : byte_span(1, start)) / 4);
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

// string.format: no addresses (%p, and %s of a table), no NaN or infinity, which every C library writes differently.
int room_string_format(lua_State* lua) {
    std::size_t length = 0;
    const char* raw = luaL_checklstring(lua, 1, &length);
    const std::string_view format(raw, length);
    std::uint64_t bytes = length;
    int argument = 1;
    for (std::size_t i = 0; i < format.size(); ++i) {
        if (format[i] != '%') {
            continue;
        }
        ++i;
        if (i < format.size() && format[i] == '%') {
            continue;
        }
        while (i < format.size() && std::string_view("-+ #0123456789.").find(format[i]) != std::string_view::npos) {
            ++i;
        }
        if (i >= format.size()) {
            break;  // Lua reports the broken format
        }
        ++argument;
        if (format[i] == 'p') {
            return luaL_error(lua, "string.format: '%%p' is not allowed");
        }
        if (std::string_view("aAeEfFgG").find(format[i]) != std::string_view::npos &&
            lua_type(lua, argument) == LUA_TNUMBER && !std::isfinite(lua_tonumber(lua, argument))) {
            return luaL_error(lua, "string.format: argument %d is NaN or infinite", argument);
        }
        if (format[i] == 's' && has_address(lua_type(lua, argument))) {
            push_text(lua, argument);
            lua_replace(lua, argument);
        }
        if (lua_type(lua, argument) == LUA_TSTRING) {
            bytes += lua_rawlen(lua, argument);  // read as a whole, even when only a part is written
        }
    }
    Room::of(lua).charge_bytes(lua, bytes);
    return call_original(lua);
}

// --- table ---

int room_table_concat(lua_State* lua) {
    luaL_checktype(lua, 1, LUA_TTABLE);
    const lua_Integer first = luaL_optinteger(lua, 3, 1);
    const lua_Integer last = lua_isnoneornil(lua, 4) ? luaL_len(lua, 1) : luaL_checkinteger(lua, 4);
    charge(lua, span_length(first, last));
    return call_original(lua);
}

int room_table_unpack(lua_State* lua) {
    const lua_Integer first = luaL_optinteger(lua, 2, 1);
    const lua_Integer last = lua_isnoneornil(lua, 3) ? luaL_len(lua, 1) : luaL_checkinteger(lua, 3);
    charge(lua, span_length(first, last));
    return call_original(lua);
}

int room_table_move(lua_State* lua) {
    charge(lua, span_length(luaL_checkinteger(lua, 2), luaL_checkinteger(lua, 3)));
    return call_original(lua);
}

int room_table_create(lua_State* lua) {
    const auto slots = [](lua_Integer size) { return size > 0 ? static_cast<std::uint64_t>(size) : 0; };
    charge(lua, slots(luaL_checkinteger(lua, 1)) + slots(luaL_optinteger(lua, 2, 0)));
    return call_original(lua);
}

// insert and remove move the elements behind the place.
int room_table_shift(lua_State* lua) {
    luaL_checktype(lua, 1, LUA_TTABLE);
    charge(lua, table_length(lua, 1));
    return call_original(lua);
}

int room_table_sort(lua_State* lua) {
    luaL_checktype(lua, 1, LUA_TTABLE);
    const std::uint64_t length = table_length(lua, 1);
    const auto depth = static_cast<std::uint64_t>(std::bit_width(length));  // about log2(n) comparisons per element
    const std::uint64_t most = std::numeric_limits<std::uint64_t>::max();
    charge(lua, length > most / 64 ? most : length * depth);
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
    wrap(lua, "concat", guarded<room_table_concat>);
    wrap(lua, "unpack", guarded<room_table_unpack>);
    wrap(lua, "move", guarded<room_table_move>);
    wrap(lua, "create", guarded<room_table_create>);
    wrap(lua, "insert", guarded<room_table_shift>);
    wrap(lua, "remove", guarded<room_table_shift>);
    wrap(lua, "sort", guarded<room_table_sort>);
    lua_pop(lua, 1);

    // Exact on every platform (IEEE 754 fixes the square root); no random numbers, no sin, exp, log.
    lua_getfield(lua, -1, LUA_MATHLIBNAME);
    keep_only(lua, {"abs", "ceil", "floor", "fmod", "huge", "max", "maxinteger", "min", "mininteger", "pi", "sqrt",
                    "tointeger", "type", "ult"});
    lua_pop(lua, 2);
}

}  // namespace openmoo2::scripting
