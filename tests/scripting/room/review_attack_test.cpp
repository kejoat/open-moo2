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
#include <new>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "../../../src/scripting/src/room.hpp"
#include "../fake_campaign.hpp"
#include "compile_attacks.hpp"
#include "hidden_work.hpp"
#include "openmoo2/scripting/lua_engine.hpp"
#include "openmoo2/scripting/script_host.hpp"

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
// An author finds the line of every fault that Lua sees in the text; one that is only met while the script runs does
// not keep the rest from loading.
TEST_CASE("script room review: a fault in the text names its line", "[scripting][room][review]") {
    const auto nested = [](const char* open, const char* close) {
        std::string text = "\nlocal x = ";
        for (int i = 0; i < 150; ++i) {
            text += open;
        }
        text += "1";
        for (int i = 0; i < 150; ++i) {
            text += close;
        }
        return text;
    };
    for (const std::string& text :
         {nested("(", ")"), nested("{", "}"), nested("- ", ""), nested("function() return ", " end"),
          std::string("\nlocal x = 2^0.5"), std::string("\nlocal x = 3 + 2^-0.5"), std::string("\nlocal x = 2^1e300"),
          std::string("\nlocal x = 1 // 0")}) {
        const EngineResult result = load(text);
        INFO(text.substr(0, 40) << ": " << result.message);
        CHECK(result.fault == Fault::error);
        CHECK(result.message.starts_with("main.lua:2: "));
    }
    const EngineResult unused = load("if false then local x = 2^0.5 end local function f() return 2^-1.5 end");
    INFO(unused.message);
    CHECK(unused.fault == Fault::none);
}

// What section 5 of the design tells authors.
TEST_CASE("script room review: powers and fractions as the design says", "[scripting][room][review]") {
    const EngineResult result = load(R"lua(
        local x, n = 1.1, 1074
        assert(x^3 == x * (x * x) and 2^10 == 1024.0 and 1.1^3 == x^3 and x^-3 == 1 / x^3)
        assert(2.0^-n == 0 and 2.0^-1000 > 0)
        for _, form in ipairs({'%a', '%e', '%f', '%g'}) do
            assert(not pcall(string.format, form, 1/0) and not pcall(string.format, form, 0/0))
        end
    )lua");
    INFO(result.message);
    CHECK(result.fault == Fault::none);
}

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

// #948: next() with an equal text of a key that was removed found it only when both had the same address.
TEST_CASE("script room review: next finds a removed key always", "[scripting][room][review]") {
    const std::string script = R"lua(
        for round = 1, 12 do
            local t = {}
            for i = 1, 8 do t['key' .. i .. '_' .. round] = i end
            t['key5_' .. round] = nil
            for i = 1, 6000 do local x = {} end  -- garbage is collected in between
            assert(pcall(next, t, 'key' .. 5 .. '_' .. round))
        end
        local t, seen = {}, 0  -- a loop may empty its own table
        for i = 1, 500 do t['key' .. i] = i end
        for k in pairs(t) do t[k] = nil seen = seen + 1 for i = 1, 100 do local x = {} end end
        assert(seen == 500 and next(t) == nil))lua";
    const auto engine = make_lua_engine();
    const EngineResult first = engine->load(script, Limits{});
    INFO(first.message);
    REQUIRE(first.fault == Fault::none);
    std::vector<std::unique_ptr<char[]>> holes;  // moves the addresses  NOLINT(*-avoid-c-arrays)
    std::size_t different = 0;
    for (std::size_t i = 0; i < 40; ++i) {
        holes.push_back(std::make_unique<char[]>(i * 104 + 40));  // NOLINT(*-avoid-c-arrays)
        const EngineResult again = engine->load(script, Limits{});
        different += again.fault != first.fault || again.instructions != first.instructions ? 1U : 0U;
    }
    CHECK(different == 0);
}

// #709: with no memory left for the text of an error, two wrong values were joined to the message. The room hides the
// message in this case, so the function of Lua is asked directly.
namespace {

// An allocator that refuses one request and the second try after it.
struct Refusing {
    int requests = 0;
    int refused = 0;  // number of the request, 0 = none

    static void* allocate(void* user, void* block, std::size_t old_size, std::size_t size) {
        auto& self = *static_cast<Refusing*>(user);
        if (size == 0) {
            std::free(block);  // NOLINT(*-no-malloc,*-owning-memory): Lua's allocator works like realloc
            return nullptr;
        }
        if (block == nullptr || size > old_size) {
            ++self.requests;
            if (self.refused != 0 && (self.requests == self.refused || self.requests == self.refused + 1)) {
                return nullptr;
            }
        }
        return std::realloc(block, size);  // NOLINT(*-no-malloc,*-owning-memory)
    }
};

}  // namespace

