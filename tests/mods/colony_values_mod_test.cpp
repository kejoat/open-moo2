// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A mod that changes what buildings, technologies and governments give a colony (#2943): its check, the example of the
// guide, a game that goes on without the mod, a save from before these tables, and Classic. Made-up names, no game
// data.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "mod_games.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/app/saved_rules.hpp"
#include "openmoo2/core/battle_rule_defaults.hpp"
#include "openmoo2/core/colony_rule_defaults.hpp"
#include "openmoo2/mods/order.hpp"
#include "openmoo2/save/save.hpp"

using namespace openmoo2;

namespace {

constexpr std::string_view kNumbers =
    R"("economy.building_food.21": 5, "economy.building_worker_industry.7": 3, "economy.government_research.4": 15,
"economy.tech_morale": 6, "economy.scientist_research": 4, "economy.head_tax": 6, "economy.building_research.9": 8,
"economy.government_ship_price.2": 9, "economy.trade_goods_percent.0": 75, "economy.building_replicator.0": 1)";

// What the check says about these numbers, in both languages.
std::string problems(const std::string& numbers) {
    const mods::ReadMod read = test::read_mod(test::mod_files("test.values", numbers), true);
    std::string out;
    for (const auto& p : read.problems) {
        out += p.sentence(Language::english) + "\n" + p.sentence(Language::german) + "\n";
    }
    return out;
}
bool says(const std::string& text, std::string_view part) {
    INFO(text);
    return text.find(part) != std::string::npos;
}

// The numbers of a mod as a new game gets them.
RuleChangeLines lines_of(const std::string& numbers) {
    const mods::ReadMod read = test::read_mod(test::mod_files("test.values", numbers));
    REQUIRE(read.mod);
    const RuleFile& base = *test::shipped_rules().numbers;
    return RuleChangeLines{
        rule_change_lines(base, mods::apply_mods(base, {read.mod}, {0}, test::shipped_limits()).numbers)};
}

std::shared_ptr<const content::GameRules> shipped() {
    return std::make_shared<const content::GameRules>(test::shipped_rules());
}

}  // namespace

TEST_CASE("colony values: a mod's check takes them, and names a wrong one with its line (#2943)", "[mods][rules]") {
    CHECK(problems(std::string{kNumbers}).empty());
    CHECK(says(problems("\n\"economy.building_food.49\": 1"), "economy.building_food.0 to economy.building_food.48"));
    CHECK(says(problems("\n\"economy.building_food.21\": 1001"), "a whole number from 0 to 1000, not 1001"));
    CHECK(says(problems("\n\"economy.government_food.6\": -21"), "a whole number from -20 to 100, not -21"));
    CHECK(says(problems("\n\"economy.government_ship_price.0\": 0"), "a whole number from 1 to 24, not 0"));
    CHECK(says(problems("\n\"economy.tech_moral\": 1"), "rules/numbers.json, line 2"));
    // A building that no colony keeps: allowed, and the author is told in both languages.
    for (const int building : {0, 11, 17, 18, 37, 44, 48}) {
        CAPTURE(building);
        const std::string place = std::to_string(building);
        const std::string told = problems("\"economy.building_food." + place + "\": 5");
        CHECK(says(told, "a colony never keeps the building " + place));
        CHECK(says(told, "Keine Kolonie behält das Gebäude " + place));
        CHECK(problems("\"economy.building_cost." + place + "\": 5").empty());
    }
    CHECK(problems(R"("economy.building_food.9": 5, "economy.building_replicator.0": 3)").empty());
    // It divides, and its table allows 0 for the money beside it: the reader of the table refuses it.
    const mods::ReadMod zero = test::read_mod(test::mod_files("test.zero", R"("economy.building_replicator.0": 0)"));
    REQUIRE(zero.mod);
    const auto changed = mods::apply_mods(*test::shipped_rules().numbers, {zero.mod}, {0}, test::shipped_limits());
    const auto read = content::game_rules_of(changed.numbers);
    REQUIRE_FALSE(read.has_value());
    CHECK(says(read.error(), "'economy.building_replicator.0': 0 is outside 1..100"));
}

