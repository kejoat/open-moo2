// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Race picks chosen again after technology #62 (issue #261, docs/re/new-game.md "Race picks chosen again"): what the
// screen offers, the odd ways of its clicks, the order and its text form. The comparison with the original's saves is
// the data-gated commands_parity_test.cpp.
#include "openmoo2/sim/picks_again.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/commands.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

// The classic rules from data/rules, loaded once.
const TurnRules& classic() {
    static const TurnRules rules = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        auto r = TurnRules::from_rule_file(*file);
        REQUIRE(r.has_value());
        return *r;
    }();
    return rules;
}
// The rules of the race picks.
const RaceRules& race_rules() {
    return classic().picks_again.race;
}

using Click = CustomRace::Click;
constexpr std::size_t kGrowth = 0, kFood = 1;
constexpr std::size_t kLightGravity = 0, kHeavyGravity = 1, kRichHome = 5, kMachineBody = 8, kRockEater = 9;

// The picks of a race as one text, to compare them.
std::string key(const CustomRace& race) {
    std::string out;
    for (const std::int8_t p : race.to_picks()) {
        out += static_cast<char>('a' + p);
    }
    return out;
}

}  // namespace

TEST_CASE("picks again: four more picks, the government and the home world stay", "[sim][race][picks-again]") {
    const RaceRules& r = race_rules();
    CustomRace owned;
    PicksAgain s{r, owned, true};
    CHECK(s.picks_left(r) == 14);
    CHECK(s.score_percent(r) == 240);
    for (std::size_t a = 4; a <= 7; ++a) {
        CHECK_FALSE(s.ability_open(r, a));
        CHECK(s.ability_look(r, a) == PickLook::disabled);
    }
    for (std::size_t g = 0; g < kStatGroups; ++g) {
        CHECK_FALSE(s.stat_open(r, g, 0));  // no new penalty
        CHECK(s.stat_open(r, g, 1));
    }
    CHECK_FALSE(s.ability_open(r, kLightGravity));
    CHECK(s.ability_open(r, kHeavyGravity));
    const PicksAgain before = s;
    CHECK(s.click_ability(r, kRichHome) == Click::done);
    CHECK(s.click_stat(r, kGrowth, 0) == Click::done);
    CHECK(s == before);
}

TEST_CASE("picks again: the original takes the price of an owned step from another line (#802, #859)",
          "[sim][race][picks-again]") {
    const RaceRules& r = race_rules();
    CustomRace owned;
    owned.stat[kGrowth] = 1;
    owned.stat[kFood] = 2;
    owned.stat[2] = 2;
    owned.stat[3] = 2;
    REQUIRE(owned.picks_left(r) + kPicksAgainBonus == 8);
    // One step more food: 7 less the 4 picks paid. The original reads the food line one choice of growth further on:
    // -3.
    CHECK(PicksAgain{r, owned, true}.stat_open(r, kFood, 2));
    CHECK_FALSE(PicksAgain{r, owned, false}.stat_open(r, kFood, 2));
    // The line after a group with the same choice gives the right price in both.
    CHECK(PicksAgain{r, owned, true}.stat_open(r, 3, 2));
    CHECK(PicksAgain{r, owned, false}.stat_open(r, 3, 2));
    // The first line is read with the government; the first government reads the byte before the table, a 0.
    CustomRace first;
    first.stat[kGrowth] = 2;
    first.government = 0;
    CustomRace wanted = first;
    wanted.stat[kGrowth] = 3;
    CHECK(picks_again_possible(r, first, wanted, true));
    CHECK(picks_again_possible(r, first, wanted, false));
    first.ability[13] = true;  // 8 picks less
    first.stat[5] = 2;
    wanted = first;
    wanted.stat[kGrowth] = 3;
    REQUIRE(first.picks_left(r) + kPicksAgainBonus >= 3);
    REQUIRE(first.picks_left(r) + kPicksAgainBonus < 6);
    CHECK(picks_again_possible(r, first, wanted, true));
    CHECK_FALSE(picks_again_possible(r, first, wanted, false));
}

