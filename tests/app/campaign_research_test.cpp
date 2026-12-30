// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What research may do on a map of a campaign (#2502) in the program, without the player's data: the locks of the
// start, a save in the middle, an event that frees a technology, the tree that shows it, and a map that says nothing.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <utility>

#include "../campaign/campaign_support.hpp"
#include "../new_game_input.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/tech_tree.hpp"
#include "running_game.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr int kField = 0xC4, kTech = 0x117, kOffered = 1, kOpen = 2;

std::shared_ptr<const campaign::Package> package_of(const std::string& json) {
    const auto package = campaign::open_package(test::small_files(json));
    if (!package) {
        FAIL(campaign::sentences_of(package.error()));
    }
    return *package;
}
save::SaveFile new_game() {
    auto built = save::build_new_game_save(test::make_input(3, 0, 1, 1207), "new");
    REQUIRE(built.has_value());
    return std::move(*built);
}
void enter_map(app::Session& s, const std::shared_ptr<const campaign::Package>& package, sim::MissionStep& first) {
    auto game = std::make_shared<save::SaveFile>(new_game());
    auto prepared =
        app::prepare_campaign_map(s, package, campaign::start_run(*package, campaign::Level::normal, 5), *game, first);
    INFO((prepared ? std::string{} : prepared.error()));
    REQUIRE(prepared.has_value());
    s.save = game;
    s.campaign = *prepared;
    s.in_game = true;
}
sim::TurnState state_of(const save::SaveFile& save) {
    auto state = save::to_turn_state(save, "s");
    REQUIRE(state.has_value());
    return std::move(*state);
}
// A technology that is on offer to the player at the start.
int on_offer(const save::SaveFile& save, const sim::ResearchRules& rules) {
    const sim::TurnState state = state_of(save);
    for (int t = 1; t < sim::kResearchApps; ++t) {
        const int field = rules.app_field[static_cast<std::size_t>(t)];
        if (state.players.u8(0, kTech + t) == kOffered && field > 0 && field < sim::kUnreachableField &&
            state.players.u8(0, kField + field) == kOpen) {
            return t;
        }
    }
    FAIL("nothing is on offer");
}
// How the tree shows the technology to the player.
sim::TreeAppState shown(const app::Session& s, const sim::ResearchRules& rules, int technology) {
    const auto state = save::to_research_state(*s.save);
    REQUIRE(state.has_value());
    for (const auto& branch : sim::tech_tree(rules, &*state, 0)) {
        for (const sim::TreeStep& step : branch) {
            for (const sim::TreeApp& app : step.apps) {
                if (app.app == technology) {
                    return app.state;
                }
            }
        }
    }
    FAIL("the tree has no technology " << technology);
}

}  // namespace