TEST_CASE("colony values: the example of the guide is a mod without a mistake (#2943)", "[mods][docs]") {
    std::ifstream in(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "docs" / "modding" / "rules.md", std::ios::binary);
    const std::string page{std::istreambuf_iterator<char>(in), {}};
    const std::size_t part = page.find("## What a colony gets");
    REQUIRE(part != std::string::npos);
    const std::size_t from = page.find("```json", part);
    REQUIRE(from != std::string::npos);
    const std::size_t inner = page.find('{', page.find('{', from) + 1);
    const std::size_t end = page.find('}', inner);
    REQUIRE(end != std::string::npos);
    const std::string numbers = page.substr(inner + 1, end - inner - 1);
    INFO(numbers);
    CHECK(problems(numbers).empty());
    CHECK(lines_of(numbers).lines().size() >= 5);
    // Every table of this kind stands on the page.
    for (const auto& [name, limit] : test::shipped_limits()) {
        if (name.starts_with("economy.building_") || name.starts_with("economy.tech_") ||
            name.starts_with("economy.government_") || name.starts_with("economy.special_")) {
            INFO(name);
            CHECK(page.find("`" + name.substr(std::string_view{"economy."}.size()) + "`", part) != std::string::npos);
        }
    }
}

TEST_CASE("colony values: a game with a mod's numbers goes on without the mod (#2943)", "[mods][turn][save]") {
    app::Session with = test::mod_session(shipped(), {});
    with.new_game_mods.changes = lines_of(std::string{kNumbers});
    std::string why;
    auto game = test::begin_game(with, {.galaxy_size = 1, .players = 4, .tech_level = 2}, 2943, &why);
    INFO(why);
    REQUIRE(game.has_value());
    CHECK(app::play_rules(with)->economy.building_research[9] == 8);
    CHECK(app::play_rules(with)->design.government_ship_price[2] == 9);
    CHECK(app::session_view_options(with).replicator_industry == 1);
    save::SaveFile plain = *game;
    save::SaveFile elsewhere = *game;
    REQUIRE(test::play_turns(*game, *app::play_rules(with), 12));
    // Another computer without the mod: it has only what the save holds.
    app::Session other = test::mod_session(shipped(), {});
    other.sidecar = save::Sidecar{};
    other.sidecar->rule_changes = with.sidecar->rule_changes;
    REQUIRE(test::play_turns(elsewhere, *app::play_rules(other), 12));
    CHECK(*save::serialize_save(*game, "a") == *save::serialize_save(elsewhere, "a"));
    // The same start with the shipped numbers goes another way.
    app::Session without = test::mod_session(shipped(), {});
    without.sidecar = save::Sidecar{};
    REQUIRE(test::play_turns(plain, *app::play_rules(without), 12));
    CHECK(*save::serialize_save(*game, "a") != *save::serialize_save(plain, "a"));
}

TEST_CASE("colony values: a save from before these tables opens as always (#2943)", "[mods][rules][save]") {
    app::Session session = test::mod_session(shipped(), {});
    save::LoadedSave old;
    old.format = save::SaveFormat::remake;
    old.sidecar = save::Sidecar{};
    old.sidecar->remake_version = "0.0.1";
    old.sidecar->rules_hash = std::string(64, 'a');  // of other tables
    for (const bool mod : {false, true}) {
        CAPTURE(mod);
        if (mod) {
            old.sidecar->rule_changes = RuleChangeLines{std::vector<std::string>{"economy.building_cost 0 7 45"}};
        }
        const app::SavedRules answer = app::check_saved_rules(old, session.rules, Language::english, false);
        CHECK(answer.answer == app::RulesAnswer::log);
        CHECK(answer.text.empty());
    }
}

// The number of the rules in every save and recording of 0.172.0, whose program held these values itself.
constexpr std::string_view kRulesOf0172 = "b2052e7528bd2e65784e1a8bd25ed4353ae23f0f9b8e3d29cea4e24f15482b4a";

