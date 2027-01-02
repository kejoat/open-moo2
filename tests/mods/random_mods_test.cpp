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
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "mod_games.hpp"

using namespace openmoo2;

namespace {

// What became of the games.
struct Tally {
    int refused = 0;  // by the readers of the tables or by the start of a game
    int played = 0;
    int stopped = 0;  // a turn said that it cannot go on, and why
    std::string why{};
};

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
    RuleChangeLines changes =
        numbers.empty() ? RuleChangeLines{rule_change_lines(*test::shipped_rules().numbers, test::random_numbers(rng))}
                        : std::move(numbers);
    std::string text = "seed " + std::to_string(seed) + ":";
    for (const std::string& line : changes.lines()) {
        text += " [" + line + "]";
    }
    INFO(text);
    std::vector<std::string> options;
    for (const sim::RuleOptionDef& d : sim::rule_option_registry()) {
        if (rng() % 3 == 0) {
            options.emplace_back(d.id);
        }
    }
    app::Session session =
        test::mod_session(std::make_shared<const content::GameRules>(test::shipped_rules()), options);
    session.new_game_mods.changes = std::move(changes);
    if (!session.rules.fault(session.new_game_mods.changes).empty()) {
        ++tally.refused;
        return;
    }
    sim::NewGameSettings s;
    s.players = static_cast<std::uint8_t>(2 + rng() % 7);
    s.galaxy_size = static_cast<std::uint8_t>(rng() % 4);
    s.galaxy_age = static_cast<std::uint8_t>(rng() % 3);
    s.tech_level = static_cast<std::uint8_t>(rng() % 3);
    s.difficulty = static_cast<std::uint8_t>(rng() % 5);
    s.tactical_combat = rng() % 2 == 0;
    auto game = test::begin_game(session, s, seed);
    if (!game) {
        ++tally.refused;
        return;
    }
    ++tally.played;
    if (std::string why; !test::play_turns(*game, *app::play_rules(session), turns, &why)) {
        ++tally.stopped;
        tally.why += "\nstopped by: " + why + "\n  " + text;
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
    WARN(tally.played << " played, " << tally.refused << " refused, " << tally.stopped << " stopped" << tally.why);
}

// Every table at its limits, one after the other: ten games of 60 turns for each --rng-seed N, from game N * 10 on.
TEST_CASE("random mods: each table at its limits", "[.limit-mods]") {
    Tally tally;
    for (std::uint32_t k = 0; k < 10; ++k) {
        if (const std::uint32_t which = Catch::getSeed() * 10 + k; which < 2 * test::shipped_limits().size()) {
            play(which + 1, 60, tally, table_at_a_limit(which));
        }
    }
    WARN(tally.played << " played, " << tally.refused << " refused, " << tally.stopped << " stopped" << tally.why);
}
