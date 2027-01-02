// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated: the boxes behind the numbers of the colony screen name what each building, technology and government
// gives, with the shipped numbers and with those of a mod (#2943). Runs when MOO2_LBX_DIR names the data folder and
// MOO2_SAVE_DIR the folder of the recorded saves; the game's own words stand in the boxes, so the test asks for values.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/colony_boxes.hpp"
#include "../test_tmp.hpp"
#include "battle_play.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/colony_panel.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/colony_breakdown.hpp"
#include "openmoo2/sim/economy.hpp"

using namespace openmoo2;
using namespace openmoo2::test;
namespace fs = std::filesystem;

namespace {

constexpr int kBuildings = 0x136, kTech = 0x117, kGovernment = 0x89F, kPeople = 0x0A, kWords = 0x0C;

// Every building but the one that ends all pollution and four technologies, under the fifth government, at the first
// colony of the viewer with somebody in each job; worked out with the rules of the session.
std::uint16_t prepared(Game& g) {
    auto next = *g.session.save;
    auto state = save::to_turn_state(next, "values");
    REQUIRE(state);
    const int viewer = g.session.viewer;
    int colony = 0;
    while (state->colonies.i8(colony, 0) != viewer || state->colonies.u8(colony, kPeople) < 3) {
        ++colony;
        REQUIRE(colony < state->num_colonies);
    }
    for (int b = 1; b < 49; ++b) {
        state->colonies.w8(colony, kBuildings + b, b == 13 ? 0 : 1);
    }
    for (int k = 0; k < 3; ++k) {
        const std::uint32_t word = state->colonies.u32(colony, kWords + 4 * k);
        state->colonies.w32(colony, kWords + 4 * k, (word & ~0x180U) | (static_cast<std::uint32_t>(k) << 7) | 0x200U);
    }
    for (const int tech : {75, 108, 113, 195}) {
        state->players.w8(viewer, kTech + tech, 3);
    }
    state->players.w8(viewer, kGovernment, 4);
    REQUIRE_FALSE(save::apply_turn_state(next, *state));
    auto worked = save::to_economy_state(next, "values");
    REQUIRE(worked);
    const auto rules = app::play_rules(g.session);
    sim::Economy(*worked, rules->economy).all_colony_calculations();
    state->colonies = worked->colonies;
    state->players = worked->players;
    REQUIRE_FALSE(save::apply_turn_state(next, *state));
    g.session.save = std::make_shared<const save::SaveFile>(std::move(next));
    return static_cast<std::uint16_t>(colony);
}

// How many lines of the box have this value.
int lines(const std::string& box, const std::string& value) {
    int found = 0;
    for (std::size_t at = 0; (at = box.find("\t" + value + "\t", at)) != std::string::npos; ++at) {
        ++found;
    }
    return found;
}

}  // namespace

