// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The attacks that the closed room did not hold when it was reviewed (#636), and others of the same kind. Each was red
// before its repair. They count instructions, not time, so that the result does not depend on the PC.
#include <openmoo2_lua.h>

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "../../../src/scripting/src/room.hpp"
#include "compile_attacks.hpp"
#include "hidden_work.hpp"
#include "openmoo2/scripting/lua_engine.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace openmoo2::scripting;
using openmoo2::scripting::test::HiddenWork;

namespace {

EngineResult load(const std::string& script, const Limits& limits = {}) {
    return make_lua_engine()->load(script, limits);
}

// Compares the price of every piece with the least it has to be.
void check_prices(std::span<const HiddenWork> list) {
    constexpr std::uint64_t kRounds = 400;
    Limits limits;
    limits.instructions = 200'000'000;  // the limit is not what is looked at here
    for (const HiddenWork& work : list) {
        const EngineResult without = load(test::with_rounds(work, 0), limits);
        const EngineResult with = load(test::with_rounds(work, kRounds), limits);
        INFO(work.name << ": " << with.message << without.message);
        REQUIRE(without.fault == Fault::none);
        REQUIRE(with.fault == Fault::none);
        // The count goes on in steps of a thousand.
        const double price = static_cast<double>(with.instructions - without.instructions + 1000) / kRounds;
        CHECK(price >= work.least);
    }
}

}  // namespace

// #657: a length is asked for once, and every element is charged when it is moved.
TEST_CASE("script room review: __len gives another answer the second time", "[scripting][room][review]") {
    // Before the repair these ended without a fault after 10,000,000 steps; with 2^50 they never ended.
    const std::string start =
        "local n = 0 local mt = {__metatable = '', __index = getmetatable, __newindex = type} "
        "local t = setmetatable({}, mt) ";
    const std::string table = start + "mt.__len = function() n = n + 1 return n == 1 and 0 or 10000000 end ";
    const std::string swapped = start + "mt.__len = function() n = n + 1 return n == 1 and 10000000 or 0 end ";
    for (const std::string& lengths : {table, swapped}) {
        for (const char* call : {"table.insert(t, 1, 'x')", "table.remove(t, 1)", "table.concat(t)"}) {
            // Whichever answer the function takes, it either has nothing to do or is stopped.
            const EngineResult result = load(lengths + call + " assert(n == 1)");
            INFO(call << ": " << result.message << ", " << result.instructions);
            CHECK((result.fault == Fault::instructions || result.instructions < 10'000));
            CHECK(result.fault != Fault::error);
        }
    }
}

TEST_CASE("script room review: long ways to a key have their price", "[scripting][room][review]") {
    check_prices(test::kHiddenInTables);
}

// #658: errors, and looking for names for their messages.
TEST_CASE("script room review: errors have their price", "[scripting][room][review]") {
    check_prices(test::kHiddenInErrors);
}

TEST_CASE("script room review: a script cannot change the names in error messages", "[scripting][room][review]") {
    const EngineResult result = load(R"lua(
        local rep = string.rep
        string.rep, _G.string = nil, nil
        _G.mine = rep
        rep())lua");
    CHECK_THAT(result.message, ContainsSubstring("bad argument #1 to 'rep'"));
    const EngineResult inside = load(R"lua(
        local rep, call = string.rep, pcall
        string.rep = nil
        _G.mine = rep
        local _, why = call(rep)
        error(why, 0))lua");
    CHECK_THAT(inside.message, ContainsSubstring("bad argument #1 to 'string.rep'"));
}

// #660
TEST_CASE("script room review: numbers, texts and values have their price", "[scripting][room][review]") {
    check_prices(test::kHiddenInValues);
}

TEST_CASE("script room review: compiling ends at the limit too", "[scripting][room][review]") {
    // Lists of jumps and of names that are read from the start again and again. Without the check at every word of the
    // script the last of them would go on for five times the limit.
    for (const auto& [name, script] : test::compile_attacks()) {
        const EngineResult result = load(script);
        INFO(name << ": " << result.instructions << ", " << result.message);
        CHECK(result.instructions < Limits{}.instructions + 100'000);
        if (name == "long list of or" || name == "long condition" || name.starts_with("jumps")) {
            CHECK(result.fault == Fault::instructions);
        }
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

// #710: the script's own words stay harmless wherever they are shown.
TEST_CASE("script room review: the words of an error are valid UTF-8", "[scripting][room][review]") {
    const EngineResult result = load("error('\\xFF\\xFE \\u{202E}abc\\u{200B}\\n\\27[31m', 0)");
    REQUIRE(result.fault == Fault::error);
    CHECK(check_script_text(result.message).empty());
    CHECK(result.message == "\\xff\\xfe \\u{202e}abc\\u{200b}\\x0a\\x1b[31m");
}

// #712: with LeakSanitizer (the Linux run) every room that is not closed is an error.
TEST_CASE("script room review: a room that cannot be made leaves nothing behind", "[scripting][room][review]") {
    int refused = 0;
    for (std::size_t memory = 500; memory < 80'000; memory += 500) {
        Limits limits;
        limits.memory = memory;
        try {
            const Room room(limits);
        } catch (const std::runtime_error&) {
            ++refused;
        }
    }
    CHECK(refused > 10);
}
