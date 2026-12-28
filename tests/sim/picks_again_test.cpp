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

TEST_CASE("picks again: with another budget a race gets its 4 picks as with the original's 10 (#1887)",
          "[sim][commands][picks-again]") {
    CustomRace owned;  // spends 6 picks; with two abilities on top more than 10
    owned.stat[kGrowth] = 3;
    REQUIRE(10 - owned.picks_left(race_rules()) == 6);
    CustomRace dear = owned;
    dear.ability[kMachineBody] = true;
    dear.ability[14] = true;
    const int much = 10 - dear.picks_left(race_rules());
    REQUIRE(much > 10);

    // What the screen of the technology offers to a race of this record, with this budget of the rule.
    const auto offered = [](const CustomRace& race, std::optional<int> budget) {
        TurnRules rules = classic();
        rules.picks_again.creation_picks = budget;
        auto s = std::make_unique<TurnState>();
        s->num_players = 1;
        const auto bytes = record_of_race(rules.picks_again, race);
        for (std::size_t k = 0; k < kPickBytes; ++k) {
            s->players.w8(0, 0x89F + static_cast<int>(k), static_cast<std::uint8_t>(bytes[k]));
        }
        s->players.w8(0, 0x155, 3);
        const auto pending = pending_picks_again(*s, rules.picks_again, 0);
        REQUIRE(pending.has_value());
        const PicksAgain screen{rules.picks_again.race, *pending, true};
        // The order that changes nothing is accepted exactly when the screen could be.
        const Command same{.player = 0, .order = ChoosePicksAgain{.picks = race.to_picks()}};
        const CommandResult done = apply_command(*s, rules, same);
        INFO(done.message);
        CHECK(done.ok() == screen.acceptable(rules.picks_again.race));
        return screen.picks_left(rules.picks_again.race);
    };
    CHECK(offered(owned, std::nullopt) == 4 + kPicksAgainBonus);
    CHECK(offered(owned, 30) == 4 + kPicksAgainBonus);  // the leftover of 10 picks, not of 30
    CHECK(offered(owned, 5) == kPicksAgainBonus);       // spent 6 of 5: nothing left, not less than nothing
    CHECK(offered(owned, 0) == kPicksAgainBonus);
    CHECK(offered(dear, 30) == kPicksAgainBonus);
    CHECK(offered(dear, std::nullopt) == kPicksAgainBonus);  // also without the rule: never less than nothing
}

namespace {
// The window of the technology for a race held by a record, as pending_picks_again opens it.
struct Window {
    TurnRules rules;
    std::unique_ptr<TurnState> state = std::make_unique<TurnState>();
    CustomRace owned;
    PicksAgain screen;
};

Window window_of(const CustomRace& race, const RaceRules& prices, std::optional<int> budget) {
    Window w;
    w.rules = classic();
    w.rules.picks_again.race = prices;
    w.rules.picks_again.creation_picks = budget;
    w.state->num_players = 1;
    const auto bytes = record_of_race(w.rules.picks_again, race);
    for (std::size_t k = 0; k < kPickBytes; ++k) {
        w.state->players.w8(0, 0x89F + static_cast<int>(k), static_cast<std::uint8_t>(bytes[k]));
    }
    w.state->players.w8(0, 0x155, 3);
    const auto pending = pending_picks_again(*w.state, w.rules.picks_again, 0);
    REQUIRE(pending.has_value());
    w.owned = *pending;
    w.screen = PicksAgain{w.rules.picks_again.race, *pending, true};
    return w;
}

// The score the end counts for the race as the window has it: the original's 10 picks and the 4.
int counted_at_the_end(const Window& w) {
    const CustomRace& now = w.screen.race();
    const int spent = now.limits.picks - now.picks_left(w.rules.picks_again.race);
    return 100 + 10 * std::max(0, 14 - spent);
}
}  // namespace

