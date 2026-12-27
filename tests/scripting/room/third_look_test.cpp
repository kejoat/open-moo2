// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Third look at the closed room (#1023): one test of its own for each find of the second review (#945 to #984), written
// by somebody who has neither written nor reviewed the repairs. Faults that are still open are in no test here.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstdint>
#include <memory>
#include <new>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#if defined(_M_X64) || defined(__x86_64__)
#include <xmmintrin.h>
#endif

#include "../../../src/scripting/src/room.hpp"
#include "../fake_campaign.hpp"
#include "openmoo2/scripting/lua_engine.hpp"
#include "openmoo2/scripting/script_host.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace openmoo2::scripting;
using openmoo2::GameMode;
using openmoo2::scripting::test::FakeCampaign;

namespace {

// The same piece of a script many times.
std::string times(int count, std::string_view piece) {
    std::string out;
    for (int i = 0; i < count; ++i) {
        out += piece;
    }
    return out;
}

// One script in a room of its own, with what it printed.
struct Ran {
    EngineResult result;
    std::vector<std::string> lines;
};
Ran run_room(const std::string& script, const Limits& limits = {}) {
    Ran ran;
    Room room(limits, [&ran](std::string_view line) { ran.lines.emplace_back(line); });
    ran.result = room.run("main.lua", script);
    return ran;
}

std::uint64_t instructions_of(const std::string& script) {
    const Ran ran = run_room(script);
    INFO(script << ": " << ran.result.message);
    REQUIRE(ran.result.fault == Fault::none);
    return ran.result.instructions;
}

}  // namespace

