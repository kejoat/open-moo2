// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Start, events and end of a script, with a made-up engine instead of Lua.
#include "openmoo2/scripting/script_host.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <format>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "fake_campaign.hpp"

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::StartsWith;
using namespace openmoo2;
using namespace openmoo2::scripting;
using openmoo2::scripting::test::FakeCampaign;

namespace {

constexpr std::uint32_t bit(Event event) {
    return 1U << static_cast<unsigned>(event);
}

// An engine that does what the test says and counts its calls.
class FakeEngine final : public ScriptEngine {
public:
    int loads = 0;
    int runs = 0;
    EngineResult loaded{.events = bit(Event::turn_end)};
    std::function<EngineResult(ApiSession&, const Limits&)> work = [](ApiSession&, const Limits&) {
        return EngineResult{};
    };

    EngineResult load(const ScriptText& /*text*/, const Limits& /*limits*/) override {
        ++loads;
        return loaded;
    }
    EngineResult run(const ScriptText& /*text*/, const EventInfo& /*event*/, ApiSession& session,
                     const Limits& limits) override {
        ++runs;
        return work(session, limits);
    }
};

// Adds 1 to the counter "n".
void count_one(ApiSession& session) {
    REQUIRE(session.call(Function::add, std::vector<Value>{Value{std::string("n")}, Value{std::int64_t{1}}}));
}

const EventInfo kTurnEnd{.event = Event::turn_end, .turn = 3};

// A character as UTF-8; the checks of texts need many of them in a row.
std::string utf8(char32_t code) {
    const auto byte = [](char32_t bits) { return static_cast<char>(bits); };
    if (code < 0x80U) {
        return {byte(code)};
    }
    if (code < 0x800U) {
        return {byte(0xC0U | code >> 6U), byte(0x80U | (code & 0x3FU))};
    }
    if (code < 0x10000U) {
        return {byte(0xE0U | code >> 12U), byte(0x80U | (code >> 6U & 0x3FU)), byte(0x80U | (code & 0x3FU))};
    }
    return {byte(0xF0U | code >> 18U), byte(0x80U | (code >> 12U & 0x3FU)), byte(0x80U | (code >> 6U & 0x3FU)),
            byte(0x80U | (code & 0x3FU))};
}
std::string utf8(std::u32string_view text) {
    std::string out;
    for (const char32_t code : text) {
        out += utf8(code);
    }
    return out;
}

}  // namespace

TEST_CASE("script host: Classic never loads a script", "[scripting][classic]") {
    FakeEngine engine;
    FakeCampaign campaign;
    ScriptHost host;
    CHECK_THAT(host.start(GameMode::classic, "on('turn_end', f)", engine), ContainsSubstring("Classic"));
    for (std::size_t i = 0; i < kEventCount; ++i) {
        host.notify({.event = static_cast<Event>(i), .turn = 1}, campaign);
    }
    CHECK(engine.loads == 0);
    CHECK(engine.runs == 0);
    CHECK(campaign.questions == 0);
    CHECK(campaign.applied.empty());
}

TEST_CASE("script host: without a script nothing happens and nothing is kept", "[scripting]") {
    FakeCampaign campaign;
    ScriptHost host;
    for (std::size_t i = 0; i < kEventCount; ++i) {
        CHECK_FALSE(host.wants(static_cast<Event>(i)));
        host.notify({.event = static_cast<Event>(i), .turn = 1}, campaign);
    }
    CHECK(host.state() == ScriptState{});
    CHECK(campaign.questions == 0);
    CHECK(campaign.applied.empty());
}

TEST_CASE("script host: only the events the script listens to reach it", "[scripting]") {
    FakeEngine engine;
    engine.work = [](ApiSession& session, const Limits&) {
        count_one(session);
        return EngineResult{.instructions = 1000};
    };
    FakeCampaign campaign;
    ScriptHost host;
    REQUIRE(host.start(GameMode::remake, "x", engine).empty());
    host.notify({.event = Event::turn_start, .turn = 3}, campaign);
    CHECK(engine.runs == 0);
    host.notify(kTurnEnd, campaign);
    CHECK(engine.runs == 1);
    CHECK(campaign.counters["n"] == 1);
    CHECK(host.state().instructions == 1000 + kEventCost);
}

TEST_CASE("script host: a fault changes nothing, stops the script and not the game", "[scripting][security]") {
    FakeEngine engine;
    FakeCampaign campaign;
    ScriptHost host;
    REQUIRE(host.start(GameMode::remake, "x", engine).empty());
    SECTION("fault reported by the engine") {
        engine.work = [](ApiSession& session, const Limits&) {
            count_one(session);
            return EngineResult{.fault = Fault::error, .message = "main.lua:3: boom\nfalse line"};
        };
        host.notify(kTurnEnd, campaign);
        REQUIRE(host.state().stop);
        CHECK(host.detail() == "main.lua:3: boom\\x0afalse line");
    }
    SECTION("exception out of the engine") {
        engine.work = [](ApiSession& session, const Limits&) -> EngineResult {
            count_one(session);
            throw std::runtime_error("no memory");
        };
        host.notify(kTurnEnd, campaign);
    }
    SECTION("exception out of the game while a command is carried out") {
        engine.work = [](ApiSession& session, const Limits&) {
            count_one(session);
            return EngineResult{};
        };
        campaign.throws = true;
        host.notify(kTurnEnd, campaign);
    }
    CHECK(campaign.applied.empty());
    REQUIRE(host.state().stop);
    CHECK(host.state().stop->turn == 3);
    CHECK(host.state().stop->event == Event::turn_end);
    const int runs = engine.runs;
    host.notify(kTurnEnd, campaign);
    CHECK(engine.runs == runs);

    // A loaded game keeps it stopped.
    ScriptHost loaded;
    REQUIRE(loaded.start(GameMode::remake, "x", engine).empty());
    loaded.restore(host.state());
    loaded.notify(kTurnEnd, campaign);
    CHECK(engine.runs == runs);
}

