// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// opt.research.repeat_each_tech (#1692) in the running program, with the player's own data (the owner's PC only):
// - after every breakthrough of a field the scientist and the message log name the one new technology,
// - a hidden count of whole games of computer players with and without the rule:
//     MOO2_LBX_DIR=<data folder> OPENMOO2_RESEARCH_EACH="SEED TURNS TACTICAL FILE" openmoo2_tests "[.research-each]"
//   TACTICAL 1: with tactical combat, so all technologies are in the game and the computer players design their ships.
//   Empire 0 cannot choose, the first other one that could gets everything at once. Lines "ARM SEED TURN EMPIRE RACE
//   ..." go to FILE.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "../../src/app/src/turn_windows.hpp"
#include "../test_tmp.hpp"
#include "battle_play.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
using namespace openmoo2::test;

namespace {

constexpr const char* kOption = "opt.research.repeat_each_tech";
constexpr int kGone = 0x24, kControl = 0x28, kFieldState = 0xC4, kAppState = 0x117, kPoints = 0x1EB, kTarget = 0x321,
              kTargetApp = 0x322, kResearch = 0xAC, kLots = 0x8B4, kEverything = 0x8B5;
constexpr std::size_t kLotsPick = 0x8B4 - 0x89F, kFirstTechnologyName = 83;
constexpr int kKnown = 3, kDone = 3, kPlanner = 3;

std::shared_ptr<const content::GameRules> shipped_rules() {
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    return std::make_shared<const content::GameRules>(std::move(*loaded));
}

// A new game of the Remake with the recommended rules and `rule`, a way of the rule of this file (empty = off).
void begin(Game& g, const std::string& data, const std::shared_ptr<const content::GameRules>& rules,
           const fs::path& folder, std::uint32_t seed, const std::string& rule, const app::NewGameChoices& chosen,
           bool tactical = false) {
    g.options.data_dir = data;
    g.options.seed = seed;
    g.session.rules = rules;
    g.session.game_mode = save::SidecarMode::modern;
    g.session.program_mode = save::SidecarMode::modern;
    g.session.save_dir = folder;
    g.session.files = std::make_unique<content::DataFiles>(content::from_utf8(data));
    app::open_assets(g.session);
    g.session.new_game_rule_options = sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake,
                                                          sim::default_preset(sim::RuleMode::remake));
    if (!rule.empty()) {
        g.session.new_game_rule_options.push_back(rule);
        std::ranges::sort(g.session.new_game_rule_options);
    }
    sim::NewGameSettings s;
    s.players = 5;
    s.galaxy_size = 2;
    s.difficulty = 2;
    s.tactical_combat = tactical;
    const auto map = app::start_new_game(g.options, g.session, s, chosen);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map);
    REQUIRE(app::play_rules(g.session)->research.repeat_each_tech == !rule.empty());
}

// Changes the running game through its state.
template <class Change>
void change(app::Session& s, const Change& what) {
    auto next = std::make_shared<save::SaveFile>(*s.save);
    auto state = save::to_turn_state(*next, "one by one");
    REQUIRE(state);
    what(*state);
    REQUIRE_FALSE(save::apply_turn_state(*next, *state));
    s.save = next;
}

}  // namespace

TEST_CASE("research one by one: the scientist's sentence for a field that stays open (#1692)", "[app][research]") {
    CHECK(app::open_field_sentence("Field", false) == "Breakthrough: Field. The field has more to offer.");
    CHECK(app::open_field_sentence("Gebiet", true) ==
          render::utf8_to_font_text("Durchbruch: Gebiet. Das Gebiet hat noch mehr zu bieten."));
}

TEST_CASE("research one by one: the scientist and the message log name the one new technology (#1692)",
          "[app][reports][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto rules = shipped_rules();
    const fs::path folder = test::unique_root("openmoo2-one-by-one");
    fs::create_directories(folder);
    const int field = 5;  // an ordinary one with three technologies
    const auto& apps = rules->research.field_apps[field];
    REQUIRE(apps[2] > 0);
    Game g;
    begin(g, data, rules, folder, 1692, kOption, {.race = 0, .ruler_name = "RULER"});
    app::Session& s = g.session;
    s.comforts = ComfortFeatures{};
    const int me = s.viewer;
    const auto names = s.assets->tech_names();
    REQUIRE(names);
    const auto name_of = [&](int app) {
        return app::data_name(s, (**names)[kFirstTechnologyName + static_cast<std::size_t>(app)]);
    };
    g.stack.set_fade_speed(0);
    for (std::size_t i = 0; i < 3; ++i) {
        CAPTURE(i);
        s.language = i == 1 ? Language::german : Language::english;
        change(s, [&](sim::TurnState& t) {
            t.players.w8(me, kFieldState + field, 2);
            for (std::size_t k = i; k < 3; ++k) {
                t.players.w8(me, kAppState + apps[k], 1);
            }
            t.players.w8(me, kTarget, field);
            t.players.w8(me, kTargetApp, apps[i]);
            t.players.w32(me, kPoints, 1'000'000);
        });
        REQUIRE(app::end_turn(s).empty());
        std::vector<std::string> told;
        for (const app::CollectedEvent& e : app::collect_turn_events(s).events) {
            if (e.event.kind == EventKind::research) {
                told.push_back(e.event.text);
            }
        }
        REQUIRE(told.size() == 1);
        INFO(told.front());
        CHECK(told.front().starts_with(i == 1 ? "Neue Technologie: " : "New technology: "));
        for (std::size_t k = 0; k < 3; ++k) {
            CHECK((told.front().find(name_of(apps[k])) != std::string::npos) == (k == i));
        }
        // The scientist comes before the choice, also while the field stays open.
        auto map = app::build_galaxy_map(s, "one by one");
        REQUIRE(map);
        app::arm_research_prompt(s, **map);
        if (i == 0) {
            g.stack.push(std::move(*map));
        } else {
            g.stack.request(ui::Transition::restart(std::move(*map)));
        }
        bool scientist = false;
        for (int n = 0; n < 400 && !scientist; ++n) {
            g.stack.tick();
            scientist = g.shown() == "science";  // its sentence is looked at in pictures
            if (!scientist && g.shown() != "galaxy-map") {
                g.click({320, 240});  // another window of the turn
            }
        }
        CHECK(scientist);
    }
    fs::remove_all(folder);
}