TEST_CASE("script room review: an error without memory for its text", "[scripting][room][review]") {
    static const std::string text(3000, 'x');
    int out_of_memory = 0;
    for (int at = 1; at < 12; ++at) {
        Refusing memory;
        lua_State* lua = openmoo2_lua_newstate(Refusing::allocate, &memory);
        REQUIRE(lua != nullptr);
        lua_pushcfunction(lua, [](lua_State* state) { return luaL_error(state, "%s", text.c_str()); });
        memory.requests = 0;
        memory.refused = at;
        const int status = lua_pcall(lua, 0, 0, 0);
        memory.refused = 0;
        const std::string message = lua_type(lua, -1) == LUA_TSTRING ? lua_tostring(lua, -1) : "no text";
        lua_close(lua);
        INFO("request " << at << ", status " << status << ", message of " << message.size() << " bytes");
        CHECK((status == LUA_ERRMEM || message == text));
        out_of_memory += status == LUA_ERRMEM ? 1 : 0;
    }
    CHECK(out_of_memory > 0);
}

// #710: the script's own words stay harmless wherever they are shown.
TEST_CASE("script room review: the words of an error are valid UTF-8", "[scripting][room][review]") {
    const EngineResult result = load("error('\\xFF\\xFE \\u{202E}abc\\u{200B}\\n\\27[31m', 0)");
    REQUIRE(result.fault == Fault::error);
    CHECK(check_script_text(result.message).empty());
    CHECK(result.message == "\\xff\\xfe \\u{202e}abc\\u{200b}\\x0a\\x1b[31m");
}

// #945: the first blocks of a room were charged before the room knew its state; with few instructions left that ended
// the program.
TEST_CASE("script room review: a turn can have any number of instructions left", "[scripting][room][review]") {
    const auto engine = make_lua_engine();
    openmoo2::scripting::test::FakeCampaign campaign;
    ScriptHost host;
    REQUIRE(host.start(openmoo2::GameMode::remake, "on('turn_end', function() end)", *engine).empty());
    int answered = 0;
    for (std::uint64_t rest = 1; rest <= 20'000; rest += rest < 6'000 ? 1 : 13) {
        const std::uint64_t used = Limits{}.instructions_per_turn - kEventCost - rest;
        host.restore({.turn = 3, .instructions = used});
        host.notify({.event = Event::turn_end, .turn = 3}, campaign);
        answered += host.state().stop ? 0 : 1;
        if (rest < kLeastInstructions) {
            CHECK(host.state().stop == ScriptStop{.fault = Fault::instructions, .event = Event::turn_end, .turn = 3});
        }
    }
    CHECK(answered > 1000);
    // The room itself takes any limit, whatever its caller does.
    for (std::uint64_t limit = 0; limit < 6'000; ++limit) {
        Limits limits;
        limits.instructions = limit;
        const EngineResult result = engine->load("local t = {} for i = 1, 100 do t[i] = {} end", limits);
        CHECK((result.fault == Fault::instructions || (limit > 1000 && result.fault == Fault::none)));
    }
}

// #947: a script that was over could go on: every refused request of memory looked through all of it, and thousands of
// variables were still closed.
TEST_CASE("script room review: a script that is over costs nothing more", "[scripting][room][review]") {
    // 190 variables in each of 90 calls are closed after the memory is full, by a function that needs memory.
    std::string variables;
    for (int i = 0; i < 190; ++i) {
        variables += "local a <close> = c ";
    }
    const std::string closing = R"lua(
        local pcall, sub, big = pcall, string.sub, ('x'):rep(60000)
        local c = setmetatable({}, {__close = string.upper})
        local t = table.create(150000) for i = 1, 150000 do t[i] = {} end
        local keep, k = table.create(300), 0
        local function long(s) k = k + 1 keep[k] = sub(big, 1, s) end
        local function short() k = k + 1 keep[k] = 'q' .. k end
        local function full()
            while pcall(long, 59999) do end
            local s = 60000
            while s > 45 do if not pcall(long, s) then s = s // 2 end end
            while pcall(short) do end
        end
        local function deep(d) )lua" +
                                variables +
                                R"lua( if d > 0 then deep(d - 1) else full() error('x') end end
        deep(90))lua";
    // The same without variables: many texts that are too long.
    const std::string refused = R"lua(
        local pcall, big = pcall, ('x'):rep(60000)
        local t = table.create(150000) for i = 1, 150000 do t[i] = {} end
        while true do pcall(function() return big .. big end) end)lua";
    // Errors of variables that are closed, without full memory.
    const std::string errors = R"lua(
        local c = setmetatable({}, {__close = error})
        local function deep(d) )lua" +
                               variables +
                               R"lua( if d > 0 then deep(d - 1) else error('x') end end
        deep(90))lua";
    for (const std::string& script : {closing, refused, errors}) {
        Room room(Limits{});
        const EngineResult result = room.run("main.lua", script);
        INFO(result.message << ", " << result.instructions << " instructions");
        CHECK(result.fault != Fault::none);
        CHECK(room.full_collections() < 6);
    }
}

