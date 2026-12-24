// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The room for scripts on a PC that has no memory for a moment (#984, #1041, #1042). A program of its own: the room is
// compiled into it with another realloc (tests/scripting/review/refuse_memory.hpp), which can refuse one request.
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <string>
#include <vector>

#include "../fake_campaign.hpp"
#include "openmoo2/scripting/lua_engine.hpp"

using namespace openmoo2::scripting;

namespace {

// Number of the request since the start of a run, and which of them get nothing.
std::uint64_t requests = 0;
std::uint64_t first_refused = 0;  // 0 = none
std::uint64_t refused_in_a_row = 0;

struct Outcome {
    bool ended = false;  // a fault, or no room at all; both stop the script
    std::uint64_t instructions = 0;
    std::vector<Command> commands{};
};

// One event of the script. `first` is the first request that is refused, 0 = none.
Outcome play(ScriptEngine& engine, const std::string& script, std::uint64_t first, std::uint64_t in_a_row) {
    const openmoo2::scripting::test::FakeCampaign campaign;
    ApiSession session(campaign);
    requests = 0;
    first_refused = first;
    refused_in_a_row = in_a_row;
    Outcome out;
    try {
        const EngineResult result = engine.run(script, {.event = Event::turn_end, .turn = 1}, session, Limits{});
        out = {
            .ended = result.fault != Fault::none, .instructions = result.instructions, .commands = session.commands()};
    } catch (const std::exception&) {
        out.ended = true;
    }
    first_refused = 0;
    return out;
}

// Makes tables, texts and a function whose variables need a larger stack, twice, and catches every error.
std::string script() {
    std::string variables = "a0";
    for (int i = 1; i < 180; ++i) {
        variables += ",a" + std::to_string(i);
    }
    return "local function large() local " + variables + " return 1 end " + R"lua(
        on('turn_end', function()
            local first, second, third, text, fourth  -- before the calls, so that both ask for the same memory
            first = pcall(large)
            second = pcall(large)
            third, text = pcall(string.rep, 'ab', 3000)
            fourth = pcall(function() local t = {} for i = 1, 60 do t[i] = {i, 'k' .. i} end end)
            act.set_flag('first', first)
            act.set_flag('second', second)
            act.set_flag('third', third and #text == 6000)
            act.set_flag('fourth', fourth)
        end))lua";
}

}  // namespace

// What room.cpp calls instead of realloc.
void* review_realloc(void* block, std::size_t size) {
    ++requests;
    if (first_refused != 0 && requests >= first_refused && requests < first_refused + refused_in_a_row) {
        return nullptr;
    }
    return std::realloc(block, size);  // NOLINT(*-no-malloc,*-owning-memory)
}

TEST_CASE("script room without memory: no other orders", "[scripting][room][review]") {
    const auto engine = make_lua_engine();
    const Outcome plain = play(*engine, script(), 0, 0);
    REQUIRE_FALSE(plain.ended);
    REQUIRE(plain.commands.size() == 4);
    const std::uint64_t total = requests;
    for (const std::uint64_t in_a_row : {1U, 2U, 3U}) {
        std::size_t others = 0;
        for (std::uint64_t first = 1; first <= total; ++first) {
            const Outcome out = play(*engine, script(), first, in_a_row);
            others += !out.ended && out.commands != plain.commands ? 1U : 0U;
        }
        INFO(in_a_row << " requests in a row, at each of " << total << " places");
        CHECK(others == 0);
    }
}

// Going on with the same orders is not enough: the count of instructions would be another one, and it is in the save.
TEST_CASE("script room without memory: the script ends", "[scripting][room][review]") {
    const auto engine = make_lua_engine();
    REQUIRE_FALSE(play(*engine, script(), 0, 0).ended);
    const std::uint64_t total = requests;
    std::size_t went_on = 0;
    for (std::uint64_t first = 1; first <= total; ++first) {
        went_on += play(*engine, script(), first, 1).ended ? 0U : 1U;
    }
    INFO("one request refused at each of " << total << " places");
    CHECK(went_on == 0);
}