TEST_CASE("campaign research in the program: locked at the start, saved, loaded, and freed by an event (#2502)",
          "[app][campaign][research][saves]") {
    auto g = test::saves::running_game("campaign-research", save::SidecarMode::modern);
    app::Session& s = g.session;
    const auto rules = sim::TurnRules::from_rule_file(
        *content::load_rule_set(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet));
    REQUIRE(rules.has_value());
    const int technology = on_offer(new_game(), rules->research);
    const std::string number = std::to_string(technology);
    std::string json =
        test::with(test::small_campaign(), ", \"until_turn\": { \"easy\": 30, \"normal\": 20, \"hard\": 10 }", "");
    json = test::with(json, "\"places\": [", "\"research\": { \"locked\": [" + number + "] },\n\"places\": [");
    json = test::with(json, "\"nodes\": [", "\"research\": { \"endless\": false },\n\"nodes\": [");
    json = test::with(json, "\"turn\": 3 }", "\"turn\": 2 }");
    json = test::with(json, R"({ "do": "message", "from": "rival", "text": "hello" })",
                      R"({ "do": "allow", "kind": "technology", "number": )" + number + " }");
    sim::MissionStep first;
    enter_map(s, package_of(json), first);
    CHECK(std::ranges::count_if(first.journal, [](const std::string& l) {
              return l.starts_with("campaign limit_research") || l.starts_with("campaign lock_technology");
          }) == 2);
    CHECK(sim::technology_locked(state_of(*s.save).players, 0, technology));
    CHECK(sim::technology_locked(state_of(*s.save).players, 1, technology));
    CHECK(sim::technology_locked(state_of(*s.save).players, 0, 204));  // an endless level
    CHECK(shown(s, rules->research, technology) == sim::TreeAppState::locked);

    REQUIRE(app::end_turn(s).empty());
    REQUIRE(app::save_to_slot(s, 3, "middle").empty());
    const std::vector<std::uint32_t> marks = state_of(*s.save).players.marks();
    const auto map = app::load_into_session(g.options, s, app::game_save_path(s, s.save_dir, "SAVE3"));
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    REQUIRE(s.campaign);
    CHECK(state_of(*s.save).players.marks() == marks);
    CHECK(shown(s, rules->research, technology) == sim::TreeAppState::locked);

    REQUIRE(app::end_turn(s).empty());  // the event of turn 2
    CHECK_FALSE(sim::technology_locked(state_of(*s.save).players, 0, technology));
    CHECK(state_of(*s.save).players.u8(0, kTech + technology) == kOffered);
    CHECK(shown(s, rules->research, technology) == sim::TreeAppState::open);
    CHECK(sim::technology_locked(state_of(*s.save).players, 0, 204));  // that one stays
    REQUIRE(app::end_turn(s).empty());
}

TEST_CASE("campaign research in the program: the tree says where locks alone hold a branch (#2502)",
          "[app][campaign][research]") {
    using sim::TreeAppState;
    const auto held = [](const std::vector<std::vector<TreeAppState>>& fields) {
        std::vector<sim::TreeStep> branch;
        for (const auto& states : fields) {
            sim::TreeStep step;
            for (const TreeAppState state : states) {
                sim::TreeApp app;
                app.state = state;
                step.apps.push_back(app);
            }
            branch.push_back(step);
        }
        return sim::held_by_locks(branch);
    };
    CHECK(held({{TreeAppState::known, TreeAppState::passed_over}, {TreeAppState::locked}, {TreeAppState::locked}}));
    CHECK_FALSE(held({{TreeAppState::known}, {TreeAppState::locked}, {TreeAppState::open}}));  // it goes on behind
    CHECK_FALSE(held({{TreeAppState::researching, TreeAppState::locked}, {TreeAppState::locked}}));
    CHECK_FALSE(held({{TreeAppState::known}, {TreeAppState::never}}));  // finished without a lock
    CHECK_FALSE(held({}));
}

TEST_CASE("campaign research in the program: a map that says nothing has no locks and saves none (#2502)",
          "[app][campaign][research][saves]") {
    auto g = test::saves::running_game("campaign-no-locks", save::SidecarMode::modern);
    app::Session& s = g.session;
    sim::MissionStep first;
    enter_map(s, package_of(test::small_campaign()), first);
    CHECK(first.journal.empty());
    CHECK(state_of(*s.save).players.marks().empty());
    REQUIRE(app::end_turn(s).empty());
    save::Sidecar sidecar;
    app::write_campaign(s, s.save.get(), sidecar);
    CHECK(std::ranges::none_of(sidecar.campaign_map, [](const std::string& l) { return l.starts_with("research"); }));
    // Made-up lines are damage, not a crash.
    for (const std::string line : {"research 0 0 1", "research 99 0 1", "research 0 14 1"}) {
        INFO(line);
        save::Sidecar bad = sidecar;
        bad.campaign_map.push_back(line);
        save::SaveFile game = *s.save;
        const auto read = app::read_campaign_game(s, bad, game);
        CHECK(read.has_value() == (line != "research 99 0 1"));  // within the table they only lock something
    }
}
