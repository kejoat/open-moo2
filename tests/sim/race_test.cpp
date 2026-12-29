// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Race pick tables and the description of a race (issue #144): the rule table values and the composition with
// synthetic texts (the data-gated comparison with the original is tests/ui/new_game_data_test.cpp).
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/custom_race.hpp"
#include "openmoo2/sim/last_race.hpp"
#include "openmoo2/sim/race_description.hpp"
#include "openmoo2/sim/race_rules.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

// The classic rules from data/rules.
RaceRules classic_race_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = RaceRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

// Made-up texts, numbered.
RaceTexts synthetic_texts() {
    RaceTexts t;
    for (std::size_t k = 0; k < 32; ++k) {
        t.labels.push_back("L" + std::to_string(k));
    }
    t.labels[1] = "Growth:";
    t.labels[3] = "Industry";
    t.governments = {"Feudal", "Dictator", "Democracy", "Union"};
    t.and_text = " and ";
    return t;
}

}  // namespace

TEST_CASE("race rules: the classic table has the 1.31 picks", "[sim][race]") {
    const RaceRules r = classic_race_rules();
    CHECK(r.stat_amount[0] == std::array<std::int32_t, 4>{0, -50, 50, 100});
    CHECK(r.stat_amount[1][0] == 1);  // food is in tenths
    CHECK(r.stat_cost[0] == std::array<std::int32_t, 3>{-4, 3, 6});
    CHECK(r.government_cost == std::array<std::int32_t, 4>{-4, 0, 7, 6});
    CHECK(r.ability_cost[0] == -5);
    CHECK(r.ability_cost[6] == -1);  // poor home
    CHECK(r.ability_cost[21] == 4);
}

TEST_CASE("race rules: a table of the wrong shape or a bad flag is an error naming the table", "[sim][race]") {
    const auto bad = RuleFile::parse("openmoo2-rules 1\nruleset t\ntable race.stat_amount 1 4\n 0 1 2 3\n", "t.rules");
    REQUIRE(bad.has_value());
    const auto r = RaceRules::from_rule_file(*bad);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().find("race.stat_amount") != std::string::npos);
}

TEST_CASE("race description: stats, abilities and the government with the joining word", "[sim][race]") {
    const RaceRules rules = classic_race_rules();
    const RaceTexts texts = synthetic_texts();
    std::array<std::int8_t, kPickBytes> picks{};
    picks[0] = 2;
    CHECK(describe_race(picks, rules, texts) == "Dictator");  // nothing before the government: no joining word
    picks[1] = 3;                                             // growth +100
    picks[3] = 1;                                             // industry -1 (tenths: "-1")
    picks[12] = 1;
    picks[15] = -1;  // poor home uses label 31
    CHECK(describe_race(picks, rules, texts) == "Growth:+100, Industry-1, L12, L31 and Dictator");
    picks[15] = 1;
    picks[0] = 6;
    CHECK(describe_race(picks, rules, texts) == "Growth:+100, Industry-1, L12, L15 and Union");
}

TEST_CASE("race description: half a unit less in the sentence of the last custom race (#844, #848)", "[sim][race]") {
    const RaceRules rules = classic_race_rules();
    RaceTexts texts = synthetic_texts();
    texts.labels[2] = "Food:";
    texts.labels[5] = "Tax:";
    std::array<std::int8_t, kPickBytes> picks{};
    picks[0] = 2;
    picks[2] = 1;
    picks[5] = 1;
    CHECK(describe_race(picks, rules, texts, Halves::original) == "Food:0, Tax:1 and Dictator");
    CHECK(describe_race(picks, rules, texts, Halves::fixed) == "Food:-1/2, Tax:-1/2 and Dictator");
    picks[15] = -1;  // the poor home
    CHECK(describe_race(picks, rules, texts, Halves::original) == "Food:0, Tax:1 and Dictator");
    CHECK(describe_race(picks, rules, texts, Halves::fixed) == "Food:-1/2, Tax:-1/2, L31 and Dictator");
    picks = {};
    picks[2] = 3;
    picks[5] = 2;
    CHECK(describe_race(picks, rules, texts, Halves::original) == "Food:+2, Tax:+1/2 and Feudal");
    CHECK(describe_race(picks, rules, texts, Halves::fixed) == "Food:+2, Tax:+1/2 and Feudal");
}