TEST_CASE("research one by one: whole games of computer players with and without the rule (#1692)",
          "[.research-each]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string what = content::environment_variable("OPENMOO2_RESEARCH_EACH");
    if (data.empty() || what.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_RESEARCH_EACH is not set");
    }
    std::uint32_t seed = 0;
    int turns = 0;
    int tactical = 0;
    std::string file;
    std::istringstream words(what);
    REQUIRE(words >> seed >> turns >> tactical >> file);
    const auto rules = shipped_rules();
    const fs::path folder = test::unique_root("openmoo2-research-each-" + std::to_string(seed));
    fs::create_directories(folder);
    std::ofstream out(file, std::ios::app);
    REQUIRE(out);
    // Empire 0: a race of its own that cannot choose and has nothing else.
    std::array<std::int8_t, sim::kPickBytes> picks{};
    picks[0] = 2;  // the ordinary government
    picks[kLotsPick] = 1;
    app::NewGameChoices chosen{.race = 0, .ruler_name = "RULER"};
    chosen.custom_picks = picks;
    chosen.custom_name = "LOTS";
    for (const std::string arm : {"off", "full", "half"}) {
        const std::string rule = arm == "off" ? "" : arm == "full" ? kOption : std::string{kOption} + "_half";
        INFO("arm " << arm << ", seed " << seed);
        Game g;
        begin(g, data, rules, folder, seed, rule, chosen, tactical == 1);
        // Nobody is human; one empire that could choose gets everything at once, no other does.
        sim::TurnHooks first;
        first.before_step = [](sim::TurnState& t, int step) {
            if (step != 1) {
                return;
            }
            REQUIRE(t.players.u8(0, kLots) == 1);
            t.players.w8(0, kControl, kPlanner);
            bool given = false;
            for (int p = 0; p < t.num_players; ++p) {
                const bool gets = !given && t.players.u8(p, kLots) == 0;
                t.players.w8(p, kEverything, gets ? 1 : 0);
                given = given || gets;
            }
            REQUIRE(given);
        };
        std::vector<int> idle(5);     // turns in a row without a target
        std::vector<int> longest(5);  // the most of them
        std::string stopped;
        for (int turn = 1; turn <= turns && stopped.empty(); ++turn) {
            const std::string error = app::end_turn(g.session, turn == 1 ? first : sim::TurnHooks{});
            if (!error.empty()) {
                stopped = "error " + error;
                break;
            }
            g.session.pending_reports.clear();
            g.session.pending_news.clear();
            g.session.pending_effects.clear();
            g.session.pending_invaders.reset();
            g.session.game_end.reset();
            const auto t = save::to_turn_state(*g.session.save, "count");
            REQUIRE(t.has_value());
            int alive = 0;
            for (int p = 0; p < t->num_players; ++p) {
                const auto at = static_cast<std::size_t>(p);
                const bool here = t->players.u8(p, kGone) == 0;
                alive += here ? 1 : 0;
                // A breakthrough leaves none until the next turn begins: only two turns in a row are idle ones.
                const int target = t->players.u8(p, kTarget);
                const bool none = target == 0 || t->players.u8(p, kFieldState + target) == kDone;
                idle[at] = here && none ? idle[at] + 1 : 0;
                longest[at] = std::max(longest[at], idle[at]);
                if (turn % 50 != 0) {
                    continue;
                }
                int known = 0;
                int closed = 0;
                int levels = 0;
                for (int a = 1; a < 0xCC; ++a) {
                    known += t->players.u8(p, kAppState + a) == kKnown ? 1 : 0;
                }
                for (int f = 1; f < sim::kUnreachableField; ++f) {
                    closed += t->players.u8(p, kFieldState + f) == kDone ? 1 : 0;
                }
                for (int f = sim::kFirstRepeatField; f < 0x53; ++f) {
                    levels += t->players.u8(p, 0x1D1 + f);
                }
                std::string race = "chooses";
                if (t->players.u8(p, kLots) != 0) {
                    race = "lots";
                } else if (t->players.u8(p, kEverything) != 0) {
                    race = "everything";
                }
                out << arm << ' ' << seed << ' ' << turn << ' ' << p << ' ' << race << ' ' << (here ? "in" : "out")
                    << " known " << known << " closed " << closed << " levels " << levels << " points "
                    << t->players.i16(p, kResearch) << " idle " << longest[at] << '\n';
            }
            if (alive <= 1) {
                stopped = "alone";
            }
        }
        out << arm << ' ' << seed << " end " << (stopped.empty() ? "turns" : stopped) << '\n';
        out.flush();
        CHECK(stopped.find("error") == std::string::npos);
    }
    fs::remove_all(folder);
}
