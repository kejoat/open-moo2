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
#include "../../src/app/src/campaign_leaders.hpp"
#include "../../src/app/src/campaign_runs.hpp"
#include "../../src/app/src/campaign_start.hpp"
#include "../campaign/campaign_support.hpp"
#include "../new_game_input.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/campaign/bag.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/sim/campaign_fleet.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/endgame.hpp"
#include "openmoo2/sim/leader_orders.hpp"
#include "openmoo2/ui/leaders_screen.hpp"
#include "running_game.hpp"

using namespace openmoo2;
using campaign::Bag;
namespace fs = std::filesystem;

namespace {

constexpr int kTreasury = 0x32, kTech = 0x117, kExperience = 0x24, kStatus = 0x39, kEmployer = 0x3A;

// Three maps behind each other, each won after two turns. The second one takes a part of everything, the third all.
std::string three_maps(bool along, bool quiet_middle = false) {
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
    return test::with(json, "{ \"id\": \"good\"",
                      map("second", along && !quiet_middle ? some : "", "third") +
                          map("third", along ? all : "", "good") + "{ \"id\": \"good\"");
}

save::NewGameStateInput tactical_map() {
    sim::NewGameSettings settings;
    settings.players = 3;
    settings.galaxy_size = 0;
    settings.tech_level = 1;
    settings.tactical_combat = true;
    return test::make_input(settings, 1207, test::plain_picks());
}

// The start of a map: a fresh galaxy, and what the campaign does with it.
void enter_map(app::Session& s, const std::shared_ptr<const campaign::Package>& package, const campaign::Run& run,
               const save::NewGameStateInput& input = test::make_input(3, 0, 1, 1207), int known = 0,
               const std::vector<int>* marked = nullptr) {
    auto built = save::build_new_game_save(input, "new");
    REQUIRE(built.has_value());
    if (known > 0) {
        built->players[0].raw[static_cast<std::size_t>(kTech + known)] = 3;
    }
    auto game = std::make_shared<save::SaveFile>(std::move(*built));
    sim::MissionStep first;
    auto prepared = app::prepare_campaign_map(s, package, run, *game, first, marked);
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

// Extra orders of the second map, before its goals.
std::string middle(const std::string& orders) {
    return test::with(three_maps(true, true), R"("id": "second",)", R"("id": "second", )" + orders + ", ");
}

campaign::Run second_map(app::Session& s, const std::shared_ptr<const campaign::Package>& package, Bag bag) {
    enter_map(s, package, campaign::start_run(*package, campaign::Level::normal, 5));
    play(s);
    auto run = app::after_running_map(s).next;
    REQUIRE(run.station == "second");
    run.bag = std::move(bag);
    return run;
}

void save_and_load(test::saves::Game& g) {
    auto& s = g.session;
    REQUIRE(app::save_to_slot(s, 3, "campaign").empty());
    const auto loaded = app::load_into_session(g.options, s, app::game_save_path(s, s.save_dir, "SAVE3"));
    INFO((loaded ? std::string{} : loaded.error()));
    REQUIRE(loaded.has_value());
    REQUIRE(s.campaign);
}

void check_intro(app::Session& s, std::string_view item) {
    for (const Language language : {Language::english, Language::german}) {
        s.language = language;
        const auto boxes = app::briefing_boxes(s, *s.campaign);
        REQUIRE_FALSE(boxes.empty());
        CHECK(boxes.front().text.starts_with(language == Language::english
                                                 ? "At the start of this map you also receive:\n\n"
                                                 : "Zu Beginn dieser Karte erhältst du zusätzlich:\n\n"));
        CHECK(boxes.front().text.find(item) != std::string::npos);
    }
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

TEST_CASE("campaign bag: the choice shows every leader, including saved skills, across pages (#2524)",
          "[app][campaign][bag]") {
    auto g = test::saves::running_game("campaign-leader-pages", save::SidecarMode::modern);
    auto fonts = std::make_shared<render::FontSet>();
    auto& face = fonts->faces[ui::kNoticeFont];
    face.height = 13;
    face.vspace = 2;
    face.hspace = 1;
    face.advance.fill(6);
    auto names = std::make_shared<formats::StringTable>();
    names->strings.resize(725);
    names->strings[724] = "Example";
    sim::EconomyState state;
    campaign::LeaderChoice choice{.limit = 1, .places = {4, 4}};
    for (int id = 0; id < state.leaders.count(); ++id) {
        state.leaders.w8(id, 0, 'L');
        state.leaders.w8(id, 0x23, id % 2);
        choice.rows.push_back({{id, 60}, static_cast<std::size_t>(id % 2), true, id == 0});
    }
    choice.rows[41].leader.skills = {1, 0};  // the new map has drawn no such skill
    state.leaders.w32(0, 0x26, 0x40);        // the famous leader reduces the others' upkeep by 120
    state.leaders.w16(1, 0x32, 10);          // cost 200 at level two
    for (const Language language : {Language::english, Language::german}) {
        g.session.language = language;
        const bool de = language == Language::german;
        std::vector<int> accepted;
        app::LeaderBox box(
            g.session, nullptr, fonts, {.e = names}, choice, state, 0, ui::BoxPlace::screen,
            [&](const std::vector<int>& ids) {
                accepted = ids;
                return ui::Transition::stay();
            },
            [] { return ui::Transition::pop(); });
        const auto key = [&](ui::Key k) { return box.handle({.key = k}); };
        REQUIRE(box.pages().size() > 1);
        // The second click of a double click on the box before marks nobody and starts nothing (#2864).
        const render::Point start{box.layout().at.x + ui::kNoticeBoxWidth / 2,
                                  box.layout().at.y + 42 + box.layout().body_height - 3};
        for (int ticks = 0; ticks < ui::kMarkRestTicks; ++ticks) {
            (void)box.handle({.type = ui::InputEvent::Type::mouse_down, .pos = start});
            CHECK(accepted.empty());
            (void)box.tick();
        }
        (void)box.handle({.type = ui::InputEvent::Type::mouse_down, .pos = start});
        CHECK_FALSE(accepted.empty());
        accepted.clear();
        CHECK(box.layout().at.y >= 0);
        CHECK(box.layout().at.y + box.layout().body_height + ui::kNoticeExtra <= 480);
        std::vector<std::string> lines(choice.rows.size());
        for (const auto& page : box.pages()) {
            for (const auto& line : page) {
                if (line.option >= 0) {
                    lines.at(static_cast<std::size_t>(line.option)) += line.text + " ";
                }
            }
        }
        for (std::size_t i = 0; i < lines.size(); ++i) {
            CAPTURE(i, lines[i]);
            const auto kind =
                i % 2 == 0 ? (de ? "Schiffsoffizier" : "Ship officer") : (de ? "Kolonieführer" : "Colony leader");
            CHECK(lines[i].find(render::utf8_to_font_text(kind)) != std::string::npos);
            CHECK(lines[i].find(de ? "Stufe 2" : "Level 2") != std::string::npos);
            CHECK(lines[i].find(de ? "Unterhalt" : "Upkeep") != std::string::npos);
        }
        CHECK(lines[41].find("Example 4%") != std::string::npos);
        CHECK(lines[1].find("1 BC") != std::string::npos);
        CHECK(key(ui::Key::escape).kind == ui::Transition::Kind::pop);
        key(ui::Key::right);
        CHECK(box.shown_page() == 1);
        key(ui::Key::left);
        CHECK(box.shown_page() == 0);
        key(ui::Key::page_down);  // #2865
        CHECK(box.shown_page() == 1);
        key(ui::Key::page_up);
        CHECK(box.shown_page() == 0);
        key(ui::Key::space);
        CHECK(std::ranges::any_of(box.pages().front(), [](const ui::ChoiceLine& line) {
            return line.option == 1 && line.text.find("2 BC") != std::string::npos;
        }));
        for (int i = 1; i < state.leaders.count(); ++i) {
            key(ui::Key::down);
        }
        CHECK(box.shown_page() == static_cast<std::int64_t>(box.pages().size() - 1));
        key(ui::Key::up);
        key(ui::Key::space);
        key(ui::Key::enter);
        CHECK(accepted == std::vector<int>{state.leaders.count() - 2});
    }
}

TEST_CASE("campaign fleet: one page marks a ship with its officer or a ship alone", "[app][campaign][bag]") {
    auto g = test::saves::running_game("campaign-ships-page", save::SidecarMode::modern);
    auto fonts = std::make_shared<render::FontSet>();
    auto& face = fonts->faces[ui::kNoticeFont];
    face.height = 13;
    face.vspace = 2;
    face.advance.fill(6);
    campaign::LeaderChoice choice{.limit = 1, .places = {4, 4}};
    choice.ships = {{.design = {.name = "Courier"}, .experience = 200, .officer = 1},
                    {.design = {.name = "Ferry"}, .kind = 2}};
    choice.ship_limit = 1;
    choice.rows = {{{1, 60}, 0, true, true, 0}, {{-1, 0}, 0, true, false, 1}};
    // What becomes of the others, for leaders and ships each (#2863).
    for (const auto& [later, en, de] :
         {std::tuple{campaign::TakenBehind{true, true, false}, "The others wait for a later map.",
                     "Die übrigen warten auf eine spätere Karte."},
          std::tuple{campaign::TakenBehind{true, false, false}, "Only leaders wait for a later map.",
                     "Nur Anführer warten auf eine spätere Karte."},
          std::tuple{campaign::TakenBehind{false, true, true}, "Only ships wait for a later map.",
                     "Nur Schiffe warten auf eine spätere Karte."},
          // The ship with the officer can never come, the other one can (#2886).
          std::tuple{campaign::TakenBehind{.leaders = true, .ships = true, .officer_hull = -1},
                     "Not all of the others can wait.", "Nicht alle übrigen können warten."},
          std::tuple{campaign::TakenBehind{false, false, true}, "The others stay behind for good.",
                     "Die übrigen bleiben für immer zurück."}}) {
        for (const Language language : {Language::english, Language::german}) {
            g.session.language = language;
            auto open = choice;  // nobody is marked yet
            open.rows[0].marked = open.rows[1].marked = false;
            const app::LeaderBox box(g.session, nullptr, fonts, {}, open, {}, 0, ui::BoxPlace::screen, {}, {}, {},
                                     later);
            CHECK(box.about_others() == render::utf8_to_font_text(language == Language::german ? de : en));
            // The ship with the officer comes along: the others are the other ship, and it is asked for alone.
            const app::LeaderBox one(g.session, nullptr, fonts, {}, choice, {}, 0, ui::BoxPlace::screen, {}, {}, {},
                                     later);
            CHECK(one.about_others() ==
                  render::utf8_to_font_text(
                      language == Language::german
                          ? (later.ships ? "Die übrigen warten auf eine spätere Karte."
                                         : "Die übrigen bleiben für immer zurück.")
                          : (later.ships ? "The others wait for a later map." : "The others stay behind for good.")));
            auto alone = choice;  // no leader: what becomes of leaders says nothing
            alone.rows = {{{-1, 0}, 0, true, false, 0}, {{-1, 0}, 0, true, false, 1}};
            const app::LeaderBox ships(g.session, nullptr, fonts, {}, alone, {}, 0, ui::BoxPlace::screen, {}, {}, {},
                                       later);
            if (later.ships && later.officer_hull < 0) {
                CHECK(ships.about_others() == render::utf8_to_font_text(language == Language::german ? de : en));
                continue;  // the one with the officer cannot, the other one can
            }
            const bool wait = later.ships;
            CHECK(ships.about_others() ==
                  render::utf8_to_font_text(
                      language == Language::german
                          ? (wait ? "Die übrigen warten auf eine spätere Karte."
                                  : "Die übrigen bleiben für immer zurück.")
                          : (wait ? "The others wait for a later map." : "The others stay behind for good.")));
        }
    }
    for (const Language language : {Language::english, Language::german}) {
        g.session.language = language;
        std::vector<int> accepted;
        const bool signs = render::utf8_to_font_text("#") != "#";
        render::use_own_signs(true);
        app::LeaderBox box(
            g.session, nullptr, fonts, {}, choice, {}, 0, ui::BoxPlace::screen,
            [&](const std::vector<int>& ids) {
                accepted = ids;
                return ui::Transition::stay();
            },
            [] { return ui::Transition::pop(); });
        const auto key = [&](ui::Key k) { return box.handle({.key = k}); };
        std::string text;
        for (const auto& page : box.pages()) {
            for (const auto& line : page) {
                text += line.text + " ";
            }
        }
        const std::string number = "1. Courier";
        render::use_own_signs(signs);
        CHECK(text.find(number) != std::string::npos);
        CHECK(text.find("Courier") != std::string::npos);
        CHECK(text.find("Ferry") != std::string::npos);
        CHECK(text.find("200 XP") != std::string::npos);
        CHECK(box.layout().at.y + box.layout().body_height + ui::kNoticeExtra <= 480);
        key(ui::Key::enter);
        CHECK(accepted == std::vector<int>{1, -1});
        key(ui::Key::space);
        key(ui::Key::down);
        key(ui::Key::space);
        const auto& layout = box.layout();
        ui::InputEvent press;
        press.type = ui::InputEvent::Type::mouse_down;
        press.button = ui::MouseButton::left;
        press.pos = {layout.at.x + ui::kNoticeBoxWidth / 2, layout.at.y + 42 + layout.body_height - 3};
        for (int i = 0; i < ui::kMarkRestTicks; ++i) {
            (void)box.tick();
        }
        (void)box.handle(press);
        CHECK(accepted == std::vector<int>{-2});
        CHECK(key(ui::Key::escape).kind == ui::Transition::Kind::pop);
    }
}

TEST_CASE("campaign fleet: starting knowledge is settled before BUILD takes plans", "[app][campaign][bag]") {
    auto g = test::saves::running_game("campaign-plans", save::SidecarMode::modern);
    auto& s = g.session;
    auto json = middle(R"("bring":{"designs":true})");
    constexpr std::string_view human = R"("control": "human")";
    const auto at = json.find(human, json.find(R"("id": "second")"));
    REQUIRE(at != std::string::npos);
    json.insert(at + human.size(), R"(, "lacks": [14], "knows": [33])");
    const auto package = package_of(json);
    const auto second = second_map(s, package,
                                   {.designs = {{.design = {.name = "Yard"}, .source = 0},
                                                {.design = {.name = "Shield", .shield = 1}, .source = 1}}});
    enter_map(s, package, second, tactical_map(), 14);
    CHECK(s.campaign->along.designs == second.bag.designs);
    const auto state = state_of(s);
    CHECK(state.players.u8(0, 0x326) == 'Y');
    CHECK(state.players.u8(0, 0x326 + 99) == 'S');
    CHECK(state.players.u8(0, 0x326 + 99 + 0x12) == 1);
}

TEST_CASE("campaign fleet: names in the bag and arrivals change alphabets together", "[app][campaign][bag]") {
    Bag bag{.ships = {{.design = {.name = "Bl#te"}}}, .designs = {{.design = {.name = "Bl#te"}, .source = 0}}};
    auto along = bag;
    along.ships.front().source = 0;
    for (auto* list : {&bag, &along}) {
        app::turn_fleet_names(*list, DataLanguage::german, DataLanguage::english);
    }
    const auto name = render::turned_name("Bl#te", DataLanguage::german, DataLanguage::english);
    CHECK(name != "Bl#te");
    CHECK(bag.ships.front().design.name == name);
    CHECK(along.ships.front().design.name == name);
    CHECK(bag.designs.front().design.name == name);
    CHECK(bag.designs == along.designs);
    auto g = test::saves::running_game("campaign-refit-letters", save::SidecarMode::modern);
    auto game = *g.session.save;
    auto& words = game.campaign_marks.players;
    const auto first = static_cast<std::size_t>(sim::refit_mark(0));
    words.resize(first + sim::kRefitWords);
    words[first] = '#';
    words.back() = 0x01000000U;
    app::turn_names(game, DataLanguage::german, DataLanguage::english);
    CHECK(words[first] == static_cast<unsigned char>(name[2]));
    CHECK(words.back() == 0x01000000U);
}

TEST_CASE("campaign fleet: the command bill reflects the starting orders", "[app][campaign][bag]") {
    auto g = test::saves::running_game("campaign-fleet-cost", save::SidecarMode::modern);
    auto& s = g.session;
    const auto package = package_of(middle(R"("bring":{"ships":{"at_least":10,"reserve":"escort","group":"fleet"}},
        "designs":[{"id":"escort","name":"first.title","hull":2}],"at_start":[{"do":"remove_group","group":"fleet"}])"));
    const auto run = second_map(s, package, {});
    enter_map(s, package, run);
    CHECK(s.campaign->along.ships.size() == 10);
    CHECK(s.campaign->along.command_cost == state_of(s).players.u16(0, 0xBC));
    CHECK(s.campaign->along.command_cost == 0);
    // The page must not say that they are here, also after a load.
    CHECK(s.campaign->along.gone.size() == 10);
    save_and_load(g);
    CHECK(s.campaign->along.gone.size() == 10);
    for (const Language language : {Language::english, Language::german}) {
        s.language = language;
        const bool de = language == Language::german;
        const auto page = app::briefing_boxes(s, *s.campaign).front();
        INFO(page.text << "\n" << page.details);
        CHECK(page.text.find(de ? "10 Schiffe kamen mit, wurden aber" : "10 ships came along and were taken away") !=
              std::string::npos);
        CHECK(page.text.find(de ? "der Reserve" : "of the reserve") == std::string::npos);
        CHECK(page.details.find(de ? "ist hier" : "is here") == std::string::npos);
    }
}

TEST_CASE("campaign fleet: clearing the fleet of the new game spares the ships that came along (#2525)",
          "[app][campaign][bag]") {
    auto g = test::saves::running_game("campaign-fleet-cleared", save::SidecarMode::modern);
    auto& s = g.session;
    const auto package = package_of(middle(R"("bring":{"ships":{"at_least":2,"reserve":"escort"}},
        "designs":[{"id":"escort","name":"first.title","hull":1}],"at_start":[{"do":"remove_ships","who":"player"}])"));
    const auto run = second_map(s, package, {.ships = {{.design = {.name = "Veteran"}, .experience = 211}}});
    enter_map(s, package, run);
    REQUIRE(s.campaign->along.ships.size() == 2);
    CHECK(s.campaign->state.arrivals.empty());
    const auto names = [&] {
        std::vector<std::string> out;
        const auto state = state_of(s);
        for (int i = 0; i < state.num_ships; ++i) {
            if (state.ships.i8(i, 0x63) == s.campaign->mission.human && state.ships.u8(i, 0x64) == 0) {
                out.push_back(sim::fleet_record(state.ships, i).design.name);
            }
        }
        std::ranges::sort(out);
        return out;
    };
    CHECK(names() == std::vector<std::string>{"First", "Veteran"});
    // In a later event the same order means every ship without a group, as it always did.
    change(s, [&](sim::TurnState& state) {
        sim::MissionStep step;
        auto progress = s.campaign->state;
        CHECK(sim::carry_out_order(state, s.campaign->mission, progress,
                                   {.kind = sim::CampaignOrderKind::remove_ships, .who = s.campaign->mission.human},
                                   step, app::play_rules(s).get())
                  .empty());
    });
    CHECK(names().empty());
}

TEST_CASE("campaign fleet: a first-turn save keeps the ship, group and briefing, Classic refuses it",
          "[app][campaign][saves]") {
    auto g = test::saves::running_game("campaign-fleet", save::SidecarMode::modern);
    auto& s = g.session;
    const auto package = package_of(middle(R"("bring":{"ships":{"choose":1,"group":"fleet"},"designs":true})"));
    const auto run =
        second_map(s, package,
                   {.ships = {{.design = {.name = "Scout"}}, {.design = {.name = "Courier"}, .experience = 211}},
                    .designs = {{.design = {.name = "Plan"}, .source = 0}}});
    const std::vector<int> marked{-2};
    enter_map(s, package, run, tactical_map(), 0, &marked);
    const auto before = s.campaign->along;
    REQUIRE(before.ships.size() == 1);
    CHECK(before.ships.front().design.name == "Courier");
    save_and_load(g);
    CHECK(s.campaign->run == run);
    CHECK(s.campaign->chose_leaders);
    CHECK(s.campaign->along == before);
    CHECK(s.campaign->state.groups == std::vector<std::int64_t>{1});
    const auto state = state_of(s);
    CHECK(state.players.u8(0, 0x326) == 'P');
    for (int i = 0; i < state.num_ships; ++i) {  // it keeps a better drive after a load, too (#2885)
        CHECK(sim::ship_brought(state.ships, i) == (sim::ship_group(state.ships, i) == 0));
    }
    int arrivals = 0;
    for (int i = 0; i < state.num_ships; ++i) {
        if (sim::ship_group(state.ships, i) == 0) {
            ++arrivals;
            CHECK(state.ships.u16(i, 0x72) == 211);
        }
    }
    CHECK(arrivals == 1);
    for (const auto language : {Language::english, Language::german}) {
        s.language = language;
        auto map = *s.campaign;
        map.along.command_cost = 30;
        map.along.missing = 2;
        const auto boxes = app::briefing_boxes(s, map);
        REQUIRE_FALSE(boxes.empty());
        const bool de = language == Language::german;
        CHECK(
            boxes.front().text.starts_with(de ? "Zu Beginn dieser Karte erhältst du zusätzlich:\n\n- 1 Schiff: Courier"
                                              : "At the start of this map you also receive:\n\n- 1 ship: Courier"));
        CHECK(boxes.front().details.find("Courier") != std::string::npos);
        CHECK(boxes.front().details.find("Scout") != std::string::npos);
        CHECK(boxes.front().details.find(de ? "Entwurf 1: Plan ist hier" : "Design 1: Plan is here") !=
              std::string::npos);
        CHECK(boxes.front().text.find(de ? "30 BC je Spielzug" : "30 BC each turn") != std::string::npos);
        // No map behind this one takes ships (#2863).
        CHECK(boxes.front().text.find(de ? "keine spätere Karte mitnimmt:\n\n- 1 Schiff: nicht ausgewählt"
                                         : "as no later map takes them:\n\n- 1 ship: not chosen") != std::string::npos);
        CHECK(boxes.front().text.find(de ? "Auf eine spätere" : "Waiting for a later") == std::string::npos);
        CHECK(boxes.front().details.find(de ? "bleibt zurück: nicht ausgewählt" : "stays behind: not chosen") !=
              std::string::npos);
        auto lost = map;
        lost.run.bag.ships.front() = {.design = {.name = "Prize"}, .kind = -1};
        lost.along.ship_results.front() = sim::ShipPass::unsupported;
        const auto told = app::briefing_boxes(s, lost).front();
        CHECK(told.text.find(de ? "1 Schiff ist verloren: Nur der Name" : "1 ship is lost: only the name") !=
              std::string::npos);
        CHECK(told.details.find(de ? "Prize (0 XP) ist verloren" : "Prize (0 XP) is lost") != std::string::npos);
        CHECK(boxes.front().text.find(de ? "2 aus der Reserve" : "2 of the reserve") != std::string::npos);
        map.run.bag.ships.resize(5001, map.run.bag.ships.front());
        map.run.bag.ships.back().design.name = "Last";
        map.run.bag.ships[1].refitting = map.along.ships.front().refitting = true;
        map.along.ship_results.resize(5001, sim::ShipPass::left);
        const auto large = app::briefing_boxes(s, map);
        REQUIRE_FALSE(large.empty());
        CHECK(large.front().text.size() < 700);
        CHECK(large.front().text.find(de ? "5000 Schiffe: nicht" : "5000 ships: not") != std::string::npos);
        CHECK(large.front().text.find(de ? "vor dem Umbau, der nicht fertig wurde" : "before the unfinished refit") !=
              std::string::npos);
        CHECK(large.front().details.find("5001. Last") != std::string::npos);
        map.run.bag.given_up = 12;
        CHECK(app::briefing_boxes(s, map).front().text.find(de ? "12 deiner Schiffe mussten aufgegeben werden"
                                                               : "12 of your ships had to be given up") !=
              std::string::npos);
        map.run.bag.given_up = 1;
        CHECK(app::briefing_boxes(s, map).front().text.find(de ? "Eines deiner Schiffe musste aufgegeben werden: H"
                                                               : "One of your ships had to be given up: at") !=
              std::string::npos);
    }
    auto classic = test::saves::running_game("campaign-fleet-classic", save::SidecarMode::classic);
    const auto old = classic.session.save;
    CHECK_FALSE(app::load_into_session(classic.options, classic.session, app::game_save_path(s, s.save_dir, "SAVE3")));
    CHECK(classic.session.save == old);
    enter_map(s, package, run);
    CHECK(s.campaign->along.ships.front().design.name == "Courier");  // the better crew
}

TEST_CASE("campaign fleet: the first map that takes nobody any more says so in one sentence (#2863)",
          "[app][campaign][bag]") {
    auto g = test::saves::running_game("campaign-left-for-good", save::SidecarMode::modern);
    auto& s = g.session;
    const auto boxes = [&](const std::string& second, const std::string& third, const std::string& station, Bag bag) {
        auto json = test::with(three_maps(false), R"("id": "second",)", R"("id": "second", )" + second);
        json = test::with(json, R"("id": "third", "kind": "map",)", R"("id": "third", "kind": "map", )" + third);
        app::CampaignGame game;
        game.package = package_of(json);
        game.run = campaign::start_run(*game.package, campaign::Level::normal, 5);
        for (const std::string before : {"first", "second"}) {
            if (game.run.station != station) {
                game.run.results.push_back({.station = before, .result = "won", .turns = 2});
                game.run.station = before == "first" ? "second" : "third";
            }
        }
        REQUIRE(game.run.station == station);
        game.run.bag = std::move(bag);
        game.mission = campaign::make_mission(game.package->campaign, game.station().map, game.run.level);
        game.state = campaign::start_map(game.run, game.mission);
        std::string out;
        for (const auto& box : app::briefing_boxes(s, game)) {
            out += box.title + ": " + box.text + "\n";
        }
        return out;
    };
    const std::string all = R"("bring": { "leaders": {}, "ships": {} }, )",
                      none = R"("bring": { "leaders": { "choose": 0 }, "ships": { "choose": 0 } }, )";
    const Bag bag{.leaders = {{3, 50}}};
    for (const bool german : {false, true}) {
        s.language = german ? Language::german : Language::english;
        const std::string both = german ? "Was mitkommt: Deine Anführer und Schiffe bleiben zurück: Keine Karte"
                                        : "What comes along: Your leaders and ships stay behind: no map",
                          leaders = german ? "Was mitkommt: Deine Anführer bleiben zurück: Keine Karte"
                                           : "What comes along: Your leaders stay behind: no map",
                          ships = german ? "Deine Schiffe bleiben zurück" : "Your ships stay behind",
                          end = german ? "bleiben zurück" : "stay behind";
        // A map that takes nothing behind one that did. Ships would stand in the bag, and the report lists those.
        CHECK(boxes(all, "", "third", bag).find(leaders) != std::string::npos);
        CHECK(boxes(all, "", "third", {}).find(end) == std::string::npos);
        // The author has set the limits to 0, and no map before took anybody.
        CHECK(boxes("", none, "third", bag).find(both) != std::string::npos);
        CHECK(boxes("", none, "third", {}).find(ships) != std::string::npos);
        // A later map or this one takes them, or no map ever does.
        CHECK(boxes("", all, "second", bag).find(end) == std::string::npos);
        CHECK(boxes(none, all, "second", bag).find(end) == std::string::npos);
        CHECK(boxes("", all, "third", bag).find(end) == std::string::npos);
        CHECK(boxes("", "", "third", bag).find(end) == std::string::npos);
    }
}

TEST_CASE("campaign fleet: a ship waits only for a map that can take it (#2886)", "[app][campaign][bag]") {
    auto g = test::saves::running_game("campaign-never-taken", save::SidecarMode::modern);
    auto& s = g.session;
    using sim::ShipPass;
    const auto page = [&](const std::string& second, const std::string& third, Bag bag, std::vector<ShipPass> why) {
        auto json = test::with(three_maps(false), R"("id": "second",)", R"("id": "second", )" + second);
        json = test::with(json, R"("id": "third", "kind": "map",)", R"("id": "third", "kind": "map", )" + third);
        app::CampaignGame game;
        game.package = package_of(json);
        game.run = campaign::start_run(*game.package, campaign::Level::normal, 5);
        game.run.results.push_back({.station = "first", .result = "won", .turns = 2});
        game.run.station = "second";
        game.run.bag = std::move(bag);
        game.along.ship_results = std::move(why);
        game.mission = campaign::make_mission(game.package->campaign, game.station().map, game.run.level);
        game.state = campaign::start_map(game.run, game.mission);
        const auto box = app::briefing_boxes(s, game).front();
        return box.text + "\n" + box.details;
    };
    const auto has = [](const std::string& text, std::string_view part) { return text.find(part) != text.npos; };
    const std::string ships = R"("bring": { "ships": {} }, )",
                      small = R"("bring": { "leaders": {}, "ships": { "max_hull": 2 } }, )",
                      leaders = R"("bring": { "leaders": {} }, )",
                      both = R"("bring": { "leaders": {}, "ships": {} }, )";
    const Bag with_officer{.leaders = {{3, 50}}, .ships = {{.design = {.name = "Flag"}, .officer = 3}}};
    for (const bool de : {false, true}) {
        CAPTURE(de);
        s.language = de ? Language::german : Language::english;
        const std::string stays = de ? "Zurück bleibt, was" : "Staying behind, as",
                          waits = de ? "Auf eine spätere Karte warten" : "Waiting for a later map",
                          officer = de ? "1 Schiff: der Offizier kann nicht" : "1 ship: the officer cannot",
                          size = de ? "1 Schiff: zu groß" : "1 ship: too large",
                          one_stays = de ? "bleibt zurück: " : "stays behind: ",
                          one_waits = de ? "wartet: " : "waits: ";
        // No later map takes leaders, so the pair never comes.
        std::string text = page(ships, ships, with_officer, {ShipPass::officer});
        INFO(text);
        CHECK((has(text, stays) && has(text, officer) && has(text, one_stays)));
        CHECK_FALSE((has(text, waits) || has(text, one_waits)));
        // One does: now they wait, the leader as well.
        text = page(ships, both, with_officer, {ShipPass::officer});
        CHECK((has(text, waits) && has(text, one_waits)));
        CHECK_FALSE((has(text, stays) || has(text, one_stays)));
        // It takes leaders, but no ships any more: the officer goes there alone, the ship stays.
        text = page(ships, leaders, with_officer, {ShipPass::officer});
        CHECK((has(text, waits) && has(text, stays) && has(text, one_stays)));
        // Too large for this map and for every later one. A smaller one beside it that was not chosen waits.
        Bag fleet = with_officer;
        fleet.ships.front().design = {.name = "Giant", .hull = 3, .picture = 24};
        fleet.ships.push_back({.design = {.name = "Courier"}});
        text = page(small, small, fleet, {ShipPass::size, ShipPass::left});
        INFO(text);
        CHECK((has(text, stays) && has(text, size) && has(text, waits)));
        CHECK(text.find(waits) < text.find(stays));
        CHECK(text.find(stays) < text.find(size));
        CHECK(has(text, de ? "Courier (0 XP) wartet: " : "Courier (0 XP) waits: "));
        CHECK(has(text, de ? "(0 XP) bleibt zurück: zu groß" : "(0 XP) stays behind: too large"));
        // Of one reason one can wait and one cannot.
        text = page(small, both, fleet, {ShipPass::space, ShipPass::space});
        CHECK_FALSE(has(text, stays));
        text = page(small, small, fleet, {ShipPass::space, ShipPass::space});
        CHECK((has(text, stays) && has(text, waits)));
    }
}

TEST_CASE("campaign fleet: the page says nothing waits that no later map can ever take (#3017)",
          "[app][campaign][bag]") {
    auto g = test::saves::running_game("campaign-never-takes", save::SidecarMode::modern);
    auto& s = g.session;
    const int computer = app::new_game_rules(s)->design.computer[1][0];  // the technology of the first computer
    REQUIRE(computer > 0);
    const std::string all = R"("bring": { "leaders": {}, "ships": {}, "designs": true }, )";
    // The second map is played, the third is the only later one.
    const auto page = [&](const std::string& third, const Bag& bag, std::vector<sim::ShipPass> ships,
                          std::vector<sim::ShipPass> designs) {
        auto json = test::with(three_maps(false), R"("id": "second",)", R"("id": "second", )" + all);
        json = test::with(json, R"("id": "third", "kind": "map",)", R"("id": "third", "kind": "map", )" + third);
        app::CampaignGame game;
        game.package = package_of(json);
        game.run = campaign::start_run(*game.package, campaign::Level::normal, 5);
        game.run.results.push_back({.station = "first", .result = "won", .turns = 2});
        game.run.station = "second";
        game.run.bag = bag;
        game.along.ship_results = std::move(ships);
        game.along.design_results = std::move(designs);
        game.mission = campaign::make_mission(game.package->campaign, game.station().map, game.run.level);
        game.state = campaign::start_map(game.run, game.mission);
        const auto box = app::briefing_boxes(s, game).front();
        return box.text + "\n" + box.details;
    };
    const auto has = [](const std::string& text, std::string_view part) { return text.find(part) != text.npos; };
    const sim::FleetShip smart{.design = {.name = "Smart", .computer = 1}};
    const Bag parts{.ships = {smart}, .designs = {smart}};
    const Bag story{.leaders = {{3, 50}}, .ships = {{.design = {.name = "Flag"}, .officer = 3}}};
    const Bag plans{.designs = {{.design = {.name = "Plan"}, .source = 0}}};
    using enum sim::ShipPass;
    for (const bool de : {false, true}) {
        CAPTURE(de);
        s.language = de ? Language::german : Language::english;
        const std::string stays = de ? "Zurück bleibt, was" : "Staying behind, as",
                          waits = de ? "Auf eine spätere Karte warten" : "Waiting for a later map";
        const auto check = [&](const std::string& free, const std::string& never, const Bag& bag,
                               const std::vector<sim::ShipPass>& ships, const std::vector<sim::ShipPass>& designs) {
            std::string text = page(all + free, bag, ships, designs);
            INFO(text);
            CHECK((has(text, waits) && !has(text, stays)));
            text = page(all + never, bag, ships, designs);
            INFO(text);
            CHECK((has(text, stays) && !has(text, waits)));
            CHECK_FALSE(has(text, de ? " wartet: " : " waits: "));
        };
        check("", R"("research": { "locked": [)" + std::to_string(computer) + "] }, ", parts, {locked}, {locked});
        check("", R"("reserved_leaders": [3], )", story, {officer}, {});
        check("", R"("game": { "tactical_combat": false }, )", plans, {}, {unsupported});
    }
}

TEST_CASE("campaign: a talk on the second map gives a reserved leader and frees another (#2543)",
          "[app][campaign][saves]") {
    auto g = test::saves::running_game("campaign-reserved", save::SidecarMode::modern);
    auto& s = g.session;
    const auto package =
        package_of(test::with(middle(R"("reserved_leaders": [0, 31, 32, 66], "bring": { "leaders": { "choose": 1 } },
                   "briefing": { "scene": "offer" })"),
                              R"("nodes": [)", R"("scenes": [{ "id": "offer", "talk": [{ "text": "first.title" }],
          "answers": [{ "id": "yes", "text": "good.title", "then": [
            { "do": "give_leader", "who": "rival", "number": 31 },
            { "do": "allow", "kind": "leader", "number": [0, 32] },
            { "do": "forbid", "kind": "leader", "number": 42 }] },
            { "id": "no", "text": "bad.title" }] }], "nodes": [)"));
    const auto run = second_map(s, package, {.leaders = {{30, 70}, {31, 700}}});
    enter_map(s, package, run);
    CHECK(serving(s) == std::vector<int>{30});
    save_and_load(g);
    for (const int leader : {0, 31, 32, 66}) {
        CHECK(sim::leader_reserved(state_of(s).players, leader));
    }
    REQUIRE(app::answer_campaign(s, 0, 0).empty());
    save_and_load(g);
    const auto game = state_of(s);
    CHECK(game.leaders.i8(31, kEmployer) == 1);
    CHECK(game.leaders.u8(31, kStatus) == 0);
    for (const int leader : {0, 31, 32}) {
        CHECK_FALSE(sim::leader_reserved(game.players, leader));
    }
    CHECK(sim::leader_reserved(game.players, 42));
    CHECK(sim::leader_reserved(game.players, 66));
    enter_map(s, package, run);
    CHECK(sim::leader_reserved(state_of(s).players, 31));
    CHECK_FALSE(sim::leader_reserved(state_of(s).players, 42));
}

TEST_CASE("campaign bag: a first-turn save keeps the choice, a retry starts over (#2524)", "[app][campaign][saves]") {
    auto g = test::saves::running_game("campaign-pick", save::SidecarMode::modern);
    auto& s = g.session;
    const auto package = package_of(three_maps(true));
    const auto run = second_map(s, package, {.leaders = {{30, 70}, {31, 700}}});
    std::vector<int> marked{30};
    SECTION("take the less experienced leader") {}
    SECTION("leave both behind") {
        marked.clear();
    }
    enter_map(s, package, run, test::make_input(3, 0, 1, 1207), 0, &marked);
    CHECK(serving(s) == marked);
    save::Sidecar parts;
    app::write_campaign(s, s.save.get(), parts);
    REQUIRE(parts.campaign_pick.size() == marked.size() + 1);
    CHECK(parts.campaign_pick.front() == "map second 1 1");
    if (!marked.empty()) {
        CHECK(parts.campaign_pick.back() == "leader 30");
    }
    save_and_load(g);
    CHECK(s.campaign->chose_leaders);
    CHECK(s.campaign->run == run);
    CHECK(serving(s) == marked);
    auto classic = test::saves::running_game("campaign-pick-classic", save::SidecarMode::classic);
    const auto before = classic.session.save;
    const auto file = app::game_save_path(s, s.save_dir, "SAVE3");
    CHECK_FALSE(app::load_into_session(classic.options, classic.session, file));
    CHECK(classic.session.save == before);
    CHECK_FALSE(classic.session.campaign);

    for (const bool old : {true, false}) {
        parts.campaign_pick.clear();
        if (!old) {
            parts.campaign_pick = {"map second 2 1", "leader 31"};  // another attempt
        }
        auto saved = *s.save;
        const auto loaded = app::read_campaign_game(s, parts, saved);
        REQUIRE(loaded);
        REQUIRE(*loaded);
        CHECK_FALSE((*loaded)->chose_leaders);
        CHECK((*loaded)->along == s.campaign->along);
    }
    auto lost = std::make_shared<app::CampaignGame>(*s.campaign);
    lost->state.result = sim::kMissionLost;
    s.campaign = lost;
    const auto retry = app::after_running_map(s).next;
    CHECK(retry.attempts == 2);
    CHECK(retry.bag == run.bag);
    enter_map(s, package, retry);
    CHECK(serving(s) == std::vector<int>{31});
}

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
    CHECK(second.bag.ships.empty());
    CHECK(second.bag.designs.empty());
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

TEST_CASE("campaign save: a random project survives a lock, a load and a release", "[app][campaign][saves]") {
    constexpr int kRandom = 0x8B4, kTarget = 0x321, kTargetApp = 0x322, kPoints = 0x1EB;
    auto g = test::saves::running_game("campaign-offers", save::SidecarMode::modern);
    auto& s = g.session;
    const auto package = package_of(three_maps(false));
    enter_map(s, package, campaign::start_run(*package, campaign::Level::normal, 5));
    const auto lock = [&](sim::TurnState& state, bool hold) {
        sim::MissionState mission = s.campaign->state;
        sim::MissionStep step;
        REQUIRE(sim::carry_out_order(
                    state, s.campaign->mission, mission,
                    {.kind = sim::CampaignOrderKind::lock_technology, .who = 0, .number = 13, .hold = hold}, step,
                    app::play_rules(s).get())
                    .empty());
    };
    change(s, [&](sim::TurnState& state) {
        state.players.w8(0, kRandom, 1);
        state.players.w8(0, kTech + 66, 0);
        lock(state, true);
        REQUIRE(state.players.u8(0, kTech + 66) == 1);
        state.players.w8(0, kTarget, 4);
        state.players.w8(0, kTargetApp, 66);
        state.players.w32(0, kPoints, 37);
    });
    const auto reload = [&] {
        REQUIRE(app::save_to_slot(s, 3, "project").empty());
        REQUIRE(app::load_into_session(g.options, s, app::game_save_path(s, s.save_dir, "SAVE3")).has_value());
    };
    reload();
    change(s, [&](sim::TurnState& state) {
        lock(state, false);
        CHECK(state.players.u8(0, kTech + 13) == 0);
        state.players.w8(0, kTech + 13, 1);  // an older save offered both
    });
    SECTION("the project takes precedence") {
        reload();
        const auto state = state_of(s);
        CHECK(state.players.u8(0, kTech + 13) == 0);
        CHECK(state.players.u8(0, kTech + 66) == 1);
        CHECK(state.players.u8(0, kTargetApp) == 66);
        CHECK(state.players.u32(0, kPoints) == 37);
    }
    SECTION("without a project the first offer in field order stays") {
        change(s, [](sim::TurnState& state) {
            state.players.w8(0, kTarget, 0);
            state.players.w8(0, kTargetApp, 0);
        });
        reload();
        const auto state = state_of(s);
        CHECK(state.players.u8(0, kTech + 13) == 1);
        CHECK(state.players.u8(0, kTech + 66) == 0);
        CHECK(state.players.u32(0, kPoints) == 37);
    }
}

TEST_CASE("campaign bag: a quiet middle map remembers a dismissal", "[app][campaign][saves]") {
    auto g = test::saves::running_game("campaign-watch", save::SidecarMode::modern);
    auto& s = g.session;
    const auto package = package_of(three_maps(true, true));
    enter_map(s, package, campaign::start_run(*package, campaign::Level::normal, 5));
    play(s);
    change(s, [](sim::TurnState& state) {
        serve(state, 30, 70);
        serve(state, 31, 700);
    });
    const auto second = app::after_running_map(s).next;
    enter_map(s, package, second);
    REQUIRE(s.campaign->along.empty());
    constexpr int kWatch = sim::kServiceMarks + sim::kLeaderWords;
    CHECK(state_of(s).players.mark(kWatch) == 1);
    SECTION("a save made before the watch was kept") {
        change(s, [](sim::TurnState& state) { state.players.set_marks({}); });
    }
    SECTION("a new save") {
        save::Sidecar sidecar;
        app::write_campaign(s, s.save.get(), sidecar);
        CHECK(std::ranges::find(sidecar.campaign_map, "service 0 3 1") != sidecar.campaign_map.end());
    }
    save_and_load(g);
    CHECK(state_of(s).players.mark(kWatch) == 1);
    change(s, [&](sim::TurnState& state) {
        state.players.w32(0, kTreasury, 10000);
        state.players.w8(0, 0x5A1, 30);
        state.leaders.w8(30, kStatus, 0xFF);
        state.leaders.w8(30, kEmployer, 0);
        REQUIRE(sim::answer_leader_offer(state, *app::play_rules(s), sim::PlayerId{0}, false).ok());
        REQUIRE(state.leaders.u8(30, kStatus) == 4);
        state.leaders.w8(31, kStatus, 4);
        state.leaders.w8(31, kEmployer, 0);
        const auto done = sim::run_leader_steps(state, *app::play_rules(s), sim::PlayerId{0},
                                                {{.action = sim::LeaderAction::dismiss, .leader = 30},
                                                 {.action = sim::LeaderAction::hire, .leader = 31},
                                                 {.action = sim::LeaderAction::dismiss, .leader = 31}},
                                                true);
        REQUIRE(done.ok());
        CHECK(sim::was_let_go(state.players, 31));
        CHECK_FALSE(sim::was_let_go(state.players, 30));
    });
    save_and_load(g);
    CHECK(sim::was_let_go(state_of(s).players, 31));
    CHECK_FALSE(sim::was_let_go(state_of(s).players, 30));
    play(s);
    const auto third = app::after_running_map(s).next;
    CHECK(experience_in(third.bag, 31) == -1);
    CHECK(experience_in(third.bag, 30) == 70);
    enter_map(s, package, third);
    CHECK(serving(s) == std::vector<int>{30});
    check_intro(s, "- 1 ");
}

TEST_CASE("campaign bag: the first map can grant a minimum", "[app][campaign][saves]") {
    auto g = test::saves::running_game("campaign-minimum", save::SidecarMode::modern);
    auto& s = g.session;
    const auto package = package_of(test::with(three_maps(true), R"("id": "first",)",
                                               R"("id": "first", "bring": { "money": { "at_least": 100 } },)"));
    enter_map(s, package, campaign::start_run(*package, campaign::Level::normal, 5));
    REQUIRE(s.campaign->run.bag.empty());
    CHECK(money(s) == 150);
    check_intro(s, "- 100 BC");
    save_and_load(g);
    check_intro(s, "- 100 BC");
}

TEST_CASE("campaign bag: the whole treasury gets a second try after defeat", "[app][campaign][saves]") {
    auto g = test::saves::running_game("campaign-cap", save::SidecarMode::modern);
    auto& s = g.session;
    const auto package = package_of(middle(R"("bring": { "money": {} })"));
    const auto second = second_map(s, package, {.money = sim::kMissionMoneyMax});
    enter_map(s, package, second);
    CHECK(money(s) == sim::kMissionMoneyMax);
    check_intro(s, "- 999999950 BC");
    save_and_load(g);
    CHECK(s.campaign->along.money == sim::kMissionMoneyMax - 50);
    auto lost = std::make_shared<app::CampaignGame>(*s.campaign);
    lost->state.result = sim::kMissionLost;
    s.campaign = lost;
    const auto retry = app::after_running_map(s).next;
    CHECK(retry.bag == second.bag);
    enter_map(s, package, retry);
    CHECK(s.campaign->along.money == sim::kMissionMoneyMax - 50);
}

TEST_CASE("campaign bag: starting exclusions also cover indirect gifts", "[app][campaign][saves]") {
    for (const bool locked : {false, true}) {
        CAPTURE(locked);
        auto g = test::saves::running_game("campaign-indirect", save::SidecarMode::modern);
        auto& s = g.session;
        auto json = middle(locked ? R"("bring": { "technologies": {} }, "research": { "locked": [14] })"
                                  : R"("bring": { "technologies": {} })");
        constexpr std::string_view human = R"("control": "human")";
        const auto at = json.find(human, json.find(R"("id": "second")"));
        REQUIRE(at != std::string::npos);
        json.insert(at + human.size(), R"(, "lacks": [14], "knows": [24])");
        const auto package = package_of(json);
        const auto second = second_map(s, package, {.technologies = {14}});
        enter_map(s, package, second);
        const auto check = [&] {
            const auto state = state_of(s);
            CHECK(state.players.u8(0, kTech + 24) == 3);
            CHECK(state.players.u8(0, kTech + 14) == (locked ? 0 : 1));
            CHECK(sim::technology_locked(state.players, 0, 14) == locked);
            CHECK(s.campaign->along.empty());
            CHECK(campaign::bag_lines(campaign::kAlongWord, s.campaign->along).empty());
            CHECK(app::briefing_boxes(s, *s.campaign).front().title == "Goals");
        };
        s.language = Language::english;
        check();
        save_and_load(g);
        check();
        play(s);
        const auto third = app::after_running_map(s).next;
        CHECK(std::ranges::binary_search(third.bag.technologies, 14));
        enter_map(s, package, third);
        CHECK(state_of(s).players.u8(0, kTech + 14) == 3);
    }
}

TEST_CASE("campaign bag: a leader's government gift appears once", "[app][campaign][saves]") {
    constexpr int kGovernment = 0x89F;
    enum class Gift { alone, known, locked, together };
    for (const Gift gift : {Gift::alone, Gift::known, Gift::locked, Gift::together}) {
        CAPTURE(static_cast<int>(gift));
        auto g = test::saves::running_game("campaign-government", save::SidecarMode::modern);
        auto& s = g.session;
        const auto package =
            package_of(middle(gift == Gift::locked     ? R"("bring": { "leaders": {} }, "research": { "locked": [92] })"
                              : gift == Gift::together ? R"("bring": { "leaders": {}, "technologies": {} })"
                                                       : R"("bring": { "leaders": {} })"));
        Bag bag{.leaders = {{47, 100}}};
        if (gift == Gift::together) {
            bag.technologies = {92};
        }
        const auto second = second_map(s, package, bag);
        auto picks = test::plain_picks();
        picks[5][0] = gift == Gift::known ? 3 : 2;
        sim::NewGameSettings settings;
        settings.players = 3;
        settings.galaxy_size = 0;
        enter_map(s, package, second, test::make_input(settings, 1207, picks), gift == Gift::known ? 92 : 0);
        const auto check = [&] {
            const auto state = state_of(s);
            CHECK(state.players.u8(0, kGovernment) == (gift == Gift::locked ? 2 : 3));
            const bool told = gift == Gift::alone || gift == Gift::together;
            CHECK(s.campaign->along.technologies == (told ? std::vector<int>{92} : std::vector<int>{}));
            CHECK((state.players.u8(0, kTech + 92) == 3) == (gift != Gift::locked));
            for (const Language language : {Language::english, Language::german}) {
                s.language = language;
                const auto page = app::briefing_boxes(s, *s.campaign).at(0).text;
                const auto line = language == Language::english ? "- 1 technology" : "- 1 Technologie";
                CHECK((page.find(line) != std::string::npos) == told);
            }
        };
        check();
        save_and_load(g);
        check();
    }
}

TEST_CASE("campaign save: the opening messages are those of the first start", "[app][campaign][saves]") {
    for (const bool speaks : {false, true}) {
        CAPTURE(speaks);
        auto g = test::saves::running_game("campaign-opening", save::SidecarMode::modern);
        auto& s = g.session;
        std::string orders = R"("bring": { "money": {} },
            "at_start": [{ "do": "give_money", "who": "player", "amount": 100 })";
        if (speaks) {
            orders += R"(, { "do": "message", "from": "rival", "text": "first.title" },
                           { "do": "end_goal", "goal": "arrival", "state": "reached" })";
        }
        orders += R"(], "triggers": [{ "id": "rich", "when": { "is": "treasury", "who": "player", "at_least": 300 },
            "then": [{ "do": "message", "from": "player", "text": "good.title" }] })";
        if (speaks) {
            orders += R"(, { "id": "short", "when": { "not": { "is": "treasury", "who": "player", "at_least": 300 } },
                "then": [{ "do": "message", "from": "player", "text": "bad.title" }] })";
        }
        orders += "]";
        auto json = middle(orders);
        if (speaks) {
            json = test::with(json, R"("goals": [{ "id": "go")",
                              R"("goals": [{ "id": "arrival", "need": "optional",
                                  "when": { "is": "turn_reached", "turn": 4 },
                                  "then": [{ "do": "message", "text": "title" }] }, { "id": "go")");
        }
        const auto package = package_of(json);
        const auto second = second_map(s, package, {.money = 100});
        enter_map(s, package, second);
        const auto pages = [&](const app::CampaignGame& map) {
            std::vector<std::string> out;
            for (const Language language : {Language::english, Language::german}) {
                s.language = language;
                for (const auto& box : app::briefing_boxes(s, map)) {
                    out.push_back(box.title);
                    out.push_back(box.text);
                }
            }
            return out;
        };
        const auto before = pages(*s.campaign);
        const auto opening = s.campaign->opening;
        REQUIRE(opening.size() == (speaks ? 3U : 0U));
        if (speaks) {
            CHECK(opening[0].who == 1);
            CHECK(opening[0].text == "first.title");
            CHECK(opening[1].who == -1);
            CHECK(opening[1].text == "title");
            CHECK(opening[2].who == 0);
            CHECK(opening[2].text == "bad.title");
            CHECK(s.campaign->state.triggers.at(1).times == 1);
        }
        CHECK(money(s) == 250);
        REQUIRE(s.campaign->state.triggers.at(0).times == 0);
        save::Sidecar parts;
        app::write_campaign(s, s.save.get(), parts);
        REQUIRE(campaign::parse_more(parts.campaign_more, second).opening.has_value());
        save_and_load(g);
        CHECK(pages(*s.campaign) == before);
        CHECK(s.campaign->opening == opening);
        CHECK(money(s) == 250);
        CHECK(s.campaign->state.triggers.at(0).times == 0);
        auto saved = *s.save;
        if (speaks) {  // a changed save: a word that is no text of the campaign is not shown, the start tells its own
            save::Sidecar changed = parts;
            int words = 0;
            for (std::string& line : changed.campaign_more) {
                if (const std::size_t at = line.find("first.title"); at != std::string::npos) {
                    line.replace(at, std::string_view{"first.title"}.size(), "not.in.the.texts");
                    ++words;
                }
            }
            REQUIRE(words == 1);
            auto with_it = saved;
            const auto read = app::read_campaign_game(s, changed, with_it);
            REQUIRE(read.has_value());
            REQUIRE(*read);
            CHECK(std::ranges::none_of((*read)->opening,
                                       [](const sim::MissionNews& n) { return n.text == "not.in.the.texts"; }));
        }
        parts.campaign_more.clear();  // an older save
        const auto old = app::read_campaign_game(s, parts, saved);
        REQUIRE(old.has_value());
        REQUIRE(*old);
        CHECK(pages(**old) == before);
        auto state = state_of(s);
        auto progress = s.campaign->state;
        state.players.w32(0, kTreasury, 300);
        ++state.stardate;
        const auto news = sim::evaluate_mission(state, s.campaign->mission, progress).news;
        CHECK(std::ranges::count(news, "good.title", &sim::MissionNews::text) == 1);
        ++state.stardate;
        const auto later = sim::evaluate_mission(state, s.campaign->mission, progress).news;
        CHECK(std::ranges::count(later, "good.title", &sim::MissionNews::text) == 0);
        CHECK(progress.triggers.at(0).times == 1);
    }
}

