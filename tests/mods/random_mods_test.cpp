// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Mods of strangers in play (#158, docs/design/mods.md section 13): whatever numbers the limits of the tables allow,
// one at a time or fifty, a game with them begins or is refused, and its turns end. Made-up names, no game data. The
// short test runs always; the long one is hidden and takes another range of games with every --rng-seed.
#include <algorithm>
#include <catch2/catch_get_random_seed.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <iterator>
#include <random>
#include <string>
#include <vector>

#include "../new_game_input.hpp"
#include "mod_support.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/core/rule_changes.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;

namespace {

// What became of the games.
struct Tally {
    int refused = 0;  // by the readers of the tables or by the start of a game
    int played = 0;
    int stopped = 0;  // a turn said that it cannot go on, and why
};

// Numbers of a mod nobody would write, but which each table allows.
RuleChangeLines random_numbers(std::mt19937& rng) {
    const RuleFile& base = *test::shipped_rules().numbers;
    RuleFile changed = base;
    const std::size_t count = 1 + rng() % (rng() % 3 == 0 ? 50 : 4);
    for (std::size_t n = 0; n < count; ++n) {
        const auto& [name, limit] = *std::next(test::shipped_limits().begin(),
                                               static_cast<std::ptrdiff_t>(rng() % test::shipped_limits().size()));
        auto& values = changed.tables.at(name).values;
        std::int32_t& v = values[rng() % values.size()];
        const std::int64_t low = limit.lowest, high = limit.highest;
        switch (rng() % 6) {
            case 0:
                v = limit.lowest;
                break;
            case 1:
                v = limit.highest;
                break;
            case 2:
                v = static_cast<std::int32_t>(std::clamp<std::int64_t>(0, low, high));
                break;
            case 3:
                v = static_cast<std::int32_t>(
                    std::clamp<std::int64_t>(std::int64_t{v} * static_cast<std::int64_t>(rng() % 9) / 2, low, high));
                break;
            default:
                v = static_cast<std::int32_t>(
                    low + static_cast<std::int64_t>(rng() % static_cast<std::uint64_t>(high - low + 1)));
                break;
        }
    }
    return RuleChangeLines{rule_change_lines(base, changed)};
}

// One whole table at the lowest (even `which`) or highest value it allows.
RuleChangeLines table_at_a_limit(std::uint32_t which) {
    const RuleFile& base = *test::shipped_rules().numbers;
    const auto& [name, limit] = *std::next(test::shipped_limits().begin(), static_cast<std::ptrdiff_t>(which / 2));
    RuleFile changed = base;
    std::ranges::fill(changed.tables.at(name).values, which % 2 == 0 ? limit.lowest : limit.highest);
    return RuleChangeLines{rule_change_lines(base, changed)};
}

// One game with random options and settings, and random numbers when there are none: its start and so many turns.
void play(std::uint32_t seed, int turns, Tally& tally, RuleChangeLines numbers = {}) {
    std::mt19937 rng(seed);
    app::Session session;
    session.rules = std::make_shared<const content::GameRules>(test::shipped_rules());
    session.game_mode = save::SidecarMode::modern;
    session.new_game_mods.changes = numbers.empty() ? random_numbers(rng) : std::move(numbers);
    std::string text = "seed " + std::to_string(seed) + ":";
    for (const std::string& line : session.new_game_mods.changes.lines()) {
        text += " [" + line + "]";
    }
    INFO(text);
    if (!session.rules.fault(session.new_game_mods.changes).empty()) {
        ++tally.refused;
        return;
    }
    std::vector<std::string> options;
    for (const sim::RuleOptionDef& d : sim::rule_option_registry()) {
        if (rng() % 3 == 0) {
            options.emplace_back(d.id);
        }
    }
    if (const auto valid = sim::validate_rule_options(sim::rule_option_registry(), sim::RuleMode::remake, options)) {
        session.new_game_rule_options = *valid;
    }
    sim::NewGameSettings s;
    s.players = static_cast<std::uint8_t>(2 + rng() % 7);
    s.galaxy_size = static_cast<std::uint8_t>(rng() % 4);
    s.galaxy_age = static_cast<std::uint8_t>(rng() % 3);
    s.tech_level = static_cast<std::uint8_t>(rng() % 3);
    s.difficulty = static_cast<std::uint8_t>(rng() % 5);
    s.tactical_combat = rng() % 2 == 0;
    const auto rules = app::new_game_rules(session);
    if (!sim::player_count_error(rules->new_game, s.players).empty()) {
        ++tally.refused;
        return;
    }
    save::NewGameStateInput in = test::make_input(s, 7, test::plain_picks());  // names and pools
    const sim::HumanSetup human{.race = 5, .banner = 0};
    in.seed = seed;
    in.start = sim::new_game_start(rules->new_game, s, std::span{&human, 1}, seed, test::plain_picks());
    static const sim::GalaxyInputs inputs = test::synthetic_inputs();
    sim::GalaxySettings gs = sim::new_game_galaxy_settings(s, in.start, rules->leaders, seed);
    gs.options = rules->galaxy_options;
    const auto galaxy = sim::generate_galaxy(rules->galaxy, inputs, gs);
    if (!galaxy) {
        ++tally.refused;
        return;
    }
    in.galaxy = *galaxy;
    in.new_game = &rules->new_game;
    in.research = &rules->research;
    in.design = &rules->design;
    in.economy = &rules->economy;
    in.leaders = &rules->leaders;
    in.ai = &rules->ai;
    in.movement = &rules->movement;
    in.turn_small = &rules->small;
    in.diplomacy = &rules->diplomacy;
    auto game = save::build_new_game_save(in, "random mods");
    if (!game) {
        ++tally.refused;
        return;
    }
    session.sidecar = save::Sidecar{};
    session.sidecar->options = session.new_game_rule_options;
    session.sidecar->rule_changes = session.new_game_mods.changes;
    const auto play = app::play_rules(session);
    ++tally.played;
    for (int turn = 0; turn < turns; ++turn) {
        auto state = save::to_turn_state(*game, "random mods");
        REQUIRE(state.has_value());
        const sim::TurnReport report = sim::run_turn(*state, *play);
        if (!report.ok) {
            CHECK_FALSE(report.error.empty());
            ++tally.stopped;
            return;
        }
        INFO("turn " << turn);
        const auto error = save::apply_turn_state(*game, *state, "random mods");
        INFO((error ? error->message : std::string{}));
        REQUIRE_FALSE(error.has_value());
    }
}

}  // namespace