TEST_CASE("picks again: the window shows the score the end counts (#1887)", "[sim][race][picks-again]") {
    CustomRace ten;  // spends exactly 10
    ten.stat[kGrowth] = 3;
    ten.ability[kMachineBody] = true;
    REQUIRE(10 - ten.picks_left(race_rules()) == 10);
    for (const std::optional<int> budget : {std::optional<int>{}, std::optional<int>{5}, std::optional<int>{30}}) {
        Window w = window_of(ten, race_rules(), budget);
        CHECK(w.screen.score_percent(w.rules.picks_again.race) == 140);
        (void)w.screen.click_stat(w.rules.picks_again.race, kFood, 1);  // takes the 4 picks
        CHECK(w.screen.picks_left(w.rules.picks_again.race) == 0);
        CHECK(w.screen.score_percent(w.rules.picks_again.race) == counted_at_the_end(w));
        CHECK(w.screen.score_percent(w.rules.picks_again.race) == 100);
    }
    CustomRace dear = ten;  // spent 30 picks of the rule, say
    dear.ability[14] = true;
    dear.ability[2] = true;
    REQUIRE(10 - dear.picks_left(race_rules()) > 14);
    const Window w = window_of(dear, race_rules(), 30);
    CHECK(w.screen.score_percent(w.rules.picks_again.race) == 100);
}

TEST_CASE("picks again: whatever a race was made of and whatever was clicked, ACCEPT can be reached (#1887)",
          "[sim][commands][picks-again]") {
    std::uint32_t seed = 1887;
    const auto draw = [&seed](int limit) {
        seed = seed * 1103515245U + 12345U;
        return static_cast<int>((seed >> 8U) % static_cast<std::uint32_t>(limit));
    };
    for (int round = 0; round < 4000; ++round) {
        CAPTURE(round);
        RaceRules prices = race_rules();
        if (round % 2 == 1) {  // a mod's prices, also with signs of its own
            for (auto& group : prices.stat_cost) {
                for (auto& cost : group) {
                    cost = draw(31) - 10;
                }
            }
            for (auto& cost : prices.ability_cost) {
                cost = draw(31) - 10;
            }
        }
        // Races of 0 to 50 picks and more: a campaign, a lost companion file, a mod.
        CustomRace race;
        for (std::size_t g = 0; g < kStatGroups; ++g) {
            race.stat[g] = static_cast<std::uint8_t>(draw(3) == 0 ? 1 + draw(3) : 0);
        }
        for (std::size_t a = 0; a < kAbilityOptions; ++a) {
            const std::size_t other = CustomRace::opposite(a);
            race.ability[a] = draw(5) == 0 && (other >= kAbilityOptions || !race.ability[other]);
        }
        if (race.ability[kRockEater]) {
            race.stat[kFood] = 0;
        }
        const std::optional<int> budget = draw(2) == 0 ? std::optional<int>{} : std::optional<int>{draw(7) * 5};
        Window w = window_of(race, prices, budget);
        const RaceRules& r = w.rules.picks_again.race;
        REQUIRE(w.screen.acceptable(r));  // as it opens
        for (int click = 0; click < 30; ++click) {
            if (draw(2) == 0) {
                (void)w.screen.click_stat(r, static_cast<std::size_t>(draw(9)), static_cast<std::size_t>(draw(3)));
            } else {
                (void)w.screen.click_ability(r, static_cast<std::size_t>(draw(22)));
            }
        }
        if (!w.screen.acceptable(r)) {
            if (w.screen.begin_again_if_stuck(r)) {
                CHECK(w.screen.acceptable(r));
            } else {
                CHECK(w.screen.way_back(r));
            }
        }
        // The race as owned is always taken as an order.
        const Command same{.player = 0, .order = ChoosePicksAgain{.picks = w.owned.to_picks()}};
        const CommandResult done = apply_command(*w.state, w.rules, same);
        INFO(done.message);
        CHECK(done.ok());
    }
}

TEST_CASE("picks again: a refused ACCEPT without a way back begins again, with the original's numbers never (#1887)",
          "[sim][race][picks-again]") {
    // The original's prices and a race of 10 picks: whatever is taken can be given back.
    CustomRace ten;
    ten.stat[kGrowth] = 3;
    ten.ability[kMachineBody] = true;
    Window w = window_of(ten, race_rules(), std::nullopt);
    const RaceRules& r = w.rules.picks_again.race;
    (void)w.screen.click_stat(r, kFood, 1);  // 4 and 3 of the 4 picks there are
    (void)w.screen.click_stat(r, 2, 1);
    REQUIRE_FALSE(w.screen.acceptable(r));
    CHECK_FALSE(w.screen.begin_again_if_stuck(r));
    CHECK(w.screen.race().stat[kFood] == 2);  // the choice stays, as the original keeps it
}