TEST_CASE("picks again: a click takes, a second one falls back to the owned option", "[sim][race][picks-again]") {
    const RaceRules& r = race_rules();
    CustomRace owned;
    owned.stat[kGrowth] = 1;  // a penalty
    owned.stat[kFood] = 2;
    owned.ability[kLightGravity] = true;
    PicksAgain s{r, owned, true};
    const int left = s.picks_left(r);
    (void)s.click_stat(r, kGrowth, 0);
    CHECK(s.race().stat[kGrowth] == 0);  // the penalty is bought off
    CHECK(s.picks_left(r) < left);
    (void)s.click_stat(r, kGrowth, 1);
    CHECK(s.race().stat[kGrowth] == 2);
    (void)s.click_stat(r, kGrowth, 1);
    CHECK(s.race().stat[kGrowth] == 1);  // the penalty comes back
    (void)s.click_stat(r, kFood, 2);
    CHECK(s.race().stat[kFood] == 3);
    (void)s.click_stat(r, kFood, 2);
    CHECK(s.race().stat[kFood] == 2);
    // A penalty ability goes only with its opposite; it stays away when the opposite is dropped again.
    (void)s.click_ability(r, kLightGravity);
    CHECK(s.race().ability[kLightGravity]);
    (void)s.click_ability(r, kHeavyGravity);
    CHECK(s.race().ability[kHeavyGravity]);
    CHECK_FALSE(s.race().ability[kLightGravity]);
    (void)s.click_ability(r, kHeavyGravity);
    CHECK_FALSE(s.race().ability[kHeavyGravity]);
    CHECK_FALSE(s.race().ability[kLightGravity]);
}

TEST_CASE("picks again: a food click beside the rock-eater ability brings the owned food back",
          "[sim][race][picks-again]") {
    const RaceRules& r = race_rules();
    CustomRace owned;
    owned.stat[kGrowth] = 1;  // the picks for the rock-eater ability
    owned.stat[kFood] = 2;
    owned.ability[kMachineBody] = true;
    PicksAgain s{r, owned, true};
    (void)s.click_ability(r, kRockEater);
    CHECK(s.race().ability[kRockEater]);
    CHECK_FALSE(s.race().ability[kMachineBody]);
    CHECK(s.race().stat[kFood] == 0);
    CHECK(s.stat_look(r, kFood, 1) == PickLook::disabled);
    CHECK(s.click_stat(r, kFood, 1) == Click::refused_rock_eater);
    CHECK(s.race().stat[kFood] == 2);
}

TEST_CASE("picks again: the order is possible exactly when clicks lead there", "[sim][race][picks-again]") {
    const RaceRules& r = race_rules();
    const bool fixed = GENERATE(true, false);  // fix.newgame.mutation_choices
    CAPTURE(fixed);
    // Every state that clicks on two stat groups and six abilities reach, against every combination of them.
    const std::vector<std::size_t> groups{kGrowth, kFood};
    const std::vector<std::size_t> abilities{0, 1, 8, 9, 10, 11};
    struct Start {
        std::uint8_t growth, food;
        std::vector<std::size_t> has;
    };
    const std::vector<Start> starts{{0, 0, {}},      {1, 2, {0}},    {2, 1, {8}},    {3, 3, {10}},
                                    {1, 1, {0, 10}}, {0, 2, {1, 9}}, {1, 3, {0, 8}}, {2, 2, {0, 8, 11}}};
    std::size_t most = 0;
    for (const Start& start : starts) {
        CustomRace owned;
        owned.stat[kGrowth] = start.growth;
        owned.stat[kFood] = start.food;
        for (const std::size_t a : start.has) {
            owned.ability[a] = true;
        }
        std::set<std::string> seen, accepted;
        std::vector<PicksAgain> open{PicksAgain{r, owned, fixed}};
        seen.insert(key(owned));
        while (!open.empty()) {
            const PicksAgain now = open.back();
            open.pop_back();
            if (now.acceptable(r)) {
                accepted.insert(key(now.race()));
            }
            const auto visit = [&](const PicksAgain& next) {
                if (seen.insert(key(next.race())).second) {
                    open.push_back(next);
                }
            };
            for (const std::size_t g : groups) {
                for (std::size_t o = 0; o < 3; ++o) {
                    PicksAgain next = now;
                    (void)next.click_stat(r, g, o);
                    visit(next);
                }
            }
            for (const std::size_t a : abilities) {
                PicksAgain next = now;
                (void)next.click_ability(r, a);
                visit(next);
            }
        }
        most = std::max(most, accepted.size());
        int wrong = 0;
        std::string first;
        for (int code = 0; code < 4 * 4 * 64; ++code) {
            CustomRace wanted = owned;
            wanted.stat[kGrowth] = static_cast<std::uint8_t>(code & 3);
            wanted.stat[kFood] = static_cast<std::uint8_t>((code >> 2) & 3);
            for (std::size_t i = 0; i < abilities.size(); ++i) {
                wanted.ability[abilities[i]] = ((code >> (4 + i)) & 1) != 0;
            }
            if (picks_again_possible(r, owned, wanted, fixed) != accepted.contains(key(wanted)) && wrong++ == 0) {
                first = key(owned) + " -> " + key(wanted);
            }
        }
        INFO(first);
        CHECK(wrong == 0);
    }
    CHECK(most > 100);
}

