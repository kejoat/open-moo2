// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Known faults of Lua 5.5.1 that concern memory (www.lua.org/bugs.html, numbers 5, 10 and 12): a script in the closed
// room cannot reach them. The judgement about all of them stands in docs/design/scripting.md, section 10.
#include <lauxlib.h>
#include <lua.h>
#include <openmoo2_lua.h>

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>

#include "openmoo2/scripting/lua_engine.hpp"
#include "openmoo2/scripting/script_host.hpp"

using namespace openmoo2::scripting;

namespace {

// A function with "..." and nearly as many variables as Lua allows, so that it needs a large piece of the stack.
std::string large_function(const std::string& result) {
    std::string names = "a1";
    for (int i = 2; i <= 190; ++i) {
        names += ",a" + std::to_string(i);
    }
    return "function(...) local " + names + " return " + result + " end";
}

void* allocate(void* /*user*/, void* block, std::size_t /*old_size*/, std::size_t new_size) {
    if (new_size == 0) {
        std::free(block);  // NOLINT(*-no-malloc,*-owning-memory): Lua's allocator works like realloc
        return nullptr;
    }
    return std::realloc(block, new_size);  // NOLINT(*-no-malloc,*-owning-memory)
}

struct CloseState {
    void operator()(lua_State* lua) const noexcept { lua_close(lua); }
};

// What the message handler below saw of the function that did not get its stack.
struct Seen {
    int inside = 0;  // the function was entered already
    int values = 0;  // and claimed to have values for "..."
};

int look_at_caller(lua_State* lua) {
    Seen& seen = *static_cast<Seen*>(lua_touserdata(lua, lua_upvalueindex(1)));
    lua_Debug place{};
    if (lua_getstack(lua, 1, &place) != 0) {
        ++seen.inside;
        if (lua_getlocal(lua, &place, -1) != nullptr) {
            ++seen.values;
            lua_pop(lua, 1);
        }
    }
    return 1;
}

}  // namespace

// Number 10, in Lua itself: the port repairs it (ltm-varargs-overflow.patch), although the room has no way to ask.
TEST_CASE("script room known faults: a function that got no stack has no arguments", "[scripting][room][review]") {
    const std::unique_ptr<lua_State, CloseState> state(openmoo2_lua_newstate(allocate, nullptr));
    lua_State* const lua = state.get();
    REQUIRE(lua != nullptr);
    Seen seen;
    int overflows = 0;
    // The larger the number, the less is left; at one of them the call still fits and the arguments do not.
    for (int count = 19'700; count < 19'900; ++count) {
        lua_settop(lua, 0);
        lua_pushlightuserdata(lua, &seen);
        lua_pushcclosure(lua, look_at_caller, 1);
        REQUIRE(luaL_loadstring(lua, ("return " + large_function("1")).c_str()) == LUA_OK);
        lua_call(lua, 0, 1);
        if (lua_checkstack(lua, count) == 0) {
            break;
        }
        for (int i = 1; i <= count; ++i) {
            lua_pushinteger(lua, i);
        }
        overflows += lua_pcall(lua, count, 0, 1) != LUA_OK ? 1 : 0;
    }
    CHECK(overflows > 0);
    CHECK(seen.inside > 0);
    CHECK(seen.values == 0);
}

// Number 10, in the room: the same call by a script is an ordinary error, and other calls get exactly their values.
TEST_CASE("script room known faults: too many arguments are an ordinary error", "[scripting][room][review]") {
    Limits limits;
    limits.instructions = 200'000'000;  // the limit is not what is looked at here
    const EngineResult result = make_lua_engine()->load("local large = " + large_function("(...)") + R"lua(
        assert(debug == nil)
        local values = table.create(20000)
        for i = 1, 19990 do values[i] = i end
        local fits, over = 0, 0
        for count = 19650, 19850 do
            local ok, first = pcall(function() return large(table.unpack(values, 1, count)) end)
            if ok then
                assert(first == 1)
                fits = fits + 1
            else
                assert(xpcall(large, function(why) return why end, 7))
                over = over + 1
            end
        end
        assert(fits > 0 and over > 0, fits .. ' ' .. over)
    )lua",
                                                        limits);
    INFO(result.message);
    CHECK(result.fault == Fault::none);
}

// Number 5 needs a table that lets go of its entries. The room has none, also when it runs short of memory while such a
// table grows: everything is still there, or the script ends.
TEST_CASE("script room known faults: no table lets go of its entries", "[scripting][room][review]") {
    const auto engine = make_lua_engine();
    int fine = 0;
    int out_of_memory = 0;
    for (const char* mode : {"k", "v", "kv"}) {
        for (std::size_t memory = 200'000; memory < 900'000; memory += 35'000) {
            Limits limits;
            limits.memory = memory;
            const EngineResult result = engine->load(std::string("local mode = '") + mode + R"lua('
                assert(not pcall(setmetatable, {}, {__mode = mode}))
                local meta = {}
                local list = setmetatable({}, meta)
                meta.__mode = mode
                for i = 1, 1500 do
                    list['k' .. i] = {i}
                    local rest = ('x'):rep(300) .. i
                end
                for i = 1, 1500 do assert(list['k' .. i][1] == i) end
            )lua",
                                                     limits);
            INFO(mode << ", " << memory << " bytes: " << result.message);
            CHECK((result.fault == Fault::none || result.fault == Fault::memory));
            fine += result.fault == Fault::none ? 1 : 0;
            out_of_memory += result.fault == Fault::memory ? 1 : 0;
        }
    }
    CHECK(fine > 0);
    CHECK(out_of_memory > 0);
}

// Number 12 needs a file and a function that runs when something is thrown away. The room has neither.
TEST_CASE("script room known faults: no files, and nothing runs when garbage goes", "[scripting][room][review]") {
    const EngineResult result = make_lua_engine()->load(R"lua(
        assert(io == nil and os == nil and package == nil and dofile == nil and loadfile == nil and load == nil)
        local ran = 0
        local meta = {__gc = function() ran = ran + 1 end}
        assert(not pcall(setmetatable, {}, meta))
        local later = {}
        for i = 1, 20000 do setmetatable({}, later) end
        later.__gc = meta.__gc
        for i = 1, 20000 do setmetatable({}, {}) end
        assert(ran == 0)
    )lua",
                                                        Limits{});
    INFO(result.message);
    CHECK(result.fault == Fault::none);
}