// #1058: a limit that was reached while variables were being closed put a message on a stack that was not in order yet.
// Lua's own checks, which the debug builds have, ended the program there.
TEST_CASE("script room review: a limit can be reached at every step of an error", "[scripting][room][review]") {
    std::string variables;
    for (int i = 0; i < 20; ++i) {
        variables += "local a <close> = c ";
    }
    // Errors out of calls inside each other; the same out of a stack that is full, with a handler that fails, too.
    const std::string errors = "local c = setmetatable({}, {__close = next}) local function deep(n) " + variables +
                               "if n > 0 then deep(n - 1) end error('x') end for i = 1, 20 do pcall(deep, 3) end";
    const std::string full =
        "local c = setmetatable({}, {__close = error}) local function deep(...) " + variables +
        "return deep(...) + 1 end for i = 1, 3 do xpcall(deep, function(e) return deep(e) end, 1, 2) end";
    const auto engine = make_lua_engine();
    const auto sweep = [&engine](const std::string& script, std::uint64_t first, std::uint64_t last,
                                 std::uint64_t step) {
        std::size_t stopped = 0;
        for (std::uint64_t limit = first; limit < last; limit += step) {
            Limits limits;
            limits.instructions = limit;
            stopped += engine->load(script, limits).fault == Fault::instructions ? 1U : 0U;
        }
        return stopped;
    };
    CHECK(sweep(errors, 3'000, 30'000, 29) > 300);
    CHECK(sweep(full, 20'000, 400'000, 6'007) > 30);
    // The place where the script was is still noted.
    const EngineResult result =
        engine->load("local function endless() while true do end end pcall(function() endless() end)", Limits{});
    CHECK(result.fault == Fault::instructions);
    CHECK_THAT(result.traceback, ContainsSubstring("endless"));
}

// Nothing of the script runs after its end, also not what it wanted to run at the end (this one held before, too).
TEST_CASE("script room review: variables are not closed after the end", "[scripting][room][review]") {
    std::vector<std::string> lines;
    const auto ended = [&lines](const std::string& last) {
        lines.clear();
        Room room(Limits{}, [&lines](std::string_view line) { lines.emplace_back(line); });
        return room.run("main.lua",
                        "local c <close> = setmetatable({}, {__close = function() print('closed') end}) " + last);
    };
    CHECK(ended("error('x')").fault == Fault::error);
    CHECK(lines == std::vector<std::string>{"closed"});  // an ordinary error closes it
    CHECK(ended("while true do end").fault == Fault::instructions);
    CHECK(lines.empty());
    CHECK(ended("local s = 'x' while true do s = s .. s end").fault == Fault::memory);
    CHECK(lines.empty());
}

// #984: a function of the program that gets no memory is no error that a script can catch.
TEST_CASE("script room review: no memory in the program ends the script", "[scripting][room][review]") {
    class NoMemory final : public CampaignAccess {
    public:
        openmoo2::Expected<Value, std::string> ask(Function, std::span<const Value>) const override {
            throw std::bad_alloc();
        }
        std::string refusal(const Command&) const override { return {}; }
        std::string apply(const Command&) override { return {}; }
    };
    const NoMemory campaign;
    ApiSession session(campaign);
    const EngineResult result =
        make_lua_engine()->run("on('turn_end', function() act.set_flag('enough', (pcall(game.turn))) end)",
                               {.event = Event::turn_end, .turn = 1}, session, Limits{});
    CHECK(result.fault == Fault::machine);
    CHECK(session.commands().empty());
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