TEST_CASE("picks again: the order writes the second block of picks once", "[sim][commands][picks-again]") {
    const TurnRules& rules = classic();
    auto s = std::make_unique<TurnState>();
    s->num_players = 2;
    s->players.w8(0, 0x28, 100);
    s->players.w8(0, 0x89F, 5);   // an advanced government: the block gets its first form
    s->players.w8(0, 0x8A0, 50);  // a growth bonus, as an amount
    CustomRace wanted;
    wanted.government = 2;
    wanted.stat[kGrowth] = 2;
    wanted.stat[kFood] = 2;
    Command c{.player = 0, .order = ChoosePicksAgain{.picks = wanted.to_picks()}};

    CHECK(apply_command(*s, rules, c).refusal == CommandRefusal::not_possible);  // the technology is missing
    s->players.w8(0, 0x155, 3);
    REQUIRE(pending_picks_again(*s, rules.picks_again, 0).has_value());
    CHECK(pending_picks_again(*s, rules.picks_again, 0)->stat[kGrowth] == 2);
    Command bad = c;
    std::get<ChoosePicksAgain>(bad.order).picks[1] = 0;  // an owned bonus cannot go
    CHECK(apply_command(*s, rules, bad).refusal == CommandRefusal::bad_picks);
    CHECK(s->players.u8(0, 0x8DD) == 0);

    const CommandResult done = apply_command(*s, rules, c);
    INFO(done.message);
    REQUIRE(done.ok());
    CHECK(s->players.u8(0, 0x89F) == 5);
    CHECK(s->players.u8(0, 0x8BE) == 4);
    CHECK(s->players.u8(0, 0x8BF) == 50);
    CHECK(s->players.u8(0, 0x8C0) == 2);
    CHECK(s->players.u8(0, 0x8DD) == 1);
    CHECK_FALSE(pending_picks_again(*s, rules.picks_again, 0).has_value());
    CHECK(apply_command(*s, rules, c).refusal == CommandRefusal::not_possible);  // once
}

TEST_CASE("picks again: the text form", "[sim][commands][picks-again]") {
    ChoosePicksAgain order;
    order.picks[0] = 2;
    order.picks[15] = -1;
    order.picks[30] = 1;
    const Command c{.player = 3, .order = order};
    const std::string text = to_text(c);
    CHECK(text.starts_with("race-picks 3 2 0"));
    const auto back = parse_command(text);
    REQUIRE(back.has_value());
    CHECK(*back == c);
    CHECK_FALSE(parse_command("race-picks 3 2 0").has_value());
    CHECK_FALSE(parse_command(text + " 0").has_value());
    std::string bad = text;
    bad.back() = '9';
    CHECK_FALSE(parse_command(bad).has_value());
}