TEST_CASE("campaign bag: a waiting leader can die in another empire's service", "[app][campaign][saves]") {
    auto g = test::saves::running_game("campaign-service", save::SidecarMode::modern);
    auto& s = g.session;
    const auto package = package_of(three_maps(true, true));
    const auto two = test::make_input(2, 0, 1, 1207);
    enter_map(s, package, campaign::start_run(*package, campaign::Level::normal, 5), two);
    change(s, [](sim::TurnState& state) {
        serve(state, 30, 700);
        serve(state, 31, 600);
    });
    const auto won = [&] {
        auto map = std::make_shared<app::CampaignGame>(*s.campaign);
        map->state.result = sim::kMissionWon;
        s.campaign = map;
        return app::after_running_map(s).next;
    };
    const auto second = won();
    enter_map(s, package, second, test::make_input(13, 3, 1, 0x9E3779B9U));
    change(s, [&](sim::TurnState& state) {
        REQUIRE(state.num_players == 13);
        sim::MissionStep step;
        auto progress = s.campaign->state;
        for (const int leader : {30, 31}) {
            state.leaders.w8(leader, kStatus, 0xFF);
            state.leaders.w8(leader, kEmployer, 0xFF);
            const auto why = sim::carry_out_order(
                state, s.campaign->mission, progress,
                {.kind = sim::CampaignOrderKind::give_leader, .who = leader == 30 ? 12 : 0, .number = leader}, step,
                app::play_rules(s).get());
            REQUIRE(why.empty());
        }
        CHECK_FALSE(sim::was_hired(state.players, 30));
        CHECK(sim::was_hired(state.players, 31));
        state.players.set_marks({});  // an older save still shows both employers
    });
    save_and_load(g);
    change(s, [&](sim::TurnState& state) {
        CHECK_FALSE(sim::was_hired(state.players, 30));
        REQUIRE(sim::was_hired(state.players, 31));
        sim::EndgameState end;
        end.players = state.players;
        end.leaders = state.leaders;
        end.stars = state.stars;
        end.ships = state.ships;
        end.num_players = state.num_players;
        sim::Endgame(end, app::play_rules(s)->endgame).empire_eliminate(12);
        state.leaders = end.leaders;
        CHECK(state.leaders.u8(30, kStatus) == 0xFE);
        CHECK(state.leaders.i8(30, kEmployer) == -1);
        state.leaders.w8(31, kStatus, 0xFE);
        state.leaders.w8(31, kEmployer, 0xFF);
    });
    save_and_load(g);
    REQUIRE(sim::was_hired(state_of(s).players, 31));
    const auto third = won();
    CHECK(experience_in(third.bag, 30) == 700);
    CHECK(experience_in(third.bag, 31) == -1);
    enter_map(s, package, third, two);
    CHECK(serving(s) == std::vector<int>{30});
    CHECK(state_of(s).leaders.u16(30, kExperience) == 700);
}

