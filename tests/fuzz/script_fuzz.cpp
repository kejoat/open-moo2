// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target for the scripts of a campaign (#159): arbitrary bytes must never crash or hit undefined behaviour.
// Every input is cleaned as words for the log, checked as the text of a script, and played for two turns of a made-up
// campaign, once in one go and once saved and loaded before every event; both must give the same orders and state.
// Lua itself is built without sanitizers here; tests/scripting/review has a fuzzer that watches it, too.
// Seeds: small scripts of our own (tests/fuzz/script-seeds).
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "../scripting/fake_campaign.hpp"
#include "openmoo2/scripting/lua_engine.hpp"
#include "openmoo2/scripting/script_host.hpp"

namespace {

using namespace openmoo2;
using namespace openmoo2::scripting;

// What a game knows after two turns.
struct Story {
    std::vector<Command> commands;
    std::vector<ScriptState> states;
    bool operator==(const Story&) const = default;
};

// Plays two turns with every kind of event; `load`: the game is saved and loaded before each of them.
Story play(std::string_view text, ScriptEngine& engine, bool load) {
    const Limits limits{.instructions = 60'000, .instructions_per_turn = 250'000, .memory = std::size_t{1} << 20U};
    Story story;
    test::FakeCampaign campaign;
    auto host = std::make_unique<ScriptHost>();
    if (!host->start(GameMode::remake, std::string(text), engine, limits).empty()) {
        return story;
    }
    for (std::int64_t turn = 1; turn <= 2; ++turn) {
        for (std::size_t kind = 0; kind < kEventCount; ++kind) {
            if (load) {
                const ScriptState saved = host->state();
                host = std::make_unique<ScriptHost>();
                if (!host->start(GameMode::remake, std::string(text), engine, limits).empty()) {
                    __builtin_trap();  // it started before
                }
                host->restore(saved);
            }
            host->notify({.event = static_cast<Event>(kind),
                          .turn = turn,
                          .place = "home",
                          .attacker = "player",
                          .defender = "rival",
                          .round = 1,
                          .goal = "win"},
                         campaign);
            story.states.push_back(host->state());
        }
    }
    story.commands = campaign.applied;
    return story;
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    static const std::unique_ptr<ScriptEngine> engine = make_lua_engine();
    const std::string_view text(reinterpret_cast<const char*>(data), size);
    // Words that are clean stay as they are.
    const std::string clean = clean_text(text, size);
    if (clean_text(clean, clean.size()) != clean) {
        __builtin_trap();
    }
    if (!check_script_text(text).empty()) {
        return 0;
    }
    if (!(play(text, *engine, false) == play(text, *engine, true))) {
        __builtin_trap();
    }
    return 0;
}