TEST_CASE("random mods: allowed numbers give a game whose turns end, or are refused", "[mods][turn]") {
    Tally tally;
    for (std::uint32_t seed = 1; seed <= 30; ++seed) {
        play(seed, 6, tally);
    }
    INFO(tally.played << " played, " << tally.refused << " refused, " << tally.stopped << " stopped");
    CHECK(tally.played >= 15);
}

// One range of games for each --rng-seed N: 25 games of 60 turns from N * 1000 on.
TEST_CASE("random mods: many games for a long time", "[.random-mods]") {
    Tally tally;
    for (std::uint32_t k = 0; k < 25; ++k) {
        play(Catch::getSeed() * 1000 + k, 60, tally);
    }
    WARN(tally.played << " played, " << tally.refused << " refused, " << tally.stopped << " stopped");
}

// Every table at its limits, one after the other: ten games of 60 turns for each --rng-seed N, from game N * 10 on.
TEST_CASE("random mods: each table at its limits", "[.limit-mods]") {
    Tally tally;
    for (std::uint32_t k = 0; k < 10; ++k) {
        if (const std::uint32_t which = Catch::getSeed() * 10 + k; which < 2 * test::shipped_limits().size()) {
            play(which + 1, 60, tally, table_at_a_limit(which));
        }
    }
    WARN(tally.played << " played, " << tally.refused << " refused, " << tally.stopped << " stopped");
}
