// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Scripts of mods in a new game from made-up names with the real rules, for the tests (#2801, #2802): the mod, the game
// and its turns, which end without the steps of the turn itself.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../new_game_input.hpp"
#include "mod_support.hpp"
#include "openmoo2/mods/script.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/turn_state.hpp"

namespace script_play {

using namespace openmoo2;

inline constexpr int kTreasury = 0x32;
inline constexpr std::string_view kVariables =
    R"("variables": [{"id": "debt", "type": "counter", "max": 50, "each_empire": true}, {"id": "seen", "type": "flag"},
{"id": "count", "type": "counter", "min": -5, "max": 1000, "start": 3}])";

inline test::ModFiles scripted(const std::string& script, const std::string& id = "test.script",
                               const std::string& more = std::string{kVariables}) {
    test::ModFiles files = test::mod_files(id, "", more);
    std::erase_if(files, [](const auto& f) { return f.first == "rules/numbers.json"; });
    for (auto& [name, text] : files) {
        if (name == "text/en.json") {
            text = std::format(R"({{"title": "Title of {}", "hello": "Hello from {}", "loan": "A loan"}})", id, id);
        }
    }
    files.emplace_back("script/main.lua", script);
    return files;
}

inline std::shared_ptr<const mods::Mod> mod_of(const std::string& script, const std::string& id = "test.script",
                                               const std::string& more = std::string{kVariables}) {
    const mods::ReadMod read = test::read_mod(scripted(script, id, more));
    if (!read.mod) {
        INFO((read.problems.empty() ? std::string{} : read.problems.front().sentence(Language::english)));
        REQUIRE(read.mod);
    }
    return read.mod;
}

inline std::string mistake(const mods::ReadMod& read) {
    REQUIRE_FALSE(read.mod);
    REQUIRE_FALSE(read.problems.empty());
    return read.problems.front().sentence(Language::english);
}

inline const sim::TurnRules& rules() {
    static const sim::TurnRules made = [] {
        auto read = sim::TurnRules::from_rule_file(*test::shipped_rules().numbers);
        REQUIRE(read.has_value());
        return std::move(*read);
    }();
    return made;
}
inline const sim::TurnState& new_game() {
    static const sim::TurnState made = [] {
        const auto save = save::build_new_game_save(test::make_input(3, 0, 1, 1207), "new");
        REQUIRE(save.has_value());
        auto state = save::to_turn_state(*save, "new");
        REQUIRE(state.has_value());
        return std::move(*state);
    }();
    return made;
}

// A game with these scripts; a turn is ended without the rules of the turn itself.
struct Played {
    explicit Played(const std::vector<std::shared_ptr<const mods::Mod>>& mods) : scripts(mods::scripts_of(mods)) {}
    explicit Played(const std::string& script) : Played(std::vector{mod_of(script)}) {}

    mods::ScriptsStep begin() { return kept(mods::run_scripts(scripts, game, rules(), GameMode::remake, true)); }
    mods::ScriptsStep turn() {
        ++game.stardate;
        return kept(mods::run_scripts(scripts, game, rules(), GameMode::remake));
    }
    [[nodiscard]] std::int64_t money(int empire) const {
        return static_cast<std::int32_t>(game.players.u32(empire, kTreasury));
    }
    void set_money(int empire, std::int32_t amount) {
        game.players.w32(empire, kTreasury, static_cast<std::uint32_t>(amount));
    }
    [[nodiscard]] std::int64_t value(std::string_view id, std::size_t script = 0) const {
        const auto& all = scripts.at(script).mod->variables;
        const auto at = std::ranges::find(all, id, &mods::ScriptVariable::id);
        REQUIRE(at != all.end());
        return scripts.at(script).values.at(static_cast<std::size_t>(at - all.begin()));
    }
    [[nodiscard]] bool stopped(std::size_t script = 0) const {
        return scripts.at(script).end == mods::ScriptEnd::fault;
    }

    mods::GameScripts scripts;
    sim::TurnState game = new_game();

private:
    static mods::ScriptsStep kept(mods::ScriptsStep step) {
        CHECK(step.machine_fault.empty());
        return step;
    }
};

inline std::string on_end(const std::string& body) {
    return "on('turn_end', function(event) " + body + " end)";
}

inline bool same_game(const sim::TurnState& a, const sim::TurnState& b) {
    const auto same = [](const sim::RecordTable& x, const sim::RecordTable& y) {
        return std::ranges::equal(x.bytes(), y.bytes()) && x.marks() == y.marks();
    };
    return same(a.players, b.players) && same(a.colonies, b.colonies) && same(a.planets, b.planets) &&
           same(a.stars, b.stars) && same(a.leaders, b.leaders) && same(a.ships, b.ships) &&
           a.rng.seed() == b.rng.seed();
}

inline mods::ReadScripts again(const mods::GameScripts& scripts) {
    return mods::read_scripts(mods::script_files(scripts), mods::script_lines(scripts), *test::shipped_rules().numbers,
                              test::shipped_limits());
}

}  // namespace script_play