TEST_CASE("last custom race: the file's text and what is refused (#844)", "[sim][race]") {
    LastRace race;
    race.picture = 5;
    race.picks[0] = 2;
    race.picks[2] = 1;
    race.picks[15] = -1;
    race.name = "Qx zvk";
    const std::string text = to_text(race);
    const auto back = parse_last_race(text);
    REQUIRE(back.has_value());
    CHECK(*back == race);
    race.name.clear();
    REQUIRE(parse_last_race(to_text(race)).has_value());
    CHECK(parse_last_race(to_text(race))->name.empty());
    race.name = "sixteen letters.";  // more than the race sheet's field takes (14): cut, as an empire's record would do
    REQUIRE(parse_last_race(to_text(race)).has_value());
    CHECK(parse_last_race(to_text(race))->name == "sixteen letter");
    const auto refused = [&](std::string_view from, std::string_view to) {
        std::string bad = text;
        bad.replace(bad.find(from), from.size(), to);
        const auto r = parse_last_race(bad);
        REQUIRE_FALSE(r.has_value());
        return r.error();
    };
    CHECK(refused("race 1", "race 2").find("line 1") != std::string::npos);
    CHECK(refused("picture 5", "picture 13").find("line 2") != std::string::npos);
    CHECK(refused("picks 2", "picks 9").find("line 3") != std::string::npos);
    CHECK(refused("picks 2", "picks 3").find("line 3") != std::string::npos);
    CHECK(refused("name", "Name").find("line 4") != std::string::npos);
    CHECK_FALSE(parse_last_race("").has_value());
    // The language of the name's letters stands behind it, only when it is known (#2149).
    CHECK(to_text(race).find("\nletters") == std::string::npos);
    race.name = "M#ll";
    race.letters = openmoo2::DataLanguage::german;
    CHECK(to_text(race).ends_with("\nletters de\n"));
    CHECK(parse_last_race(to_text(race)).value() == race);
}

TEST_CASE("race description: amounts print with a sign and without a trailing .0", "[sim][race]") {
    CHECK(format_pick_amount(25, false) == "+25");
    CHECK(format_pick_amount(-50, false) == "-50");
    CHECK(format_pick_amount(10, true) == "+1");
    CHECK(format_pick_amount(-5, true) == "-0.5");
    CHECK(format_pick_amount(20, true) == "+2");
}

TEST_CASE("custom race: picks, score and the clicks of the screen", "[sim][race]") {
    const RaceRules rules = classic_race_rules();
    CustomRace c;  // cleared: the dictatorship only
    CHECK(c.picks_left(rules) == 10);
    CHECK(c.score_percent(rules) == 200);
    c.click_stat(rules, 0, 2);  // +100% growth costs 6
    CHECK(c.picks_left(rules) == 4);
    CHECK(c.score_percent(rules) == 140);
    c.click_stat(rules, 0, 1);  // another option of the group replaces it
    CHECK(c.stat[0] == 2);
    CHECK(c.picks_left(rules) == 7);
    c.click_stat(rules, 0, 1);  // a second click drops it
    CHECK(c.stat[0] == 0);
    // looks: with 4 picks left an option of 5 is not affordable, one of 4 is
    c.click_stat(rules, 0, 2);
    CHECK(c.ability_look(rules, 2) == PickLook::disabled);   // water_dweller costs 5
    CHECK(c.ability_look(rules, 8) == PickLook::available);  // machine_body costs 4
    CHECK(c.government_look(rules, 2) == PickLook::disabled);
    CHECK(c.government_look(rules, 1) == PickLook::selected);
    // pairs drop each other; the poor home (a = 6) is pick 15 with value -1
    c.click_ability(rules, 5);
    c.click_ability(rules, 6);
    CHECK_FALSE(c.ability[5]);
    CHECK(c.ability[6]);
    CHECK(c.to_picks()[15] == -1);
    c.click_ability(rules, 13);
    c.click_ability(rules, 12);
    CHECK_FALSE(c.ability[13]);
    CHECK(c.to_picks()[21] == 1);
    // the screen lets the picks go below zero; the score stops at 0
    for (std::size_t a : {1U, 2U, 3U, 9U, 14U}) {
        c.click_ability(rules, a);
    }
    CHECK(c.picks_left(rules) < -10);
    CHECK(c.score_percent(rules) == 0);
    CHECK_FALSE(c.acceptable(rules));
    c.clear();
    CHECK(c.picks_left(rules) == 10);
}