TEST_CASE("colony values: the rules have the number they had before these tables (#2943)", "[mods][rules][save]") {
    const RuleFile& base = *test::shipped_rules().numbers;
    CHECK(rule_set_hash(base) == kRulesOf0172);
    // As 0.172.0 had them; what the list says of each table is what it is shipped with.
    RuleFile old = base;
    for (const auto& row : colony_rule_defaults::rows) {
        CAPTURE(row.name);
        REQUIRE(base.find(row.name) != nullptr);
        CHECK(colony_rule_defaults::same_as_before(row.name, *base.find(row.name)));
        REQUIRE(old.tables.erase(std::string{row.name}) == 1);
    }
    CHECK(rule_set_hash(old) == kRulesOf0172);
    // Every table that a game's number leaves out is one of the list, and each other value is another number.
    for (const auto& row : colony_rule_defaults::rows) {
        CAPTURE(row.name);
        for (const std::uint32_t col : {0U, row.cols - 1}) {
            RuleFile changed = base;
            changed.tables.at(std::string{row.name}).values[col] += 1;
            CHECK(rule_set_hash(changed) != kRulesOf0172);
        }
    }
    // A game of 0.172.0 with a mod of its own numbers keeps its number, too.
    {
        RuleFile now = base;
        old.tables.at("economy.building_cost").values[7] = 45;
        now.tables.at("economy.building_cost").values[7] = 45;
        CHECK(rule_set_hash(old) == rule_set_hash(now));
        CHECK(rule_set_hash(now) != kRulesOf0172);
    }
    // Its save opens without a word, also not one in the log.
    app::Session session = test::mod_session(shipped(), {});
    save::LoadedSave saved;
    saved.format = save::SaveFormat::remake;
    saved.sidecar = save::Sidecar{};
    saved.sidecar->remake_version = "0.172.0";
    saved.sidecar->rules_hash = kRulesOf0172;
    CHECK(app::check_saved_rules(saved, session.rules, Language::english, false).answer == app::RulesAnswer::silent);
}

// Classic reads the same tables as they are shipped: nothing of a mod is set up there, and no number differs by mode.
TEST_CASE("colony values: Classic and the Remake have the shipped numbers (#2943)", "[mods][rules][classic]") {
    const sim::EconomyRules& table = test::shipped_rules().economy;
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        app::Session s = test::mod_session(shipped(), {});
        s.game_mode = mode;
        s.program_mode = mode;
        const auto rules = app::play_rules(s);
        const sim::EconomyRules& e = rules->economy;
        CHECK_FALSE(e.stop_sums);
        CHECK(e.building_farmer_food == table.building_farmer_food);
        CHECK(e.building_worker_industry == table.building_worker_industry);
        CHECK(e.building_scientist_research == table.building_scientist_research);
        CHECK(e.building_food == table.building_food);
        CHECK(e.building_industry == table.building_industry);
        CHECK(e.building_research == table.building_research);
        CHECK(e.building_morale == table.building_morale);
        CHECK(e.government_research == table.government_research);
        CHECK(rules->design.government_ship_price == table.government_ship_price);
        CHECK(app::session_view_options(s).replicator_industry == 2);
    }
}

// Two pieces put numbers of the program into tables (#2943, #2948), and each leaves its own out of the number of the
// rules while they are as before. Both together must do so, too, or no recording of before plays on.
TEST_CASE("mod pieces: with the tables of colonies and of battles the rules keep their number (#2943, #2948)",
          "[mods][rules][save]") {
    const RuleFile& base = *test::shipped_rules().numbers;
    RuleFile old = base;
    for (const auto& row : colony_rule_defaults::rows) {
        REQUIRE(old.tables.erase(std::string{row.name}) == 1);
    }
    for (const auto& row : battle_rule_defaults::rows) {
        REQUIRE(old.tables.erase(std::string{row.name}) == 1);
    }
    CHECK(rule_set_hash(old) == kRulesOf0172);
    CHECK(rule_set_hash(base) == kRulesOf0172);
    // One number of each kind counts, alone and beside the other one.
    const auto changed = [&base](std::initializer_list<std::string_view> names) {
        RuleFile rules = base;
        for (const std::string_view name : names) {
            rules.tables.at(std::string{name}).values[0] += 1;
        }
        return rule_set_hash(rules);
    };
    const std::set<std::string> all{rule_set_hash(base), changed({"economy.building_food"}),
                                    changed({"design.rack_shots"}),
                                    changed({"economy.building_food", "design.rack_shots"})};
    CHECK(all.size() == 4);
}
