// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What comes along (#2488) through a whole campaign in the program, without the player's data: three maps in a row, a
// save in the middle, the file of the run, a second try, the page before the briefing, and a campaign without it.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../src/app/src/campaign_boxes.hpp"
#include "../../src/app/src/campaign_runs.hpp"
#include "../../src/app/src/campaign_start.hpp"
#include "../campaign/campaign_support.hpp"
#include "../new_game_input.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/campaign/bag.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "running_game.hpp"

using namespace openmoo2;
using campaign::Bag;
namespace fs = std::filesystem;

namespace {

constexpr int kTreasury = 0x32, kTech = 0x117, kExperience = 0x24, kStatus = 0x39, kEmployer = 0x3A;

// Three maps behind each other, each won after two turns. The second one takes a part of everything, the third all.
std::string three_maps(bool along) {
    std::string json =
        test::with(test::small_campaign(), ", \"until_turn\": { \"easy\": 30, \"normal\": 20, \"hard\": 10 }", "");
    json = test::with(json, "\"is\": \"owns_systems\", \"who\": \"player\", \"count\": 3 }, \"hold_turns\": 2",
                      "\"is\": \"turn_reached\", \"turn\": 2 }");
    json = test::with(json, "\"to\": \"good\"", "\"to\": \"second\"");
    const auto map = [](const std::string& id, const std::string& bring, const std::string& to) {
        return "{ \"id\": \"" + id + R"(", "kind": "map", "title": "first.title",
"galaxy": { "source": "generated", "seed": 7, "size": 0 },
"empires": [{ "id": "player", "control": "human" }, { "id": "rival", "control": "computer" }], )" +
               bring + R"("goals": [{ "id": "go", "need": "required", "when": { "is": "turn_reached", "turn": 2 } }],
"failures": [{ "id": "poor", "when": { "not": { "is": "treasury", "who": "player", "at_least": 1 } } }],
"links": [{ "on": "won", "to": ")" +
               to + "\" }] },\n";
    };
    const std::string some =
        R"("bring": { "money": { "percent": 50, "max": 300 }, "technologies": { "max_cost": 150 }, "leaders": { "choose": 1 } }, )";
    const std::string all = R"("bring": { "money": {}, "technologies": {}, "leaders": {} }, )";
    return test::with(
        json, "{ \"id\": \"good\"",
        map("second", along ? some : "", "third") + map("third", along ? all : "", "good") + "{ \"id\": \"good\"");
}

// The start of a map: a fresh galaxy, and what the campaign does with it.
void enter_map(app::Session& s, const std::shared_ptr<const campaign::Package>& package, const campaign::Run& run) {
    auto built = save::build_new_game_save(test::make_input(3, 0, 1, 1207), "new");
    REQUIRE(built.has_value());
    auto game = std::make_shared<save::SaveFile>(std::move(*built));
    sim::MissionStep first;
    auto prepared = app::prepare_campaign_map(s, package, run, *game, first);
    INFO((prepared ? std::string{} : prepared.error()));
    REQUIRE(prepared.has_value());
    s.save = game;
    s.campaign = *prepared;
    s.in_game = true;
}

template <class Change>
void change(app::Session& s, Change what) {
    auto game = std::make_shared<save::SaveFile>(*s.save);
    auto state = save::to_turn_state(*game, "s");
    REQUIRE(state.has_value());
    what(*state);
    REQUIRE_FALSE(save::apply_turn_state(*game, *state, "s").has_value());
    s.save = game;
}
sim::TurnState state_of(const app::Session& s) {
    auto state = save::to_turn_state(*s.save, "s");
    REQUIRE(state.has_value());
    return std::move(*state);
}
std::int64_t money(const app::Session& s) {
    return static_cast<std::int32_t>(state_of(s).players.u32(0, kTreasury));
}
std::vector<int> serving(const app::Session& s) {
    const sim::TurnState state = state_of(s);
    std::vector<int> out;
    for (int l = 0; l < state.leaders.count(); ++l) {
        if (state.leaders.i8(l, kEmployer) == 0 && state.leaders.u8(l, kStatus) <= 1) {
            out.push_back(l);
        }
    }
    return out;
}
void serve(sim::TurnState& state, int leader, int experience) {
    state.leaders.w8(leader, kStatus, 0);
    state.leaders.w8(leader, kEmployer, 0);
    state.leaders.w16(leader, kExperience, experience);
}
// The two turns after which each map is won.
void play(app::Session& s) {
    for (int turn = 0; turn < 2; ++turn) {
        const std::string error = app::end_turn(s);
        INFO(error);
        REQUIRE(error.empty());
    }
    REQUIRE(app::campaign_map_ended(s));
}
int experience_in(const Bag& bag, int leader) {
    const auto found = std::ranges::find(bag.leaders, leader, &campaign::BagLeader::number);
    return found == bag.leaders.end() ? -1 : found->experience;
}

std::shared_ptr<const campaign::Package> package_of(const std::string& json) {
    const auto package = campaign::open_package(test::small_files(json));
    if (!package) {
        FAIL(campaign::sentences_of(package.error()));
    }
    return *package;
}

// Two technologies the new game does not give: one below the limit of the second map, one above it.
std::pair<int, int> cheap_and_dear(const app::Session& s) {
    const sim::TurnState state = state_of(s);
    const auto rules = sim::TurnRules::from_rule_file(
        *content::load_rule_set(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet));
    REQUIRE(rules.has_value());
    std::pair<int, int> out{-1, -1};
    for (int t = 1; t < 200; ++t) {
        const auto cost = campaign::technology_cost(rules->research, t);
        if (cost && state.players.u8(0, kTech + t) != 3) {
            (*cost <= 150 ? out.first : out.second) = t;
        }
    }
    REQUIRE((out.first > 0 && out.second > 0));
    return out;
}

}  // namespace

TEST_CASE("campaign bag in the program: three maps in a row, through saves and the file of the run (#2488)",
          "[app][campaign][saves][runs]") {
    auto g = test::saves::running_game("campaign-bag", save::SidecarMode::modern);
    app::Session& s = g.session;
    const auto package = package_of(three_maps(true));
    enter_map(s, package, campaign::start_run(*package, campaign::Level::normal, 5));
    CHECK(s.campaign->along.empty());
    app::note_station(s, *package, s.campaign->run, {.ruler = "R"});
    const std::pair<int, int> prices = cheap_and_dear(s);
    const int cheap = prices.first, dear = prices.second;
    const std::int64_t usual = money(s);
    play(s);
    change(s, [&](sim::TurnState& state) {
        state.players.w32(0, kTreasury, 1000);
        state.players.w8(0, kTech + cheap, 3);
        state.players.w8(0, kTech + dear, 3);
        serve(state, 30, 70);
        serve(state, 31, 700);
    });

    // The end of the first map fills the bag; the file of the run has it before anything is told.
    const campaign::Run second = app::after_running_map(s).next;
    CHECK(second.station == "second");
    CHECK(second.bag.money == 1000);
    CHECK(experience_in(second.bag, 30) == 70);
    CHECK(experience_in(second.bag, 31) == 700);
    CHECK(std::ranges::find(second.bag.technologies, dear) != second.bag.technologies.end());
    app::note_ended_map(s);
    const auto stored = app::stored_runs(s);
    REQUIRE(stored.size() == 1);
    CHECK(stored.front().file.last() == second);

    // The second map takes its part; a leader is there once, although this map had offered him to somebody.
    enter_map(s, package, stored.front().file.last());
    const Bag along = s.campaign->along;
    CHECK(along.money == 300);
    CHECK(money(s) == usual + 300);
    CHECK(along.leaders == std::vector<campaign::BagLeader>{{31, 700}});
    CHECK(serving(s) == std::vector<int>{31});
    CHECK(std::ranges::find(along.technologies, cheap) != along.technologies.end());
    CHECK(std::ranges::find(along.technologies, dear) == along.technologies.end());
    CHECK(state_of(s).players.u8(0, kTech + cheap) == 3);
    CHECK(state_of(s).players.u8(0, kTech + dear) != 3);

    // In a save and out of it.
    REQUIRE(app::end_turn(s).empty());
    REQUIRE(app::save_to_slot(s, 3, "middle").empty());
    const fs::path file = app::game_save_path(s, s.save_dir, "SAVE3");
    const auto map = app::load_into_session(g.options, s, file);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    REQUIRE(s.campaign);
    CHECK(s.campaign->along == along);
    CHECK(s.campaign->run == second);

    // A second try begins with the same bag, and gives the same.
    const auto lost = std::make_shared<app::CampaignGame>(*s.campaign);
    lost->state.result = sim::kMissionLost;
    s.campaign = lost;
    change(s, [](sim::TurnState& state) {
        state.players.w32(0, kTreasury, 0);
        serve(state, 32, 5);
    });
    campaign::Run retry = app::after_running_map(s).next;
    CHECK(retry.station == "second");
    CHECK(retry.attempts == 2);
    CHECK(retry.bag == second.bag);
    enter_map(s, package, retry);
    CHECK(s.campaign->along == along);
    CHECK(money(s) == usual + 300);

    // What stayed behind is still there for the third map, with what the second one has brought.
    play(s);
    change(s, [](sim::TurnState& state) {
        state.players.w32(0, kTreasury, 40);
        serve(state, 33, 12);
    });
    const campaign::Run third = app::after_running_map(s).next;
    CHECK(third.station == "third");
    CHECK(third.bag.money == 700 + 40);
    CHECK(experience_in(third.bag, 30) == 70);   // as he was
    CHECK(experience_in(third.bag, 31) == 702);  // two turns more
    CHECK(experience_in(third.bag, 33) == 12);
    enter_map(s, package, third);
    CHECK(money(s) == usual + 740);
    CHECK(serving(s) == std::vector<int>{30, 31, 33});
    CHECK(state_of(s).players.u8(0, kTech + dear) == 3);
    play(s);
    CHECK(app::after_running_map(s).next.station == "good");
}

TEST_CASE("campaign bag in the program: a page tells what has come along, before the briefing (#2488)",
          "[app][campaign]") {
    auto g = test::saves::running_game("campaign-bag-page", save::SidecarMode::modern);
    app::Session& s = g.session;
    const auto package = package_of(three_maps(true));
    enter_map(s, package, campaign::start_run(*package, campaign::Level::normal, 5));
    const std::size_t without = app::briefing_boxes(s, *s.campaign).size();
    app::CampaignGame game = *s.campaign;
    game.along = {.money = 250, .technologies = {40}, .leaders = {{3, 70}, {5, 9}}};
    for (const Language language : {Language::english, Language::german}) {
        s.language = language;
        const bool german = language == Language::german;
        const std::vector<app::CampaignBox> boxes = app::briefing_boxes(s, game);
        REQUIRE(boxes.size() == without + 1);
        INFO(boxes[0].title << "\n" << boxes[0].text);
        CHECK(boxes[0].title == (german ? "Was mitkommt" : "What comes along"));
        CHECK(boxes[0].text.find("- 250 BC") != std::string::npos);
        CHECK(boxes[0].text.find(german ? "- 2 Anführer" : "- 2 leaders") != std::string::npos);
        CHECK(boxes[0].text.find(german ? "- 1 Technologie" : "- 1 technology") != std::string::npos);
        CHECK(app::goal_boxes(s, game).size() == app::goal_boxes(s, *s.campaign).size());
        const std::string research = german ? "- Die Forschung geht weiter" : "- Research goes on";
        CHECK(boxes[0].text.find(research) == std::string::npos);
        app::CampaignGame further = game;
        further.along.fields = {4};
        CHECK(app::briefing_boxes(s, further)[0].text.find(research) != std::string::npos);
    }
}

TEST_CASE("campaign bag in the program: what the next map takes away again has not come along (#2611)",
          "[app][campaign][saves]") {
    constexpr int kFieldState = 0xC4, kThere = 3;  // a technology that is known, a field that is finished
    auto g = test::saves::running_game("campaign-bag-lacks", save::SidecarMode::modern);
    app::Session& s = g.session;
    const auto has = [](const std::vector<int>& list, int n) { return std::ranges::find(list, n) != list.end(); };
    const auto plain = package_of(three_maps(true));
    enter_map(s, plain, campaign::start_run(*plain, campaign::Level::normal, 5));

    // Two technologies of different fields that the second map brings: it takes the first one away again.
    const auto rules = sim::TurnRules::from_rule_file(
        *content::load_rule_set(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet));
    REQUIRE(rules.has_value());
    const auto field_of = [&](int t) {
        return static_cast<int>(rules->research.app_field[static_cast<std::size_t>(t)]);
    };
    std::vector<int> cheap;
    const sim::TurnState fresh = state_of(s);
    for (int t = 1; t < 200; ++t) {
        const auto cost = campaign::technology_cost(rules->research, t);
        if (cost && *cost <= 150 && fresh.players.u8(0, kTech + t) != kThere &&
            std::ranges::none_of(cheap, [&](int other) { return field_of(other) == field_of(t); })) {
            cheap.push_back(t);
        }
    }
    REQUIRE(cheap.size() >= 2);
    const int taken = cheap[0], kept = cheap[1];
    std::string json = three_maps(true);
    constexpr std::string_view kHuman = "\"control\": \"human\"";
    const std::size_t at = json.find(kHuman, json.find("\"id\": \"second\""));
    REQUIRE(at != std::string::npos);
    json.insert(at + kHuman.size(), ", \"lacks\": [" + std::to_string(taken) + "]");
    const auto package = package_of(json);

    enter_map(s, package, campaign::start_run(*package, campaign::Level::normal, 5));
    play(s);
    change(s, [&](sim::TurnState& state) {
        for (const int t : {taken, kept}) {
            state.players.w8(0, kTech + t, kThere);
            state.players.w8(0, kFieldState + field_of(t), kThere);
        }
    });
    const campaign::Run second = app::after_running_map(s).next;
    REQUIRE(has(second.bag.technologies, taken));
    REQUIRE(has(second.bag.technologies, kept));
    enter_map(s, package, second);
    const Bag along = s.campaign->along;
    CHECK(state_of(s).players.u8(0, kTech + taken) != kThere);
    CHECK(state_of(s).players.u8(0, kTech + kept) == kThere);
    CHECK_FALSE(has(along.technologies, taken));
    CHECK(has(along.technologies, kept));
    CHECK_FALSE(has(along.fields, field_of(taken)));
    CHECK(has(along.fields, field_of(kept)));
    const std::string page = app::briefing_boxes(s, *s.campaign).at(0).text;
    INFO(page);
    CHECK(page.find("\n- " + std::to_string(along.technologies.size()) + " technolog") != std::string::npos);

    // In a save and out of it, and the third map brings it after all.
    REQUIRE(app::save_to_slot(s, 3, "lacks").empty());
    const auto map = app::load_into_session(g.options, s, app::game_save_path(s, s.save_dir, "SAVE3"));
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    REQUIRE(s.campaign);
    CHECK(s.campaign->along == along);
    play(s);
    const campaign::Run third = app::after_running_map(s).next;
    CHECK(has(third.bag.technologies, taken));
    enter_map(s, package, third);
    CHECK(has(s.campaign->along.technologies, taken));
    CHECK(state_of(s).players.u8(0, kTech + taken) == kThere);
}

TEST_CASE("campaign bag in the program: without \"bring\" nothing comes along and nothing is saved of it (#2488)",
          "[app][campaign][saves]") {
    auto g = test::saves::running_game("campaign-no-bag", save::SidecarMode::modern);
    app::Session& s = g.session;
    const auto package = package_of(three_maps(false));
    enter_map(s, package, campaign::start_run(*package, campaign::Level::normal, 5));
    const std::int64_t usual = money(s);
    play(s);
    change(s, [](sim::TurnState& state) { serve(state, 31, 700); });
    const campaign::Run second = app::after_running_map(s).next;
    CHECK(second.bag.empty());
    enter_map(s, package, second);
    CHECK(money(s) == usual);
    CHECK(serving(s).empty());
    save::Sidecar sidecar;
    app::write_campaign(s, s.save.get(), sidecar);
    for (const auto* lines : {&sidecar.campaign_run, &sidecar.campaign_map}) {
        CHECK(std::ranges::none_of(
            *lines, [](const std::string& l) { return l.starts_with("bag") || l.starts_with("along"); }));
    }
}

TEST_CASE("campaign bag in the program: a save with made-up lines about it is damaged, not a crash (#2488)",
          "[app][campaign][saves]") {
    auto g = test::saves::running_game("campaign-bag-damaged", save::SidecarMode::modern);
    app::Session& s = g.session;
    const auto package = package_of(three_maps(true));
    enter_map(s, package, campaign::start_run(*package, campaign::Level::normal, 5));
    save::Sidecar good;
    app::write_campaign(s, s.save.get(), good);
    const auto read = [&](const save::Sidecar& sidecar) {
        save::SaveFile game = *s.save;
        return app::read_campaign_game(s, sidecar, game).has_value();
    };
    REQUIRE(read(good));
    for (const std::string line : {"along money -5", "along leader 99 0", "along technologies 9,3", "along"}) {
        INFO(line);
        save::Sidecar bad = good;
        bad.campaign_map.push_back(line);
        CHECK_FALSE(read(bad));
        bad = good;
        bad.campaign_run.push_back("bag" + line.substr(5));
        CHECK_FALSE(read(bad));
    }
    save::Sidecar rich = good;  // the largest numbers there are
    rich.campaign_map.emplace_back("along money 1000000000");
    rich.campaign_run.emplace_back("bag money 1000000000");
    CHECK(read(rich));
}