TEST_CASE("custom race: the penalty limit and the rock_eater food rule refuse a click", "[sim][race]") {
    const RaceRules rules = classic_race_rules();
    CustomRace c;
    bool refused = false;
    for (std::size_t a = 0; a < kAbilityOptions; ++a) {
        if (rules.ability_cost[a] >= 0) {
            continue;
        }
        const CustomRace before = c;
        CustomRace shown;
        if (c.click_ability(rules, a, &shown) == CustomRace::Click::refused_penalties) {
            refused = true;
            CHECK(c.ability == before.ability);  // nothing changed
            CHECK(shown.penalties(rules) > kCustomRacePenaltyLimit);
            break;
        }
        CHECK(c.penalties(rules) <= kCustomRacePenaltyLimit);
    }
    // the data has enough penalty abilities to pass the limit only when their costs sum beyond it
    if (!refused) {
        CHECK(c.penalties(rules) <= kCustomRacePenaltyLimit);
    }
    // rock_eater: empties the food group, then food clicks are refused
    CustomRace l;
    CHECK(l.click_stat(rules, 1, 1) == CustomRace::Click::done);
    CHECK(l.stat[1] == 2);
    CHECK(l.click_ability(rules, 9) == CustomRace::Click::done);
    CHECK(l.stat[1] == 0);
    CHECK(l.click_stat(rules, 1, 1) == CustomRace::Click::refused_rock_eater);
    CHECK(l.stat[1] == 0);
    CHECK(l.click_stat(rules, 0, 1) == CustomRace::Click::done);  // other groups still work
    CHECK(l.stat_look(rules, 1, 0) == PickLook::disabled);
    // machine_body and rock_eater, diplomacy malus and bonus exclude each other
    (void)l.click_ability(rules, 8);
    CHECK_FALSE(l.ability[9]);
    (void)l.click_ability(rules, 9);
    CHECK_FALSE(l.ability[8]);
    // A refused penalty drops its opposite all the same; the box shows both.
    CustomRace p;
    (void)p.click_stat(rules, 0, 0);                         // -4
    (void)p.click_stat(rules, 5, 0);                         // -2
    (void)p.click_stat(rules, 6, 0);                         // -2
    CHECK(p.ability_look(rules, 10) == PickLook::disabled);  // -6: beyond the limit
    (void)p.click_ability(rules, 11);
    CustomRace shown;
    CHECK(p.click_ability(rules, 10, &shown) == CustomRace::Click::refused_penalties);
    CHECK((shown.ability[10] && shown.ability[11]));
    CHECK_FALSE(p.ability[10]);
    CHECK_FALSE(p.ability[11]);
}

TEST_CASE("custom race: while a refusal box stands, the options that cost 0 to 3 look closed (#284)", "[sim][race]") {
    const RaceRules rules = classic_race_rules();
    CustomRace c;
    (void)c.click_stat(rules, 0, 0);  // -4
    (void)c.click_stat(rules, 5, 0);  // -2
    (void)c.click_stat(rules, 6, 0);  // -2
    CustomRace shown;
    REQUIRE(c.click_ability(rules, 10, &shown) == CustomRace::Click::refused_penalties);  // -6: the sum would be 14
    // The screen draws the state of the click: the original asks every option whether it fits under the limit of 10
    // (14 - cost), so the cheap ones are closed although there are 24 picks; a dearer one is open.
    CHECK(shown.picks_left(rules) == 24);
    CHECK(shown.stat_look(rules, 3, 1) == PickLook::disabled);   // +1 science, cost 3
    CHECK(shown.stat_look(rules, 3, 2) == PickLook::available);  // +2 science, cost 6
    // Without the box (the state kept) nothing closes below the limit.
    CHECK(c.stat_look(rules, 3, 1) == PickLook::available);
}