TEST_CASE("campaign bag: the Guardian's officer came once even if he is gone", "[app][campaign][saves]") {
    bool gift = false;
    SECTION("arrival from the bag") {}
    SECTION("given by the story") {
        gift = true;
    }
    for (const bool died : {false, true}) {
        auto g = test::saves::running_game("campaign-guardian", save::SidecarMode::modern);
        auto& s = g.session;
        const auto package = package_of(middle(gift ? R"("reserved_leaders": [65],
            "at_start": [{ "do": "give_leader", "who": "player", "number": 65 }])"
                                                    : R"("bring": { "leaders": {} })"));
        const auto second = second_map(s, package, gift ? Bag{} : Bag{.leaders = {{65, 700}}});
        enter_map(s, package, second);
        REQUIRE(serving(s) == std::vector<int>{65});
        CHECK(state_of(s).players.mark(sim::kGuardianAlong) == (gift ? 2U : 1U));
        change(s, [&](sim::TurnState& state) {
            if (died) {
                state.leaders.w8(65, kStatus, 0xFE);
                state.leaders.w8(65, kEmployer, 0xFF);
            } else {
                REQUIRE(sim::run_leader_steps(state, *app::play_rules(s), sim::PlayerId{0},
                                              {{.action = sim::LeaderAction::dismiss, .leader = 65}}, true)
                            .ok());
            }
        });
        save_and_load(g);
        CHECK(serving(s).empty());
        CHECK(state_of(s).players.mark(sim::kGuardianAlong) == (gift ? 2U : 1U));
    }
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