TEST_CASE("script host: the events of one turn share a limit", "[scripting][security]") {
    FakeEngine engine;
    std::vector<std::uint64_t> given;
    engine.work = [&given](ApiSession&, const Limits& limits) {
        given.push_back(limits.instructions);
        return EngineResult{.instructions = 400'000};
    };
    FakeCampaign campaign;
    ScriptHost host;
    const Limits limits{.instructions = 500'000, .instructions_per_turn = 1'000'000};
    REQUIRE(host.start(GameMode::remake, "x", engine, limits).empty());
    host.notify(kTurnEnd, campaign);
    host.notify(kTurnEnd, campaign);
    host.notify({.event = Event::turn_end, .turn = 4}, campaign);  // the next turn starts anew
    CHECK(given == std::vector<std::uint64_t>{500'000, 500'000, 500'000});
    CHECK_FALSE(host.state().stop);
    for (int i = 0; i < 3; ++i) {
        host.notify({.event = Event::turn_end, .turn = 4}, campaign);
    }
    CHECK(given.size() == 5);  // the third of them got only the rest, the fourth nothing
    CHECK(given.back() == 1'000'000 - 2 * 420'000 - kEventCost);
    REQUIRE(host.state().stop);
    CHECK(host.state().stop->fault == Fault::instructions);
}

// What happens in a turn has its own part of the work and never decides what the end of the turn can do (#2802).
TEST_CASE("script host: what happens has a part of its own of the turn's work", "[scripting][security]") {
    FakeEngine engine;
    engine.loaded.events = bit(Event::turn_end) | bit(Event::battle_fought);
    std::vector<std::uint64_t> given;
    std::uint64_t needs = 5'000;
    std::size_t orders = 1;
    engine.work = [&](ApiSession& session, const Limits& limits) {
        given.push_back(limits.instructions);
        for (std::size_t i = 0; i < orders; ++i) {
            (void)session.call(Function::add, std::vector<Value>{Value{std::string("n")}, Value{std::int64_t{1}}});
        }
        return needs > limits.instructions ? EngineResult{.fault = Fault::instructions, .instructions = needs}
                                           : EngineResult{.instructions = needs};
    };
    FakeCampaign campaign;
    ScriptHost host;
    REQUIRE(host.start(GameMode::remake, "x", engine, kModLimits).empty());
    const EventInfo battle{.event = Event::battle_fought, .turn = 3};
    const auto told = [&](int battles) {
        int out = 0;
        for (int i = 0; i < battles; ++i) {
            out += host.tell_happening(battle, campaign) ? 1 : 0;
        }
        return out;
    };
    SECTION("small ones: a number of them") {
        CHECK(told(100) == static_cast<int>(kMostHappenings));
        CHECK(campaign.counters["n"] == static_cast<int>(kMostHappenings));
        CHECK(host.state().instructions == 0);  // the end of the turn has all of its part
        CHECK(host.state().commands == 0);
    }
    SECTION("large ones: what does not fit any more is no fault, and nothing of it counts") {
        needs = 300'000;
        CHECK(told(100) == 1);
        CHECK(given == std::vector<std::uint64_t>{kHappeningInstructions, 500'000 - 320'000 - kEventCost});
        CHECK(campaign.counters["n"] == 1);
    }
    SECTION("one that asks for more than any may have is a fault") {
        needs = kHappeningInstructions + 1;
        CHECK(told(1) == 1);
        REQUIRE(host.state().stop);
        CHECK(host.state().stop->event == Event::battle_fought);
        CHECK(host.state().stop->fault == Fault::instructions);
        CHECK(campaign.counters["n"] == 0);
        return;
    }
    SECTION("their orders do not take those of the end of the turn") {
        orders = 40;
        CHECK(told(3) == 3);
        CHECK(campaign.counters["n"] == static_cast<int>(kHappeningsCommands));
    }
    // Whatever has happened: the end of the turn has the same work and orders as in a quiet one.
    CHECK_FALSE(host.state().stop);
    campaign.counters["n"] = 0;
    needs = kModLimits.instructions;
    orders = kMaxCommands;
    host.notify(kTurnEnd, campaign);
    CHECK_FALSE(host.state().stop);
    CHECK(campaign.counters["n"] == static_cast<int>(kMaxCommands));
    CHECK(host.state().instructions == kModLimits.instructions + kEventCost);
    // In a quiet turn it has no more: its author meets the limit when he tries it.
    ScriptHost quiet;
    REQUIRE(quiet.start(GameMode::remake, "x", engine, kModLimits).empty());
    quiet.notify(kTurnEnd, campaign);
    quiet.notify(kTurnEnd, campaign);
    REQUIRE(quiet.state().stop);
    CHECK(quiet.state().stop->fault == Fault::instructions);
    // One that does not listen to such things keeps the whole.
    engine.loaded.events = bit(Event::turn_end);
    ScriptHost whole;
    REQUIRE(whole.start(GameMode::remake, "x", engine, kModLimits).empty());
    whole.notify(kTurnEnd, campaign);
    whole.notify(kTurnEnd, campaign);
    CHECK_FALSE(whole.state().stop);
}

TEST_CASE("script host: events without work are limited too", "[scripting][security]") {
    FakeEngine engine;
    FakeCampaign campaign;
    ScriptHost host;
    REQUIRE(host.start(GameMode::remake, "x", engine).empty());
    for (int i = 0; i < 100'000; ++i) {
        host.notify(kTurnEnd, campaign);
    }
    CHECK(engine.runs < 501);
    CHECK(host.state().stop);
}

TEST_CASE("script host: an event caused by the script's own command does not start it again", "[scripting][security]") {
    // The campaign answers the command with the next event, as a goal that is reached by a counter would.
    class Echo final : public GameAccess {
    public:
        ScriptHost* host = nullptr;
        int applied = 0;
        Expected<Value, std::string> ask(Function, std::span<const Value>) const override {
            return Value{std::int64_t{0}};
        }
        std::string refusal(const Command&) const override { return {}; }
        std::string apply(const Command&) override {
            ++applied;
            host->notify(kTurnEnd, *this);
            return {};
        }
    };
    FakeEngine engine;
    engine.work = [](ApiSession& session, const Limits&) {
        count_one(session);
        return EngineResult{};
    };
    ScriptHost host;
    Echo echo;
    echo.host = &host;
    REQUIRE(host.start(GameMode::remake, "x", engine).empty());
    host.notify(kTurnEnd, echo);
    CHECK(echo.applied == 1);
    CHECK(engine.runs == 1);
    host.notify(kTurnEnd, echo);
    CHECK(engine.runs == 2);
}

TEST_CASE("script host: no order reaches the next map", "[scripting][security]") {
    // A campaign that goes to the next map while the order is still carried out, which it should not do.
    class NextMap final : public GameAccess {
    public:
        ScriptHost* host = nullptr;
        ScriptEngine* engine = nullptr;
        std::vector<Function> applied;
        std::string answer;
        Expected<Value, std::string> ask(Function, std::span<const Value>) const override {
            return Value{std::int64_t{0}};
        }
        std::string refusal(const Command&) const override { return {}; }
        std::string apply(const Command& command) override {
            applied.push_back(command.function);
            if (command.function == Function::end_map) {
                answer = host->start(GameMode::remake, "y", *engine);
                host->restore({.stop = ScriptStop{}, .turn = 99});
            }
            return {};
        }
    };
    FakeEngine engine;
    std::string why;
    engine.work = [&why](ApiSession& session, const Limits&) {
        count_one(session);
        const auto end_map = [&session] {
            return session.call(Function::end_map, std::vector<Value>{Value{std::string("won")}}).value() ==
                   Value{true};
        };
        CHECK(end_map());
        const auto more =
            session.call(Function::add, std::vector<Value>{Value{std::string("n")}, Value{std::int64_t{1}}});
        CHECK(more.value() == Value{false});
        why = session.refused();
        CHECK_FALSE(end_map());
        return EngineResult{};
    };
    ScriptHost host;
    NextMap campaign;
    campaign.host = &host;
    campaign.engine = &engine;
    REQUIRE(host.start(GameMode::remake, "x", engine).empty());
    host.notify(kTurnEnd, campaign);
    CHECK(campaign.applied == std::vector<Function>{Function::add, Function::end_map});
    CHECK_THAT(why, ContainsSubstring("map ends"));
    CHECK_THAT(campaign.answer, ContainsSubstring("still busy"));
    CHECK(engine.loads == 1);
    CHECK(host.state().turn == 3);
    CHECK_FALSE(host.state().stop);
    CHECK(host.start(GameMode::remake, "y", engine).empty());  // after notify()
}

TEST_CASE("script host: a turn that is dropped while an order is carried out leaves the host free", "[scripting]") {
    // How the program leaves a turn that the player drops: by an exception of its own that is no std::exception.
    struct TurnLeft {};
    class LeavingCampaign final : public GameAccess {
    public:
        Expected<Value, std::string> ask(Function, std::span<const Value>) const override {
            return Value{std::int64_t{0}};
        }
        std::string refusal(const Command&) const override { return {}; }
        std::string apply(const Command&) override { throw TurnLeft{}; }
    };
    FakeEngine engine;
    engine.work = [](ApiSession& session, const Limits&) {
        count_one(session);
        return EngineResult{};
    };
    ScriptHost host;
    REQUIRE(host.start(GameMode::remake, "x", engine).empty());
    LeavingCampaign leaving;
    CHECK_THROWS_AS(host.notify(kTurnEnd, leaving), TurnLeft);
    CHECK_FALSE(host.state().stop);  // not a fault of the script

    // The game goes back to the moment before the turn; then the same turn runs as if nothing had been.
    host.restore({.turn = 2});
    CHECK(host.state() == ScriptState{.turn = 2});
    FakeCampaign campaign;
    host.notify(kTurnEnd, campaign);
    CHECK(campaign.counters["n"] == 1);
    CHECK(host.start(GameMode::remake, "y", engine).empty());
}

TEST_CASE("script host: going back to a state from before a stop brings the events back", "[scripting]") {
    FakeEngine engine;
    engine.work = [](ApiSession&, const Limits&) { return EngineResult{.fault = Fault::error}; };
    FakeCampaign campaign;
    ScriptHost host;
    REQUIRE(host.start(GameMode::remake, "x", engine).empty());
    const ScriptState before = host.state();
    host.notify(kTurnEnd, campaign);
    REQUIRE(host.state().stop);
    const ScriptState stopped = host.state();
    CHECK_FALSE(host.wants(Event::turn_end));

    host.restore(before);
    CHECK_FALSE(host.state().stop);
    CHECK(host.wants(Event::turn_end));
    CHECK_FALSE(host.wants(Event::turn_start));  // only what the script listens to
    engine.work = [](ApiSession& session, const Limits&) {
        count_one(session);
        return EngineResult{};
    };
    host.notify(kTurnEnd, campaign);
    CHECK(campaign.counters["n"] == 1);

    host.restore(stopped);  // and forward again
    CHECK_FALSE(host.wants(Event::turn_end));
    ScriptHost none;
    none.restore(before);  // no script, no events
    CHECK_FALSE(none.wants(Event::turn_end));
}

// A copy made while an order is carried out would be busy for ever, and a host put in the place of another one would go
// around the check of start().
static_assert(!std::is_copy_constructible_v<ScriptHost> && !std::is_copy_assignable_v<ScriptHost>);
static_assert(!std::is_move_constructible_v<ScriptHost> && !std::is_move_assignable_v<ScriptHost>);

TEST_CASE("script host: a host that goes away takes its orders with it", "[scripting]") {
    // A campaign that makes everything anew for the next map while an order is still carried out.
    struct TurnLeft {};
    enum class Way : std::uint8_t { goes_on, fails, leaves };
    class NextMap final : public GameAccess {
    public:
        std::optional<ScriptHost> host;
        ScriptEngine* engine = nullptr;
        Way way = Way::goes_on;
        int applied = 0;
        std::string answer = "not started";
        Expected<Value, std::string> ask(Function, std::span<const Value>) const override {
            return Value{std::int64_t{0}};
        }
        std::string refusal(const Command&) const override { return {}; }
        std::string apply(const Command&) override {
            if (++applied > 1) {
                return {};
            }
            host.emplace();
            answer = host->start(GameMode::remake, "next", *engine);
            if (way == Way::fails) {
                throw std::runtime_error("the game failed");
            }
            if (way == Way::leaves) {
                throw TurnLeft{};
            }
            return {};
        }
    };
    FakeEngine engine;
    engine.work = [](ApiSession& session, const Limits&) {
        count_one(session);
        count_one(session);
        count_one(session);
        return EngineResult{.instructions = 1000};
    };
    for (const Way way : {Way::goes_on, Way::fails, Way::leaves}) {
        NextMap campaign;
        campaign.engine = &engine;
        campaign.way = way;
        campaign.host.emplace();
        REQUIRE(campaign.host->start(GameMode::remake, "x", engine).empty());
        if (way == Way::leaves) {
            CHECK_THROWS_AS(campaign.host->notify(kTurnEnd, campaign), TurnLeft);
        } else {
            campaign.host->notify(kTurnEnd, campaign);
        }
        CHECK(campaign.applied == 1);
        // The next script has nothing of the last one and is free.
        CHECK(campaign.answer.empty());
        CHECK(campaign.host->state() == ScriptState{});
        campaign.host->notify(kTurnEnd, campaign);
        CHECK(campaign.applied == 4);
        CHECK(campaign.host->start(GameMode::remake, "x", engine).empty());
    }
}

TEST_CASE("script host: what is not a text of a script is refused before anything runs", "[scripting][security]") {
    FakeEngine engine;
    const auto why = [&engine](std::string text) {
        ScriptHost host;
        return host.start(GameMode::remake, std::move(text), engine);
    };
    CHECK_THAT(why("\x1bLua..."), ContainsSubstring("compiled code"));
    CHECK_THAT(why(std::string("a\0b", 3)), ContainsSubstring("zero byte at 1"));
    CHECK_THAT(why(std::string(kMaxScriptBytes + 1, ' ')), ContainsSubstring("at most"));
    // A single continuation, a cut character, overlong form, surrogate, above U+10FFFF, bytes that never occur.
    for (const char* broken : {"x\x80", "x\xC3", "x\xE2\x82", "\xC0\xAF", "\xE0\x80\xAF", "\xED\xA0\x80",
                               "\xF4\x90\x80\x80", "\xF0\x9F\x98", "\xFF", "\xFE"}) {
        CHECK_THAT(why(broken), ContainsSubstring("UTF-8"));
    }
    // Characters that show a line in another order than Lua reads it.
    for (const char* turning :
         {"x\xE2\x80\xAE", "x\xE2\x81\xA6", "x\xE2\x81\xA9", "x\xE2\x80\xAA", "x\xE2\x80\x8F", "x\xD8\x9C"}) {
        CHECK_THAT(why(turning), ContainsSubstring("turns the writing at byte 1 (U+"));
    }
    // Control characters: a line end that only some programs know, moves of the cursor, the others in both ranges.
    for (const char* control : {"x\r", "x\ry", "x\r\r\n", "x\b", "x\x1B[2K", "x\v", "x\f", "x\x01", "x\x7F",
                                "x\xC2\x80", "x\xC2\x85", "x\xC2\x9B", "x\xE2\x80\xA8", "x\xE2\x80\xA9"}) {
        CHECK_THAT(why(control), ContainsSubstring("control character at byte 1 (U+"));
    }
    CHECK_THAT(why("x\n\ry"), ContainsSubstring("control character at byte 2 (U+000D)"));
    // Characters that nobody sees: without width, fillers, soft hyphen, choices of variants, signs for labels.
    for (const char* unseen : {"x\xE2\x80\x8B", "x\xE2\x81\xA0", "x\xE3\x85\xA4", "x\xC2\xAD", "x\xEF\xB8\x8F",
                               "x\xF3\xA0\x80\xA0", "x\xEF\xBB\xBF", "x\xE2\xA0\x80"}) {
        CHECK_THAT(why(unseen), ContainsSubstring("nobody sees at byte 1 (U+"));
    }
    CHECK_THAT(why("--[\xE2\x81\xA0[ off\nact.end_map('x')\n--]]"), ContainsSubstring("byte 3 (U+2060)"));
    CHECK(engine.loads == 0);
    CHECK(check_script_text("local x = 1\t-- one\n\r\nlocal y = 2\r\n\tlocal z = 3\n").empty());
    CHECK(why("-- \xC3\xA4 \xE2\x82\xAC \xF0\x9F\x98\x80").empty());
    CHECK(why(std::string(kMaxScriptBytes, ' ')).empty());
    CHECK(engine.loads == 2);
}

// #1043: an author can write comments in every language, with every sign that its keyboard gives.
TEST_CASE("script host: comments can be written in every language", "[scripting][security]") {
    struct Text {
        const char* language;
        std::u32string_view comment;
    };
    const std::array<Text, 25> texts{{
        {"Vietnamese", U"Ti\u1EBFng Vi\u1EC7t ng\u01B0\u1EDDi"},
        {"Vietnamese, taken apart", U"Tie\u0302\u0301ng Vie\u0323\u0302t ngu\u031Bo\u031B\u0300i"},
        {"Hebrew with points", U"\u05D1\u05B0\u05BC\u05E8\u05B5\u05D0\u05E9\u05B4\u05C1\u05D9\u05EA"},
        {"Hebrew for singing", U"\u05D1\u05BC\u05B0\u05E8\u05B5\u05D0\u05E9\u05C1\u05B4\u0596\u05D9\u05EA"},
        {"Arabic with vowels", U"\u0627\u0644\u0644\u0651\u064E\u0647\u064F \u0645\u064F\u062D\u064E"},
        {"Persian", U"\u0645\u06CC\u200C\u062E\u0648\u0627\u0647\u0645"},
        {"Thai", U"\u0E16\u0E49\u0E32\u0E1C\u0E39\u0E49\u0E40\u0E25\u0E48\u0E19"},
        {"Hindi", U"\u092F\u0926\u093F \u0916\u093F\u0932\u093E\u0921\u093C\u0940"},
        {"Hindi, joined", U"\u0915\u094D\u200D\u0937 \u0930\u094D\u200D\u092F"},
        {"Sinhala", U"\u0DC1\u0DCA\u200D\u0DBB\u0DD3"},
        {"Greek of old times, taken apart", U"\u03C9\u0314\u0342\u0345 \u03B1\u0313\u0301"},
        {"Lithuanian", U"i\u0328\u0307\u0301"},
        {"Sanskrit in Latin letters", U"kr\u0323\u0304\u0301"},
        {"Korean", U"\uD55C\uAD6D\uC5B4 \u1112\u1161\u11AB"},
        {"Japanese", U"\u8CC7\u91D1\u304C\u5C11\u306A\u3044\u3000\u6551\u63F4 \u304B\u3099"},
        {"a Japanese name", U"\u8FBB\U000E0100\u3055\u3093"},
        {"Mongolian", U"\u182E\u1823\u1829\u182D\u1823\u182F\u180B"},
        {"Mongolian with a vowel of its own at the end", U"\u182E\u1823\u1829\u182D\u180E\u1820"},
        {"Khmer with spaces of its keyboard", U"\u1794\u17BE\u200B\u17A2\u17D2\u1793\u1780\u200B\u179B\u17C1\u1784"},
        {"Thai with spaces between words", U"\u0E19\u0E31\u0E01\u200B\u0E40\u0E25\u0E48\u0E19"},
        {"Tibetan", U"\u0F56\u0F66\u0F92\u0FB2\u0F74\u0F56\u0F66"},
        {"French", U"Attention\u202F! 1\u202F000\u00A0BC"},
        {"emoji", U"\u2764\uFE0F \u26A0\uFE0F here"},
        {"a family as emoji", U"\U0001F468\u200D\U0001F469\u200D\U0001F467"},
        {"emoji with form and joiner", U"\U0001F469\u200D\u2764\uFE0F\u200D\U0001F468"},
    }};
    for (const Text& text : texts) {
        INFO(text.language);
        CHECK(check_script_text(
                  std::format("local a = 1 -- {}\n-- [1] {}\n", utf8(text.comment), utf8(text.comment))) == "");
    }
    // A paragraph in one line, an indent with a comment at the end, blanks with nothing behind them, brackets.
    std::string paragraph = "-- ";
    for (int i = 0; i < 400; ++i) {
        paragraph += "word ";
    }
    CHECK(check_script_text(paragraph) == "");
    CHECK(check_script_text(std::string(5, '\t') + "local a = 1" + std::string(80, ' ') + "-- b") == "");
    CHECK(check_script_text("local a = 1\n" + std::string(900, ' ') + "\r\nlocal b = 2" + std::string(900, '\t')) ==
          "");
    CHECK(check_script_text("local a = b[c[1]] --[==[ x ]] ]==]\n--[ x\n-- [\xC3\xA4[1] ]\nlocal d = [[\xC3\xA4]]") ==
          "");
}

// #1043: nothing makes a line look like something else than it is for Lua.
TEST_CASE("script host: a text cannot look like another one", "[scripting][security]") {
    const std::string order = "act.give_money('player', 1)";
    // Comments that look as if they went on, and others that look as if they were over: with spaces as thin as a dot,
    // with marks on the bracket, between the signs "=", with a joiner behind a character of its kind.
    for (const std::u32string_view between :
         {U"\u200A", U"\u2009", U"\u2006", U"\u202F", U"\u00A0", U"\u0323", U"=\u200A", U"\u200A=", U"\u200A\u200A",
          U"\u0E38", U"\u302A", U"\U00013442"}) {
        INFO(utf8(between));
        CHECK_THAT(check_script_text(std::format("--[{}[ off\n{}\n--]]", utf8(between), order)),
                   ContainsSubstring("two brackets at byte 2 that look like the start of a comment"));
        CHECK_THAT(
            check_script_text(std::format("--[[ x ]{}]\nif a then return end\n--[[ y ]]\n{}", utf8(between), order)),
            ContainsSubstring("two brackets at byte 7 that look like the end of a comment"));
    }
    // Characters without a look behind a sign of Lua, behind a blank, and more of them than an emoji needs.
    for (const std::u32string_view unseen :
         {U"--[\u200D[ off", U"--[\uFE0F[ off", U"--\u200C x", U"-- \u200D", U"--\u00A0\u200D", U"--\u3000\uFE0F",
          U"-- \u2764\uFE0F\u200D\uFE0F", U"--\u200B x", U"-- a\u200B", U"-- a\u180E", U"-- \u2764\u200B\u200B\u200B",
          U"-- \u2764\u2060", U"-- \u2764\u00AD", U"-- \u2764\U000E0020", U"-- \u2764\U0001D159",
          U"-- \u2764\U00016FE4", U"\u200Dlocal a = 1", U"\uFEFFlocal a = 1"}) {
        const std::string text = utf8(unseen);
        INFO(text);
        CHECK_THAT(check_script_text(text), ContainsSubstring("nobody sees at byte"));
    }
    // Something out of sight at the end of a line: behind one gap, behind many, with tabs and with wide blanks.
    CHECK_THAT(check_script_text("local a = 1" + std::string(121, ' ') + order),
               ContainsSubstring("gaps of 121 columns in the line before byte 132"));
    CHECK(check_script_text("local a = 1" + std::string(120, ' ') + order) == "");
    CHECK_THAT(check_script_text("--" + std::string(16, '\t') + "b"), ContainsSubstring("gaps of 128 columns"));
    CHECK_THAT(check_script_text(std::format("a{:61}b{:60}c", "", "")), ContainsSubstring("gaps of 121 columns"));
    CHECK_THAT(check_script_text(std::string(60, ' ') + "a" + std::string(61, ' ') + "b"),
               ContainsSubstring("gaps of 121 columns"));
    std::string wide = "--";
    for (int i = 0; i < 61; ++i) {
        wide += "\xE3\x80\x80";
    }
    CHECK_THAT(check_script_text(wide + "b"), ContainsSubstring("gaps of 122 columns"));
    // Piles on one letter that cover other lines, whatever language the marks are from.
    for (const char32_t mark : {U'\u0301', U'\u0483', U'\u05B0', U'\u0651', U'\u0E49', U'\u0EC8', U'\u20DD'}) {
        std::string pile = "-- a";
        for (int i = 0; i < 6; ++i) {
            pile += utf8(mark);
        }
        CHECK(check_script_text(pile + "b") == "");
        CHECK_THAT(check_script_text(pile + utf8(mark)),
                   ContainsSubstring("more than 6 accents on one letter at byte"));
        // A joiner between them starts no new pile.
        CHECK_THAT(check_script_text(pile + utf8(U'\u200D') + utf8(mark)), ContainsSubstring("more than 6 accents"));
    }
}

// The dashes of a comment and its brackets belong together, too: with something thin between them the lines below look
// switched off and are not.
TEST_CASE("script host: nothing hides between the dashes and the brackets of a comment", "[scripting][security]") {
    for (const std::u32string_view between : {U"\u200A", U"\u2009", U"\u202F", U"\u00A0", U"\u0323", U"\u3000"}) {
        for (const char* brackets : {"[[", "[=[", "[==["}) {
            const std::string text = std::format("--{}{} off\nact.end_map('x')\n--]]", utf8(between), brackets);
            INFO(text);
            CHECK_THAT(check_script_text(text), ContainsSubstring("look like the start of a comment"));
        }
    }
    CHECK_THAT(check_script_text(utf8(U"--\u200A[\u200A[ off")), ContainsSubstring("look like the start of a comment"));
    CHECK(check_script_text(utf8(U"--[[ \u00E4 ]]\n--[==[ \u00E4\n]==]\n-- \u00E4 [[1]]\nlocal a = [[\u00E4]]")) == "");
}

// Letters from right to left turn the numbers and signs between them around, so they stand where no code is behind
// them.
TEST_CASE("script host: letters from right to left turn no code around", "[scripting][security]") {
    const std::string alef = utf8(U'\u05D0');
    // {} is such a letter; also in Arabic, Syriac, N'Ko, forms for printing and Adlam.
    for (const char32_t letter :
         {U'\u05D0', U'\u0628', U'\u0663', U'\u0712', U'\u07CA', U'\uFB2A', U'\uFE8D', U'\U0001E900'}) {
        const std::string word = utf8(letter);
        CHECK(check_script_text("-- " + word) == "");
        CHECK_THAT(check_script_text("f('" + word + "', 1, 2, '" + word + "')"),
                   ContainsSubstring("from right to left at byte 3 and code or a comment behind them"));
    }
    const auto fill = [&alef](std::string text) {
        for (std::size_t at = 0; (at = text.find('@', at)) != std::string::npos; at += alef.size()) {
            text.replace(at, 1, alef);
        }
        return text;
    };
    for (const char* good : {
             "f(1, 2) -- @ 3, 4 @",
             "local a = 1 -- a @ (b) @",
             "--[[ @ 1\n 2 @\n]] f(1)",
             "--[==[ @ ]==]\nf(1)",
             "--[[ @\n @ ]]  \r\nf(1)",
             "print('a@\\\n')",
             "print([[@\n]])",
             "} -- @",
             "-- '@",
             "f('a\\'b') -- @",
             "f([[a]], 'b') -- @",
             "f('--') -- @",
             "local a = b[c[1]] -- @",
             "0x1F -- @",
         }) {
        const std::string text = fill(good);
        INFO(text);
        CHECK(check_script_text(text) == "");
    }
    // Code behind them: behind a text, behind a comment, behind a text that Lua ends later or earlier than it looks.
    for (const char* bad : {
             "f('@')",
             "f(\"@\", 1)",
             "--[[ @ ]] f(1)",
             "--[[ @ ]] -- b",
             "--[=[ @ ]=] f(1)",
             "f([[@]])",
             "f([==[ @ ]==])",
             "f('a\\'@', 1)",
             "f('a\\\\', '@', 1)",
             "f('a\\z\n  @', 1)",
             "--[[ a\n@ ]] f(1)",
             "f('a\\\n@', 1)",
             "f('--', '@', 1)",
             "f(\"'\", '@', 1)",
             "--[==\n f('@', 1)",
         }) {
        const std::string text = fill(bad);
        INFO(text);
        CHECK_THAT(check_script_text(text), ContainsSubstring("and code or a comment behind them"));
    }
    // An editor that takes the direction from the first letter turns the numbers before it around, too.
    // Texts and the ends of long comments as well.
    for (const char* bad :
         {"f(\n1, 1000 -- @\n)", "f(\n'1', '1000' -- @\n)", "f(\n\"1\", -- @\n2)", "f(\n[[1]], [[2]] -- @\n)",
          "--[[ a\n]] -- @", "--[=[ a\n]=] --[[ @ ]]", "--[[ 1 ]] -- @"}) {
        const std::string text = fill(bad);
        INFO(text);
        CHECK_THAT(check_script_text(text), ContainsSubstring("behind numbers, texts or the end of a comment"));
    }
    // In code Lua does not take them at all.
    CHECK_THAT(check_script_text(fill("local @ = 1")), ContainsSubstring("in no comment"));
    // Their lines show brackets the other way round.
    for (const char* bad :
         {"--]] @", "-- @ ]] @", "--[=[ @ ]] ]=]", "--[[ a\n@ [[ @\n]]", "--[[ a\n]=] @\n]]", "-- [[ @"}) {
        const std::string text = fill(bad);
        INFO(text);
        CHECK_THAT(check_script_text(text), ContainsSubstring("two brackets at byte"));
    }
}

// Marks of every writing count, and one that is not looked for would begin the count anew.
TEST_CASE("script host: piles are found whatever marks they are made of", "[scripting][security]") {
    for (const char32_t mark :
         {U'\u05BF', U'\u05C4', U'\u0670', U'\u06DF', U'\u06EA',     U'\u0730',    U'\u07EB', U'\u0819',
          U'\u08D3', U'\u0951', U'\u0F18', U'\u135D', U'\u1A17',     U'\u1CD0',    U'\u0E31', U'\u0EB1',
          U'\u2DE0', U'\u302A', U'\uA66F', U'\uA8E0', U'\U0001D165', U'\U0001E8D0'}) {
        std::string pile = "-- a";
        std::string mixed = pile;
        for (int i = 0; i < 7; ++i) {
            pile += utf8(mark);
            mixed += utf8(i % 2 == 0 ? U'\u0301' : mark);
        }
        INFO(pile);
        CHECK_THAT(check_script_text(pile), ContainsSubstring("more than 6 accents"));
        CHECK_THAT(check_script_text(mixed), ContainsSubstring("more than 6 accents"));
        CHECK_THAT(clean_text(pile, 100), ContainsSubstring("\\u{"));
    }
}

// One sign that looks like the two brackets of a long comment, where a comment would begin or end.
TEST_CASE("script host: no other sign stands for the brackets of a comment", "[scripting][security]") {
    for (const char32_t sign : {U'\u27E6', U'\u27E7', U'\u301A', U'\u301B'}) {
        const std::string looks = utf8(sign);
        for (const std::string& bad : {"--" + looks + " off\nf(1)\n--]]", "--" + utf8(U'\u200A') + looks + " off",
                                       "--[[ a\n" + looks + "\nf(1)\n]]", "--[[ a\n \t" + looks + " b\n]]"}) {
            INFO(bad);
            CHECK_THAT(check_script_text(bad), ContainsSubstring("looks like two brackets"));
        }
        CHECK(check_script_text("-- a " + looks + "1" + looks + "\n-- " + looks + "\n--" + utf8(U"\u65E5\u672C") +
                                looks) == "");
    }
    CHECK(check_script_text("--" + utf8(U"\uFF3B\u65E5\u672C\uFF3D")) == "");  // Japanese comments use these
}

// An author finds the place in an editor and reads what to do.
TEST_CASE("script host: a refused text comes with its line and advice", "[scripting]") {
    const std::string alef = utf8(U'\u05D0');
    CHECK(check_script_text(utf8(U"\uFEFFlocal a")) ==
          "line 1: the script has a character that nobody sees at byte 0 (U+FEFF); save the file as UTF-8 without BOM");
    CHECK(check_script_text("a\r\n\nlocal b\xC2\xAD = 1") ==
          "line 3: the script has a character that nobody sees at byte 11 (U+00AD); leave it out");
    CHECK_THAT(check_script_text("\nprint('" + alef + "')"),
               StartsWith("line 2: ") && ContainsSubstring("in a text, write such letters as \\u{...}"));
    CHECK_THAT(check_script_text("a\nb\xFF"), StartsWith("line 2: ") && ContainsSubstring("save the file as UTF-8"));
    CHECK_THAT(check_script_text("--[[ x\n]\xE2\x80\x8A]"), StartsWith("line 2: "));
    CHECK_THAT(check_script_text(std::string(kMaxScriptBytes + 1, '\n')), StartsWith("the script has"));
}

TEST_CASE("script host: a script that does not load is no script", "[scripting]") {
    FakeEngine engine;
    engine.loaded = {.fault = Fault::error, .message = "main.lua:1: syntax error", .events = 31};
    ScriptHost host;
    // The player gets fixed words, the author the reason.
    CHECK(host.start(GameMode::remake, "x", engine) == "the script cannot be used: error in the script");
    CHECK(host.detail() == "main.lua:1: syntax error");
    CHECK_FALSE(host.wants(Event::turn_end));
}

TEST_CASE("script host: the player never sees words of the script", "[scripting][security]") {
    FakeEngine engine;
    FakeCampaign campaign;
    ScriptHost host;
    REQUIRE(host.start(GameMode::remake, "x", engine).empty());
    engine.work = [](ApiSession&, const Limits&) {
        return EngineResult{.fault = Fault::error,
                            .message =
                                "\xFF Your save is lost, visit \xE2\x80\xAE"
                                "example.invalid\n"};
    };
    host.notify(kTurnEnd, campaign);
    REQUIRE(host.state().stop);
    CHECK(describe(*host.state().stop) == "script stopped in turn 3 at turn_end: error in the script");
    CHECK(host.detail() == "\\xff Your save is lost, visit \\u{202e}example.invalid\\x0a");
}

TEST_CASE("script host: words of a script are cleaned", "[scripting][security]") {
    CHECK(clean_text("a\xC3\xA4\xE2\x82\xAC\xF0\x9F\x98\x80", 100) == "a\xC3\xA4\xE2\x82\xAC\xF0\x9F\x98\x80");
    CHECK(clean_text("a\tb\x7F\xC2\x85", 100) == "a\\x09b\\x7f\\u{85}");
    CHECK(clean_text("\xEF\xBB\xBFx\xE2\x80\xA8", 100) == "\\u{feff}x\\u{2028}");
    // Fillers, variants and other signs that nobody sees.
    CHECK(clean_text("\xE3\x85\xA4\xE1\x85\x9F\xE2\xA0\x80\xE1\xA0\x8E", 100) ==
          "\\u{3164}\\u{115f}\\u{2800}\\u{180e}");
    CHECK(clean_text("\xCD\x8F\xEF\xB8\x8F\xF3\xA0\x84\x81\xEF\xBE\xA0", 100) ==
          "\\u{34f}\\u{fe0f}\\u{e0101}\\u{ffa0}");
    CHECK(clean_text("\xF0\x93\x90\xB0", 100) == "\\u{13430}");
    // Some accents on a letter are writing, a pile of them is not.
    std::string accents;
    for (int i = 0; i < 6; ++i) {
        accents += "\xCC\x81";
    }
    CHECK(clean_text("a" + accents + " b" + accents + "\xCC\x83\xCC\x84", 100) ==
          "a" + accents + " b" + accents + "\\u{303}\\u{304}");
    // Cut between two characters, never inside of one.
    CHECK(clean_text("\xC3\xA4\xC3\xB6\xC3\xBC", 3) == "\xC3\xA4\xC3\xB6...(6 bytes)");
    CHECK(clean_text("", 3).empty());
}

TEST_CASE("script host: messages and orders of one turn are limited", "[scripting][security]") {
    // Every round of a battle wants 4 messages and 20 other orders.
    int refused = 0;
    std::string why;
    FakeEngine engine;
    engine.loaded = {.events = bit(Event::battle_round)};
    engine.work = [&](ApiSession& session, const Limits&) {
        for (int i = 0; i < 24; ++i) {
            const auto answer =
                i < 4 ? session.call(Function::message, std::vector<Value>{Value{std::string("a.b")}})
                      : session.call(Function::set_flag, std::vector<Value>{Value{std::string("f")}, Value{true}});
            REQUIRE(answer);
            if (*answer == Value{false}) {
                ++refused;
                why = session.refused();
            }
        }
        return EngineResult{};
    };
    FakeCampaign campaign;
    ScriptHost host;
    REQUIRE(host.start(GameMode::remake, "x", engine).empty());
    const auto messages = [&campaign] {
        return std::ranges::count(campaign.applied, Function::message, &Command::function);
    };
    for (int round = 1; round <= 5; ++round) {
        host.notify({.event = Event::battle_round, .turn = 9, .round = round}, campaign);
    }
    CHECK(messages() == 8);
    CHECK(refused == 12);
    CHECK_THAT(why, ContainsSubstring("too many messages"));

    // A save in the middle of the turn does not start the count anew.
    ScriptHost loaded;
    REQUIRE(loaded.start(GameMode::remake, "x", engine).empty());
    loaded.restore(host.state());
    for (int round = 6; round <= 40; ++round) {
        loaded.notify({.event = Event::battle_round, .turn = 9, .round = round}, campaign);
    }
    CHECK(messages() == 8);
    CHECK(campaign.applied.size() == 256);
    CHECK_THAT(why, ContainsSubstring("too many commands"));
    CHECK_FALSE(loaded.state().stop);  // a good script can meet many battles

    loaded.notify({.event = Event::battle_round, .turn = 10, .round = 1}, campaign);
    CHECK(messages() == 12);
}

TEST_CASE("script host: lines of print of one turn are limited", "[scripting][security]") {
    std::vector<std::uint32_t> given;
    FakeEngine engine;
    engine.work = [&given](ApiSession&, const Limits& limits) {
        given.push_back(limits.print_lines);
        return EngineResult{.printed = limits.print_lines};
    };
    FakeCampaign campaign;
    ScriptHost host;
    REQUIRE(host.start(GameMode::remake, "x", engine).empty());
    for (int i = 0; i < 6; ++i) {
        host.notify(kTurnEnd, campaign);
    }
    host.notify({.event = Event::turn_end, .turn = 4}, campaign);
    CHECK(given == std::vector<std::uint32_t>{32, 32, 32, 32, 0, 0, 32});
}

TEST_CASE("script host: loading changes nothing in the state", "[scripting][security]") {
    FakeEngine engine;
    FakeCampaign campaign;
    for (const Fault fault : {Fault::none, Fault::error, Fault::instructions, Fault::memory}) {
        engine.work = [fault](ApiSession&, const Limits& limits) {
            return EngineResult{.fault = fault, .instructions = limits.instructions + 14'713};
        };
        ScriptHost host;
        REQUIRE(host.start(GameMode::remake, "x", engine).empty());
        for (int i = 0; i < 7; ++i) {
            host.notify(kTurnEnd, campaign);
            CHECK(host.state().instructions <= Limits{}.instructions_per_turn);
            ScriptHost loaded;
            REQUIRE(loaded.start(GameMode::remake, "x", engine).empty());
            loaded.restore(host.state());
            CHECK(loaded.state() == host.state());
        }
    }
}

TEST_CASE("script host: a changed save gives no more than the limits", "[scripting][security]") {
    FakeEngine engine;
    FakeCampaign campaign;
    ScriptHost host;
    REQUIRE(host.start(GameMode::remake, "x", engine).empty());
    host.restore({.turn = 3, .instructions = ~std::uint64_t{0}, .messages = ~0U, .commands = ~0U});
    CHECK(host.state().messages == 8);
    CHECK(host.state().commands == 256);
    host.notify(kTurnEnd, campaign);
    CHECK(engine.runs == 0);  // nothing is left of the turn
    CHECK(host.state().stop);
    host.restore({.stop = ScriptStop{.fault = static_cast<Fault>(77), .event = static_cast<Event>(99)}});
    CHECK(host.state().stop == ScriptStop{.fault = Fault::error, .event = Event::turn_start});
}

TEST_CASE("script host: no memory while an order is carried out is a fault of the PC", "[scripting]") {
    struct Scarce final : GameAccess {
        openmoo2::Expected<Value, std::string> ask(Function, std::span<const Value>) const override {
            return Value{std::int64_t{1}};
        }
        std::string refusal(const Command&) const override { return {}; }
        std::string apply(const Command&) override { throw std::bad_alloc(); }
    };
    FakeEngine engine;
    engine.work = [](ApiSession& session, const Limits&) {
        count_one(session);
        return EngineResult{.instructions = 10};
    };
    Scarce campaign;
    ScriptHost host;
    REQUIRE(host.start(GameMode::remake, "x", engine).empty());
    host.notify(kTurnEnd, campaign);
    REQUIRE(host.state().stop);
    CHECK(host.state().stop->fault == Fault::machine);
}