TEST_CASE("custom race: the pick bytes of a premade race round-trip", "[sim][race]") {
    std::array<std::int8_t, kPickBytes> picks{};
    picks[0] = 4;    // democracy
    picks[3] = 3;    // industry
    picks[15] = -1;  // poor home
    picks[20] = 1;   // an ability after the home world picks
    const CustomRace c = CustomRace::from_picks(picks);
    CHECK(c.government == 2);
    CHECK(c.stat[2] == 3);
    CHECK(c.ability[6]);
    CHECK_FALSE(c.ability[5]);
    CHECK(c.ability[11]);
    CHECK(c.to_picks() == picks);
}

TEST_CASE("race costs: the record of the score screen holds the prices where it reads them (#1886)", "[sim][race]") {
    const RaceRules rules = classic_race_rules();
    const auto record = race_cost_record(rules);
    CHECK(static_cast<std::int8_t>(record[0]) == rules.stat_cost[0][0]);
    CHECK(static_cast<std::int8_t>(record[26]) == rules.stat_cost[8][2]);
    CHECK(static_cast<std::int8_t>(record[27]) == rules.government_cost[0]);
    CHECK(static_cast<std::int8_t>(record[31]) == rules.ability_cost[0]);
    CHECK(static_cast<std::int8_t>(record[52]) == rules.ability_cost[21]);
    CHECK(record[53] == 0);
}

TEST_CASE("custom race: the budgets of the rule for the picks of an own race (#1887)", "[sim][race]") {
    const RaceRules rules = classic_race_rules();
    CHECK(race_limits_of({}) == RaceLimits{});  // off: the original's numbers
    CHECK_FALSE(chosen_race_picks({}).has_value());
    for (const int budget : {0, 5, 10, 15, 20, 25, 30}) {
        CAPTURE(budget);
        const std::vector<std::string> on =
            budget == 10 ? std::vector<std::string>{}
                         : std::vector<std::string>{"opt.newgame.race_picks_" + std::to_string(budget)};
        CustomRace c;
        c.limits = race_limits_of(on);
        CHECK(c.limits.give_back == kCustomRacePenaltyLimit);  // weak sides still give at most 10 back
        CHECK(c.picks_left(rules) == budget);
        CHECK(c.acceptable(rules));
        CHECK(c.score_percent(rules) == 200);  // nothing taken: as with the original's 10, whatever the budget
        (void)c.click_stat(rules, 0, 2);       // costs 6
        CHECK(c.picks_left(rules) == budget - 6);
        CHECK(c.acceptable(rules) == (budget >= 6));
        CHECK(c.score_percent(rules) == 140);
        c.clear();
        CHECK(c.picks_left(rules) == budget);
        CHECK(c.limits == race_limits_of(on));
    }
    // Every budget the window offers, each by its own id (#2317).
    for (const auto& [id, picks] :
         {std::pair{"opt.newgame.race_picks_0", 0}, std::pair{"opt.newgame.race_picks_5", 5},
          std::pair{"opt.newgame.race_picks_15", 15}, std::pair{"opt.newgame.race_picks_20", 20},
          std::pair{"opt.newgame.race_picks_25", 25}, std::pair{"opt.newgame.race_picks_30", 30}}) {
        CAPTURE(id);
        CHECK(chosen_race_picks(std::vector<std::string>{id}) == picks);
    }
    // More than 10 spent costs nothing; the score never falls below 100 %.
    // Two of them in a file changed by hand: the one the window shows, the first in the order of its clicks.
    const std::vector<std::string> two{"opt.newgame.race_picks_15", "opt.newgame.race_picks_5"};
    CHECK(chosen_race_picks(two) == 15);
    CustomRace big;
    big.limits = race_limits_of(std::vector<std::string>{"opt.newgame.race_picks_30"});
    (void)big.click_stat(rules, 0, 2);
    (void)big.click_ability(rules, 14);
    CHECK(big.picks_left(rules) == 30 - 6 - rules.ability_cost[14]);
    CHECK(big.score_percent(rules) == 100);
    CHECK(big.acceptable(rules));
    // A race that was made with 10 or more picks no longer fits a budget of 0: ACCEPT refuses until picks are gone.
    CustomRace kept;
    (void)kept.click_stat(rules, 0, 2);
    kept.limits = race_limits_of(std::vector<std::string>{"opt.newgame.race_picks_0"});
    CHECK_FALSE(kept.acceptable(rules));
    CHECK(kept.click_stat(rules, 0, 2) == CustomRace::Click::done);
    CHECK(kept.acceptable(rules));
}