TEST_CASE("colony boxes: each number that a mod changed stands in its box (#2943)", "[app][data][mods]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string saves = content::environment_variable("MOO2_SAVE_DIR");
    if (data.empty() || saves.empty()) {
        SKIP("MOO2_LBX_DIR or MOO2_SAVE_DIR is not set");
    }
    const auto read = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(read);
    const auto rules = std::make_shared<const content::GameRules>(*read);
    const fs::path folder = unique_root("openmoo2-colony-values");
    fs::create_directories(folder);
    for (const bool mod : {false, true}) {
        CAPTURE(mod);
        auto g = open(content::from_utf8(saves) / "SAVE_011.GAM", data, save::SidecarMode::modern, rules, folder);
        if (!g->session.sidecar) {
            g->session.sidecar = save::Sidecar{};
        }
        if (mod) {
            g->session.sidecar->rule_changes = RuleChangeLines{std::vector<std::string>{
                "economy.building_food 0 21 33", "economy.building_food 0 9 44", "economy.building_industry 0 36 66",
                "economy.building_research 0 6 77", "economy.building_morale 0 31 13", "economy.building_morale 0 3 11",
                "economy.tech_morale 0 0 9"}};
            REQUIRE(app::play_rules(g->session)->economy.building_food[21] == 33);
        }
        const std::uint16_t colony = prepared(*g);
        const save::SaveFile& game = *g->session.save;
        const auto rules_now = app::play_rules(g->session);
        const auto options = app::session_view_options(g->session);
        const auto view = save::to_colony_view(game, colony, g->session.viewer, options);
        REQUIRE(view);
        const auto panel =
            save::to_colony_panel_view(game, rules_now->economy, colony, g->session.viewer, "values", options);
        REQUIRE(panel);
        const auto art = ui::load_colony_screen_art(*g->session.assets, *view, &*panel);
        REQUIRE(art);
        const app::ColonyOnScreen at{.session = g->session, .game = game, .colony = colony, .panel = *(*art)->panel};
        const auto box = [&at](ui::ColonyNumber n) {
            const std::string text = app::colony_number_text(at, n);
            INFO(text);
            CHECK_FALSE(text.empty());
            CHECK(text.find("\t\n") == std::string::npos);  // no name is missing
            return text;
        };
        const auto state = save::to_economy_state(game, "values");
        REQUIRE(state);
        const auto total = [&](int field) { return std::format("{:+d}", state->colonies.i16(colony, field)); };
        const std::string food = box(ui::ColonyNumber::food);
        const std::string industry = box(ui::ColonyNumber::industry);
        const std::string research = box(ui::ColonyNumber::research);
        const std::string money = box(ui::ColonyNumber::money);
        const std::string morale = box(ui::ColonyNumber::morale);
        INFO(food << industry << research << money << morale);
        CHECK(lines(food, total(0xE7)) >= 1);
        CHECK(lines(industry, total(0xE9)) >= 1);
        CHECK(lines(money, total(0xED)) >= 1);
        CHECK(lines(food, mod ? "+33" : "+2") >= 1);
        CHECK(lines(food, "+44") == (mod ? 1 : 0));
        CHECK(lines(food, "+4") >= 1);  // building 43, as shipped
        CHECK(lines(industry, mod ? "+66" : "+10") >= 1);
        CHECK(lines(industry, "+15") >= 1);
        CHECK(lines(research, mod ? "+77" : "+30") >= 1);
        CHECK(lines(research, "+15") >= 1);
        CHECK(lines(morale, mod ? "+65%" : "+30%") >= 1);
        CHECK(lines(morale, "+55%") == (mod ? 1 : 0));
        CHECK(lines(morale, mod ? "+45%" : "+20%") >= 1);
    }
    // Odd halves of a food, and a government that takes money (#3031).
    auto g = open(content::from_utf8(saves) / "SAVE_011.GAM", data, save::SidecarMode::modern, rules, folder);
    if (!g->session.sidecar) {
        g->session.sidecar = save::Sidecar{};
    }
    g->session.sidecar->rule_changes = RuleChangeLines{
        std::vector<std::string>{"economy.building_farmer_food 0 46 3", "economy.building_farmer_food 0 4 1",
                                 "economy.government_money_percent 0 4 -50"}};
    const std::uint16_t colony = prepared(*g);
    const auto options = app::session_view_options(g->session);
    const auto view = save::to_colony_view(*g->session.save, colony, g->session.viewer, options);
    const auto panel = save::to_colony_panel_view(*g->session.save, app::play_rules(g->session)->economy, colony,
                                                  g->session.viewer, "values", options);
    REQUIRE(view);
    REQUIRE(panel);
    const auto art = ui::load_colony_screen_art(*g->session.assets, *view, &*panel);
    REQUIRE(art);
    const app::ColonyOnScreen at{
        .session = g->session, .game = *g->session.save, .colony = colony, .panel = *(*art)->panel};
    auto state = save::to_economy_state(*g->session.save, "values");
    REQUIRE(state);
    const sim::Economy economy(*state, app::play_rules(g->session)->economy);
    const std::string food = app::colony_number_text(at, ui::ColonyNumber::food);
    INFO(food);
    for (const auto& [building, halves] : economy.job_breakdown(colony, 0).buildings) {
        CAPTURE(building);
        CHECK(lines(food, std::format("+{}{}", halves / 2, halves % 2 == 0 ? "" : ".5")) >= 1);
    }
    const std::string money = app::colony_number_text(at, ui::ColonyNumber::money);
    INFO(money);
    constexpr std::size_t kBad = 21;
    const auto words = g->session.assets->r_strings();
    REQUIRE(words);
    const int taken = economy.money_breakdown(colony).government;
    CHECK(taken < 0);
    CHECK(money.find(std::format("\t{}\t{}\n", taken, std::string{*(*words)->at(kBad)})) != std::string::npos);
    g.reset();
    fs::remove_all(folder);
}