// #945: not a chosen rest but one that a script leaves behind by its own work, in turns of many events.
TEST_CASE("script room third look: any rest that a script leaves is enough for the next event", "[scripting][room]") {
    const auto engine = make_lua_engine();
    FakeCampaign campaign;
    Limits limits;
    limits.instructions_per_turn = 100'000;
    int stopped = 0;
    int full_turns = 0;
    for (int step = 0; step < 400; ++step) {
        ScriptHost host;
        REQUIRE(
            host.start(GameMode::remake,
                       "on('battle_round', function(e) for i = 1, e.round do end end) on('turn_end', function() end)",
                       *engine, limits)
                .empty());
        host.notify({.event = Event::battle_round, .turn = 1, .place = "p", .round = 13'000 + step * 37}, campaign);
        host.notify({.event = Event::battle_round, .turn = 1, .place = "p", .round = 13'000 + step * 11}, campaign);
        host.notify({.event = Event::turn_end, .turn = 1}, campaign);
        CHECK(host.state().instructions <= limits.instructions_per_turn);
        stopped += host.state().stop ? 1 : 0;
        full_turns += host.state().stop ? 0 : 1;
        if (host.state().stop) {
            CHECK(host.state().stop->fault == Fault::instructions);
        }
    }
    CHECK(stopped > 20);
    CHECK(full_turns > 20);
}

// #945: the other limit while the room is made. It is made, or an exception says that it cannot be.
TEST_CASE("script room third look: a room with any small memory is made or refused", "[scripting][room]") {
    int made = 0;
    int refused = 0;
    for (const std::uint64_t instructions : {0U, 1U, 1'000U}) {
        for (std::size_t memory = 0; memory < 60'000; memory += 211) {
            Limits limits;
            limits.instructions = instructions;
            limits.memory = memory;
            try {
                Room room(limits);
                const EngineResult result = room.run("main.lua", "local t = {} for i = 1, 50 do t[i] = {i} end");
                CHECK((result.fault == Fault::none || result.fault == Fault::memory ||
                       result.fault == Fault::instructions));
                ++made;
            } catch (const std::runtime_error&) {
                ++refused;
            }
        }
    }
    CHECK(made > 10);
    CHECK(refused > 10);
}

// #947: what is still open at the end costs nothing, however much it is, and none of it runs. The functions of C that
// close it have no hook that ends them; print() would show.
TEST_CASE("script room third look: what is open at the end neither runs nor costs", "[scripting][room]") {
    struct End {
        std::string_view name;
        std::string_view work;  // runs until the room ends the script
        Fault fault;
    };
    constexpr auto kEnds = std::to_array<End>({
        {"instructions", "while true do end", Fault::instructions},
        {"instructions inside of a function of C", "while true do string.format('%99.99f', 1e300) end",
         Fault::instructions},
        {"memory in small pieces", "local t = {} for i = 1, 1e9 do t[i] = {} end", Fault::memory},
        {"memory in large pieces", "local t = table.create(400) for i = 1, 400 do t[i] = ('x'):rep(50000) .. i end",
         Fault::memory},
        {"a text that is too long", "local s = ('x'):rep(60000) return s .. s", Fault::memory},
        {"a buffer that is too large", "return ('x'):rep(1 << 40)", Fault::memory},
        {"an end that is caught", "while true do pcall(function() local s = ('x'):rep(60000) return s .. s end) end",
         Fault::memory},
    });
    constexpr int kCalls = 60;
    Limits limits;
    limits.memory = std::size_t{1024} * 1024;  // filling 16 MiB is already too much work
    // `open` variables in each of the calls, loops that close a value, a handler of errors.
    const auto script = [](std::string_view closer, std::string_view work, int open) {
        return "local c = setmetatable({}, {__close = " + std::string(closer) + "}) local function full() " +
               std::string(work) + " end local function deep(d) " + times(open, "local a <close> = c ") +
               "for _ in next, {1}, nil, c do if d > 0 then deep(d - 1) else full() end end end xpcall(deep, print, " +
               std::to_string(kCalls) + ") print('goes on')";
    };
    for (const End& end : kEnds) {
        for (const char* closer : {"print", "string.upper", "error"}) {
            const Ran few = run_room(script(closer, end.work, 5), limits);
            const Ran many = run_room(script(closer, end.work, 100), limits);
            INFO(end.name << ", closed by " << closer << ": " << many.result.message << ", " << few.result.instructions
                          << " and " << many.result.instructions << " instructions");
            CHECK(few.result.fault == end.fault);
            CHECK(many.result.fault == end.fault);
            CHECK(few.lines.empty());
            CHECK(many.lines.empty());
            // Opening a variable takes a few instructions; a call that closes it would take more than 200.
            const std::uint64_t opened = std::uint64_t{95} * kCalls;
            CHECK(many.result.instructions < few.result.instructions + opened * 60);
        }
    }
    // Without an end by the room they are all closed as Lua describes it, up to the limit of printed lines.
    CHECK(run_room(script("print", "error('x', 0)", 5)).lines.size() == Limits{}.print_lines);
}

// #948: long texts, texts made in other ways, and a removed key whose place is used again.
TEST_CASE("script room third look: a removed text is found by next() whatever its address is", "[scripting][room]") {
    const std::string script = R"lua(
        local function garbage() for i = 1, 9000 do local x = {i} end end
        for _, length in ipairs({1, 39, 40, 41, 3000}) do
            local t = {}
            for i = 1, 16 do t[('k'):rep(length) .. i] = i end
            for i = 1, 16, 2 do t[('k'):rep(length) .. i] = nil end
            garbage()
            local found, after = 0, 0
            for i = 1, 16 do
                local ok, key = pcall(next, t, table.concat({('k'):rep(length), i}))
                found = found + (ok and 1 or 0)
                after = after + (key and #key or 0)
            end
            assert(found == 16, found)
            print(length, after)
            t[('k'):rep(length) .. 1] = 'again'  -- the old entry is used again and is still one entry
            garbage()
            local count = 0
            for k, v in pairs(t) do count = count + 1 end
            assert(count == 9)
            for i = 17, 40 do t[('k'):rep(length) .. i] = i end  -- built anew: the removed ones are gone
            print((pcall(next, t, ('k'):rep(length) .. 3)))
        end
        local t = {}
        for i = 1, 300 do t['a' .. i] = i t['a' .. i] = nil end  -- always the newest is removed
        garbage()
        assert(next(t) == nil))lua";
    const Ran first = run_room(script);
    INFO(first.result.message);
    REQUIRE(first.result.fault == Fault::none);
    std::vector<std::unique_ptr<char[]>> holes;  // moves the addresses  NOLINT(*-avoid-c-arrays)
    int different = 0;
    for (std::size_t i = 1; i <= 60; ++i) {
        holes.push_back(std::make_unique<char[]>(i * 57 % 900 + 16));  // NOLINT(*-avoid-c-arrays)
        const Ran again = run_room(script);
        different += again.lines != first.lines || again.result.instructions != first.result.instructions ? 1 : 0;
    }
    CHECK(different == 0);
}

// #978: up to 500 letters the last digit decides, on every system; a longer text is no number, wherever it is read.
TEST_CASE("script room third look: the last digit of a long number counts", "[scripting][room]") {
    const Ran ran = run_room(R"lua(
        -- Exactly between 1 and the next fraction: down to 1, unless anything follows.
        local half = '1.00000000000000011102230246251565404236316680908203125'
        local up = 1 + 2^-52
        for _, length in ipairs({60, 100, 400, 499, 500}) do
            local zeros = ('0'):rep(length - #half - 1)
            assert(tonumber(half .. zeros .. '0') == 1, length)
            assert(tonumber(half .. zeros .. '1') == up, length)
            assert(half .. zeros .. '1' == half .. zeros .. '1' and (half .. zeros .. '1') + 0 == up, length)
        end
        -- 501 letters are no number in every function that reads one.
        local long = half .. ('0'):rep(500 - #half) .. '1'
        assert(#long == 501 and tonumber(long) == nil)
        for _, use in ipairs({
            function() return long + 0 end, function() return -long end, function() return long | 0 end,
            function() return math.floor(long) end, function() return string.format('%g', long) end,
            function() return ('x'):rep(('0'):rep(500) .. '1') end, function() return utf8.char(('0'):rep(500) .. '65') end,
        }) do
            assert(not pcall(use))
        end
        assert(math.type(tonumber(('0'):rep(499) .. '7')) == 'integer' and tonumber(('0'):rep(500) .. '7') == nil))lua");
    INFO(ran.result.message);
    CHECK(ran.result.fault == Fault::none);
    // The compiler reads with the same function.
    const std::string half = "1.00000000000000011102230246251565404236316680908203125";
    const auto literal = [&half](std::size_t length) {
        return half + std::string(length - half.size() - 1, '0') + "1";
    };
    CHECK(run_room("assert(" + literal(500) + " == 1 + 2^-52)").result.fault == Fault::none);
    CHECK_THAT(run_room("local x = " + literal(501)).result.message, ContainsSubstring("malformed number"));
}

#if defined(_M_X64) || defined(__x86_64__)
// #979: the switches of the processor that drop very small fractions, each alone. A library may set them for a thread.
TEST_CASE("script room third look: no room while very small fractions are dropped", "[scripting][room]") {
    const unsigned before = _mm_getcsr();
    for (const unsigned bit : {0x8000U, 0x0040U, 0x8040U}) {  // results, arguments, both
        bool made = true;
        _mm_setcsr(before | bit);
        try {
            const Room room(Limits{});
        } catch (const std::runtime_error&) {
            made = false;
        }
        _mm_setcsr(before);
        INFO("switch " << bit);
        CHECK_FALSE(made);
    }
    const Room room(Limits{});  // and now again
}
#endif

// #980: with the real room, and the next script started after the event as the document says.
TEST_CASE("script room third look: end_map is the last order that the game gets", "[scripting][room]") {
    const auto engine = make_lua_engine();
    FakeCampaign campaign;
    ScriptHost host;
    REQUIRE(host.start(GameMode::remake, R"lua(
        on('turn_end', function()
            act.add('before', 1)
            assert(act.end_map('won') == true)
            local seen = {}
            for name, order in pairs({add = function() return act.add('after', 1) end,
                                      end_map = function() return act.end_map('lost') end,
                                      message = function() return act.message('m.a') end,
                                      money = function() return act.give_money('player', 1000) end}) do
                local ok, why = order()
                assert(ok == false and why:find('map ends'), name)
            end
            assert(not pcall(act.add, 'after'))  -- a mistake is still a mistake
            assert(game.turn() == 7)             -- questions are answered
        end)
        on('turn_start', function() act.end_map('won') error('changed my mind') end))lua",
                       *engine)
                .empty());
    host.notify({.event = Event::turn_end, .turn = 3}, campaign);
    INFO(host.detail());
    CHECK_FALSE(host.state().stop);
    REQUIRE(campaign.applied.size() == 2);
    CHECK(campaign.applied[0].function == Function::add);
    CHECK(campaign.applied[1].function == Function::end_map);
    CHECK(host.state().commands == 2);
    // An event that ends with an error ends no map.
    host.notify({.event = Event::turn_start, .turn = 4}, campaign);
    CHECK(host.state().stop);
    CHECK(campaign.applied.size() == 2);
    // An end that the campaign refuses is none.
    REQUIRE(host.start(GameMode::remake, "on('turn_end', function() act.end_map('won') act.add('n', 1) end)", *engine)
                .empty());
    campaign.refuse = "not now";
    host.notify({.event = Event::turn_end, .turn = 5}, campaign);
    CHECK(campaign.applied.size() == 2);
    CHECK_FALSE(host.state().stop);
}

// #981: every character there is, one after the other.
TEST_CASE("script room third look: exactly the characters that turn the writing or are not seen are refused",
          "[scripting][room]") {
    const auto utf8 = [](std::uint32_t code) {
        const auto byte = [](std::uint32_t value) { return static_cast<char>(static_cast<unsigned char>(value)); };
        if (code < 0x80U) {
            return std::string{byte(code)};
        }
        if (code < 0x800U) {
            return std::string{byte(0xC0U | code >> 6U), byte(0x80U | (code & 0x3FU))};
        }
        if (code < 0x10000U) {
            return std::string{byte(0xE0U | code >> 12U), byte(0x80U | (code >> 6U & 0x3FU)),
                               byte(0x80U | (code & 0x3FU))};
        }
        return std::string{byte(0xF0U | code >> 18U), byte(0x80U | (code >> 12U & 0x3FU)),
                           byte(0x80U | (code >> 6U & 0x3FU)), byte(0x80U | (code & 0x3FU))};
    };
    // All of Unicode 16 with a direction of their own ("Bidi_Control").
    const auto turns = [](std::uint32_t code) {
        return code == 0x061CU || code == 0x200EU || code == 0x200FU || (code >= 0x202AU && code <= 0x202EU) ||
               (code >= 0x2066U && code <= 0x2069U);
    };
    int wrong = 0;
    int shown = 0;
    for (std::uint32_t code = 1; code < 0x110000U; ++code) {
        if (code >= 0xD800U && code < 0xE000U) {
            continue;  // no characters
        }
        const std::string text = "x" + utf8(code) + "y";
        // Control characters and the ends of lines of Unicode have a rule and a test of their own (#1043).
        const bool control = code < 0x20U || (code >= 0x7FU && code < 0xA0U) || code == 0x2028U || code == 0x2029U;
        // What an author or the log gets has no such character, no end of a line and no control character.
        const std::string clean = clean_text(text, 100);
        const bool plain = clean == text;
        // A script has no use for a character that the log would not show. In a comment, because letters from right to
        // left are allowed only there.
        wrong += !control && check_script_text("-- x" + utf8(code)).empty() != plain ? 1 : 0;
        shown += plain && (turns(code) || code < 0x20U || (code >= 0x7FU && code < 0xA0U)) ? 1 : 0;
        wrong += !plain && !clean.starts_with("x\\") ? 1 : 0;
    }
    CHECK(wrong == 0);
    CHECK(shown == 0);
}

// #982: the real room, each kind of end, saved and loaded before every event.
TEST_CASE("script room third look: a game that is loaded goes on in the same way", "[scripting][room]") {
    const auto engine = make_lua_engine();
    for (const char* work : {"for i = 1, e.round * 700 do end", "if e.round == 5 then error('x') end",
                             "if e.round == 4 then local s = ('x'):rep(60000) s = s .. s end",
                             "if e.round == 6 then while true do end end", "act.message('m.a') act.message('m.b')",
                             "for i = 1, 60 do act.add('n', i) end"}) {
        const std::string script =
            "on('battle_round', function(e) act.add('n', e.round) " + std::string(work) + " end)";
        Limits limits;
        limits.instructions_per_turn = 400'000;
        std::vector<ScriptState> states[2];  // NOLINT(*-avoid-c-arrays)
        std::vector<Command> orders[2];      // NOLINT(*-avoid-c-arrays)
        for (int way = 0; way < 2; ++way) {
            FakeCampaign campaign;
            ScriptHost host;
            REQUIRE(host.start(GameMode::remake, script, *engine, limits).empty());
            for (int event = 0; event < 40; ++event) {
                if (way == 1) {
                    const ScriptState saved = host.state();
                    REQUIRE(host.start(GameMode::remake, script, *engine, limits).empty());
                    host.restore(saved);
                    REQUIRE(host.state() == saved);
                }
                host.notify({.event = Event::battle_round, .turn = event / 20, .place = "p", .round = event % 20},
                            campaign);
                states[way].push_back(host.state());
            }
            orders[way] = campaign.applied;
        }
        INFO(work);
        CHECK(states[0] == states[1]);
        CHECK(orders[0] == orders[1]);
    }
}

// #983: what an error costs grows with the calls of C and with the levels of the pattern that it leaves.
TEST_CASE("script room third look: a deep error costs more than a flat one", "[scripting][room]") {
    // One error more or less in a script that is the same otherwise.
    const auto price = [](const std::string& before, const std::string& error) {
        const std::string head = before + " local function many(n) for i = 1, n do " + error + " end end ";
        return (instructions_of(head + "run(many, 200)") - instructions_of(head + "run(many, 100)")) / 100;
    };
    const std::string flat = "local function run(f, n) f(n) end";
    const std::string deep = R"lua(
        local function run(f, n)
            local function down(d) if d == 0 then f(n) else pcall(down, d - 1) end end
            down(30)
        end)lua";
    const std::uint64_t one = price(flat, "pcall(error)");
    CHECK(one >= 200);
    CHECK(price(deep, "pcall(error)") >= one + 30 * 20);
    // A pattern that ends with an error behind this many levels.
    const auto levels = [&](int count) {
        return price(flat, "pcall(string.find, 'a', ('.-'):rep(" + std::to_string(count) + ") .. '%')");
    };
    CHECK(levels(150) >= levels(20) + std::uint64_t{130} * 5);
}

// #984: no memory for the program at the first call or at a later one, caught in every way that a script has.
TEST_CASE("script room third look: a script cannot see that the program had no memory", "[scripting][room]") {
    class Scarce final : public CampaignAccess {
    public:
        int calls_left = 0;  // then one call has no memory, all later ones have
        bool failed = false;
        openmoo2::Expected<Value, std::string> ask(Function, std::span<const Value>) const override {
            return Value{std::int64_t{7}};
        }
        std::string refusal(const Command&) const override {
            auto& self = const_cast<Scarce&>(*this);  // NOLINT(*-const-cast): counts in a question
            if (!failed && self.calls_left-- == 0) {
                self.failed = true;
                throw std::bad_alloc();
            }
            return {};
        }
        std::string apply(const Command&) override { return {}; }
    };
    const auto engine = make_lua_engine();
    for (const char* call :
         {"local ok = pcall(act.add, 'n', 1) act.set_flag('ok', ok)",
          "xpcall(act.add, function(e) act.set_flag('seen', true) return e end, 'n', 1) act.set_flag('ok', true)",
          "local c <close> = setmetatable({}, {__close = function() act.set_flag('closed', true) end}) act.add('n', 1)",
          "string.gsub('abc', '.', function(l) pcall(act.add, l, 1) end)"}) {
        for (int late = 0; late < 3; ++late) {
            Scarce campaign;
            campaign.calls_left = late;
            ApiSession session(campaign);
            const EngineResult result =
                engine->run("on('turn_end', function() for i = 1, 3 do " + std::string(call) + " end end)",
                            {.event = Event::turn_end, .turn = 1}, session, Limits{});
            INFO(call << ", call " << late);
            CHECK(campaign.failed);
            CHECK(result.fault == Fault::machine);  // the PC's fault, not the script's (#159)
            CHECK(session.commands().size() <= static_cast<std::size_t>(late));
        }
    }
    // The same in print(), whose lines the program writes.
    int lines = 0;
    Room room(Limits{}, [&lines](std::string_view) {
        ++lines;
        throw std::bad_alloc();
    });
    CHECK(room.run("main.lua", "for i = 1, 9 do pcall(print, i) end").fault == Fault::machine);
    CHECK(lines == 1);
}
