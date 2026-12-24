// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Attacks of the independent review (#636) that the closed room did NOT hold when they were written. Each is cut short,
// so that it ends by itself. [!shouldfail]: the test is expected to fail and turns red as soon as the fault is
// repaired; then take the mark away. [!mayfail]: depends on the compiler or on chance.
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/scripting/lua_engine.hpp"

using namespace openmoo2::scripting;

namespace {

// Nanoseconds of work per counted instruction. Honest scripts and the attacks that are held need 5 to 150; the limit of
// 2,000,000 instructions means 1 second for every 500 here. 5,000 are added for making the room.
double cost_of(const std::string& script, std::uint64_t instructions = Limits{}.instructions) {
    const auto engine = make_lua_engine();
    Limits limits;
    limits.instructions = instructions;
    const auto begin = std::chrono::steady_clock::now();
    const EngineResult result = engine->load(script, limits);
    const std::chrono::duration<double, std::nano> time = std::chrono::steady_clock::now() - begin;
    UNSCOPED_INFO(time.count() / 1e9 << " s, " << result.instructions << " instructions, " << result.message);
    return time.count() / static_cast<double>(result.instructions + 5000);
}

constexpr double kMostPerInstruction = 1000;

}  // namespace

// Fault 1. With 2^50 instead of 10,000,000 these never end.
TEST_CASE("script room review: __len gives another answer the second time", "[scripting][room][review][!shouldfail]") {
    const std::string table =
        "local n = 0 local t = setmetatable({}, {__len = function() n = n + 1 return n == 1 and 0 or 10000000 end}) ";
    SECTION("insert") {
        CHECK(cost_of(table + "table.insert(t, 1, 'x')") < kMostPerInstruction);
    }
    SECTION("remove") {
        CHECK(cost_of(table + "table.remove(t, 1)") < kMostPerInstruction);
    }
}

// Fault 1, third function: a C function as __index gives empty texts for ever.
TEST_CASE("script room review: table.concat with a changing __len", "[scripting][room][review][!shouldfail]") {
    CHECK(cost_of(R"lua(
        local n, mt = 0, {__metatable = ''}
        mt.__len = function() n = n + 1 return n == 1 and 0 or 3000000 end
        mt.__index = getmetatable
        table.concat(setmetatable({}, mt)))lua") < kMostPerInstruction);
}

// Fault 2. Without the 2000 the script goes on for about 50 seconds (with 131,072 entries).
TEST_CASE("script room review: search for the name of a function in an error",
          "[scripting][room][review][!shouldfail]") {
    CHECK(cost_of(R"lua(
        local g, rep, pcall = _G, string.rep, pcall
        string.rep = nil
        for i = 1, 32768 do g[i] = true end
        for i = 1, 2000 do pcall(rep) end)lua") < kMostPerInstruction);
}

// Fault 3. With all 2,000,000 instructions about 20 seconds per event.
TEST_CASE("script room review: chain of metatables times chain of keys", "[scripting][room][review][!shouldfail]") {
    CHECK(cost_of(R"lua(
        local top = {}
        for d = 1, 99 do
            local t = {}
            for k = 1, 63 do t[k * 63 + 63 * 64] = 1 end
            top = setmetatable(t, {__index = top})
        end
        local t, k = top, 63 * 1000
        while true do local a = t[k] a = t[k] a = t[k] a = t[k] a = t[k] a = t[k] a = t[k] a = t[k] end)lua",
                  300'000) < kMostPerInstruction);
}

// Fault 4: how slow they are depends on the C library.
TEST_CASE("script room review: cheap instructions with much work", "[scripting][room][review][!mayfail]") {
    SECTION("numbers joined to a text") {
        CHECK(
            cost_of("local x = 1.7976931348623157e308 local s while true do s = x..x..x..x..x..x..x..x..x..x..x..x end",
                    200'000) < kMostPerInstruction);
    }
    SECTION("utf8.offset reads forwards") {
        CHECK(cost_of(
                  "local s = '\\xC3' .. string.rep('\\x80', 65000) local o = utf8.offset while true do o(s, 0, 1) end",
                  200'000) < kMostPerInstruction);
    }
    SECTION("order of texts of zero bytes") {
        CHECK(cost_of("local a, b = string.rep('\\0', 1022), string.rep('\\0', 1023) local c "
                      "while true do c = a < b c = a < b c = a < b c = a < b c = a < b end",
                      200'000) < kMostPerInstruction);
    }
    SECTION("upper case of texts just below the size that is charged") {
        CHECK(cost_of("local s = string.rep('a', 1020) while true do s:upper() s:upper() s:upper() s:upper() end",
                      200'000) < kMostPerInstruction);
    }
}

// #708: the compiler of Lua used addresses as keys, and tables with addresses as keys were looked through.
TEST_CASE("script room review: the count of instructions is always the same", "[scripting][room][review]") {
    // Functions with nil, 0.0 and a number of other constants near the size at which the table of constants grows.
    std::string constants;
    for (int count = 1; count < 40; ++count) {
        constants += "do local function f(t) t.a = nil t.b = 0.0 ";
        for (int i = 0; i < count; ++i) {
            constants += "t.k" + std::to_string(i) + " = " + std::to_string(i) + ".5 ";
        }
        constants += "t.c = nil t.d = 0.0 end end\n";
    }
    // Functions inside each other: the compiler keeps a table for each in one common table.
    std::string nested;
    for (int i = 0; i < 60; ++i) {
        nested += "local function f" + std::to_string(i) + "() local a" + std::to_string(i) + " = nil ";
    }
    for (int i = 0; i < 60; ++i) {
        nested += "end ";
    }
    // A table asked for a key that it can never have.
    const std::string asked = R"lua(
        local t = {} for i = 1, 40 do t[i * 63] = i end
        for i = 1, 300 do local a = t[{}] a = t[function() return i end] a = t[print] a = rawget(t, {}) end)lua";
    const auto engine = make_lua_engine();
    for (const std::string& script : {constants, nested, asked}) {
        const EngineResult first = engine->load(script, Limits{});
        INFO(first.message);
        REQUIRE(first.fault == Fault::none);
        std::vector<std::unique_ptr<char[]>> holes;  // moves the addresses from run to run  NOLINT(*-avoid-c-arrays)
        std::size_t different = 0;
        for (std::size_t i = 0; i < 200; ++i) {
            holes.push_back(std::make_unique<char[]>(i * 104 + 40));  // NOLINT(*-avoid-c-arrays)
            different += engine->load(script, Limits{}).instructions != first.instructions ? 1U : 0U;
        }
        CHECK(different == 0);
    }
}

// Fault 7: the text of the box that tells the player why the script was stopped.
TEST_CASE("script room review: the text of a stop is valid UTF-8", "[scripting][room][review][!shouldfail]") {
    const auto engine = make_lua_engine();
    const EngineResult result = engine->load("error('\\xFF\\xFE', 0)", Limits{});
    REQUIRE(result.fault == Fault::error);
    CHECK(check_script_text(result.message).empty());
}
