// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which keys the windows of Classic take, and that the Remake keeps its own (#1560): the same keys go the way of the
// program into both. What Classic does was pressed in the running original (docs/re/input-fields.md). No game data.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "key_walk.hpp"
#include "openmoo2/ui/arrival_report_screen.hpp"
#include "openmoo2/ui/battle_dialogs.hpp"
#include "openmoo2/ui/council_screen.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/garrison_box.hpp"
#include "openmoo2/ui/ground_screen.hpp"
#include "openmoo2/ui/help_window.hpp"
#include "openmoo2/ui/invader_room_screen.hpp"
#include "openmoo2/ui/landing_screen.hpp"
#include "openmoo2/ui/leader_offer_screen.hpp"
#include "openmoo2/ui/monster_demand_screen.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/science_screen.hpp"
#include "openmoo2/ui/score_screen.hpp"

using namespace openmoo2;
using ui::Key;

namespace {

// The keys that are tried: E Enter, X Escape, S space bar, l a letter, F a function key, D Down, P Page Down.
constexpr std::string_view kAll = "EXSlFDP";

void give(test::KeyWalk& walk, char which) {
    switch (which) {
        case 'l':
            walk.letter('x');
            return;
        case 'F':
            walk.function(3);
            return;
        default:
            walk.press_quickly(which == 'E'   ? Key::enter
                               : which == 'X' ? Key::escape
                               : which == 'S' ? Key::space
                               : which == 'D' ? Key::down
                                              : Key::page_down);
    }
}

// One window: how it is made, which keys end it in each mode, and what comes before the key.
struct Case {
    std::string_view name;
    std::function<std::unique_ptr<ui::Screen>(bool classic)> make;
    std::string_view classic;
    std::string_view remake;
    std::function<void(test::KeyWalk&)> before{};
};

// A small fight.
sim::InvasionResult short_fight() {
    sim::InvasionResult r;
    r.seed = 5;
    r.screen_seed = 5;
    r.attacker[0xC] = 2;
    r.defender[0xC] = 1;
    const sim::ground::Troop troop{};
    sim::ground::side_setup(r.attacker, troop, &troop);
    sim::ground::side_setup(r.defender, troop, &troop);
    return r;
}

std::unique_ptr<ui::Screen> score(bool classic, std::string message) {
    return std::make_unique<ui::ScoreScreen>(sim::ScoreView{}, std::make_shared<ui::ScoreArt>(),
                                             std::function<ui::Transition()>{}, std::move(message),
                                             classic ? ui::EndPageKeys::original : ui::EndPageKeys::any_key);
}

std::vector<Case> cases() {
    std::vector<Case> out;
    out.push_back({"invaders' room",
                   [](bool) { return std::make_unique<ui::InvaderRoomScreen>(std::make_shared<ui::InvaderRoomArt>()); },
                   "E", kAll});
    out.push_back({"landing scene",
                   [](bool) {
                       auto art = std::make_shared<ui::LandingArt>();
                       art->landers.resize(73);
                       art->loop_frame = 72;
                       return std::make_unique<ui::LandingScreen>(art, ui::LandingTexts{}, ui::LandingScreen::Done{});
                   },
                   "EF", "EXS"});
    out.push_back(
        {"help box", [](bool) { return std::make_unique<ui::HelpWindow>(nullptr, ui::HelpLook::map); }, "EXF", kAll});
    out.push_back({"warning box", [](bool) { return std::make_unique<ui::WarningBoxScreen>(nullptr, nullptr, "?"); },
                   "EXF", kAll});
    // Seen in the original on 2026-12-27 (#1672).
    out.push_back({"attack notice",
                   [](bool) { return std::make_unique<ui::AttackNoticeScreen>(nullptr, nullptr, "?"); }, "EXF", kAll});
    out.push_back({"report of an automatic battle",
                   [](bool) { return std::make_unique<ui::CombatReportScreen>(nullptr, nullptr, ui::CombatReport{}); },
                   "EXF", kAll});
    out.push_back({"garrison box",
                   [](bool) {
                       return std::make_unique<ui::GarrisonBox>(nullptr, ui::GroundTexts{},
                                                                std::vector<ui::GroundLine>{}, sim::ground::Block{});
                   },
                   "EF", kAll});
    out.push_back({"name of the home star",
                   [](bool classic) {
                       auto art = std::make_shared<ui::HomePromptArt>();
                       art->fonts = std::make_shared<render::FontSet>();
                       auto box = std::make_unique<ui::HomeStarPromptScreen>(
                           art, "Old", [](const std::string&) { return ui::Transition::pop(); });
                       box->set_original_field(classic);
                       return box;
                   },
                   "EXF", "EX"});
    out.push_back({"score", [](bool classic) { return score(classic, {}); }, "EX", kAll});
    out.push_back({"message over the score", [](bool classic) { return score(classic, "text"); }, "EF", kAll,
                   [](test::KeyWalk& walk) {
                       walk.press({Key::enter});
                       REQUIRE(dynamic_cast<ui::ScoreScreen&>(*walk.stack.top()).message_open());
                   }});
    out.push_back({"ground battle after the fight",
                   [](bool) {
                       auto art = std::make_shared<ui::GroundArt>();
                       art->colony = std::make_shared<ui::ColonyScreenArt>();
                       return std::make_unique<ui::GroundScreen>(art, ui::GroundTexts{},
                                                                 std::array<std::vector<ui::GroundLine>, 2>{},
                                                                 short_fight(), ui::GroundScreen::Done{});
                   },
                   "EXF", kAll,
                   [](test::KeyWalk& walk) {
                       const auto& screen = dynamic_cast<ui::GroundScreen&>(*walk.stack.top());
                       for (int n = 0; n < 6000 && !screen.model().fight_over(); ++n) {
                           walk.wait(1);
                       }
                       REQUIRE(screen.model().fight_over());
                   }});
    return out;
}

// Whether the key ends the window.
bool ends(const Case& c, bool classic, char which) {
    test::KeyWalk walk(c.make(classic), classic);
    walk.point({320, 240});
    walk.wait(2 * ui::kMarkRestTicks);
    if (c.before) {
        c.before(walk);
    }
    walk.wait(2 * ui::kMarkRestTicks);
    REQUIRE_FALSE(walk.stack.finished());
    give(walk, which);
    return walk.stack.finished();
}

// A meeting of the council in one mode, at the human's vote.
struct Meeting {
    int vote = -1;
    int answer = -1;
    const ui::CouncilScreen* screen = nullptr;
    std::unique_ptr<test::KeyWalk> walk;

    explicit Meeting(bool classic) {
        sim::CouncilView v;
        v.candidate = {1, 2};
        v.candidate_votes = {5, 3};
        v.candidate_leader = {"A", "B"};
        auto art = std::make_shared<ui::CouncilArt>();
        art->text.assign(0x1C - 0x0B + 1, "x");
        sim::CouncilOutcome win;
        win.winner = 1;
        auto made = std::make_unique<ui::CouncilScreen>(
            std::move(v), art, [win](int) { return win; },
            [this](int voted, int answered) {
                vote = voted;
                answer = answered;
                return ui::Transition::pop();
            });
        made->set_remake(!classic);
        screen = made.get();
        walk = std::make_unique<test::KeyWalk>(std::move(made), classic);
        walk->point({600, 100});
        to(ui::CouncilStage::vote_menu);
    }
    // Enter until the meeting is there.
    void to(ui::CouncilStage stage) {
        for (int n = 0; n < 12 && screen->state().stage != stage; ++n) {
            walk->press({Key::enter});
        }
        REQUIRE(screen->state().stage == stage);
        walk->wait(ui::kMarkRestTicks);
    }
};

}  // namespace

TEST_CASE("classic keys: what ends a window in Classic and in the Remake", "[ui][classic]") {
    for (const Case& c : cases()) {
        for (const char which : kAll) {
            INFO(c.name << ", key " << which);
            CHECK(ends(c, true, which) == (c.classic.find(which) != std::string_view::npos));
            CHECK(ends(c, false, which) == (c.remake.find(which) != std::string_view::npos));
        }
    }
}

TEST_CASE("classic keys: a function key keeps the old name of the home star and forgets what was typed (#1672)",
          "[ui][classic]") {
    auto art = std::make_shared<ui::HomePromptArt>();
    art->fonts = std::make_shared<render::FontSet>();
    int named = 0;
    auto box = std::make_unique<ui::HomeStarPromptScreen>(art, "Old", [&named](const std::string&) {
        ++named;
        return ui::Transition::pop();
    });
    box->set_original_field(true);
    test::KeyWalk walk(std::move(box), true);
    walk.letter('x');
    CHECK_FALSE(walk.stack.finished());
    walk.function(3);
    CHECK(walk.stack.finished());
    CHECK(named == 0);
}

TEST_CASE("classic keys: the scene of a new technology goes on with Enter, Escape and the function keys",
          "[ui][reports][classic]") {
    const auto frames = [](std::size_t n) {
        return std::vector<std::shared_ptr<const render::Sprite>>(n, std::make_shared<render::Sprite>());
    };
    for (const bool classic : {true, false}) {
        for (const char which : kAll) {
            CAPTURE(classic, which);
            auto art = std::make_shared<ui::ScienceArt>();
            art->scientist = frames(35);
            art->room = frames(13);
            art->monitor = frames(15);
            art->monitor_loop = 5;
            art->apps.resize(2);
            for (ui::ScienceApp& app : art->apps) {
                app.frames = frames(30);
            }
            auto made = std::make_unique<ui::ScienceScreen>(art, true);
            const auto& screen = *made;
            test::KeyWalk walk(std::move(made), classic);
            walk.wait(300);
            REQUIRE(screen.app() == 0);
            give(walk, which);
            walk.wait(300);
            CHECK(screen.app() == (!classic || which == 'E' || which == 'X' || which == 'F' ? 1U : 0U));
        }
    }
}

TEST_CASE("classic keys: the menus of the council take Enter on a line, a function key is the way out",
          "[ui][council][classic]") {
    {
        Meeting m(true);
        for (const char which : std::string_view{"EXSlDP"}) {  // Enter beside the lines
            give(*m.walk, which);
            CHECK(m.screen->state().stage == ui::CouncilStage::vote_menu);
        }
        m.walk->point({250, 448});
        m.walk->press({Key::enter});
        CHECK(m.screen->state().stage == ui::CouncilStage::vote_cast);
        CHECK(m.screen->state().vote == 1);
        for (const char which : std::string_view{"XSlFDP"}) {  // a message
            give(*m.walk, which);
            CHECK(m.screen->state().stage == ui::CouncilStage::vote_cast);
        }
        m.walk->point({600, 100});
        m.to(ui::CouncilStage::answer_menu);
        m.walk->point({250, 448});
        m.walk->press({Key::enter});
        CHECK(m.screen->state().stage == ui::CouncilStage::refused);
    }
    {
        Meeting m(true);
        m.walk->function(3);
        CHECK(m.screen->state().vote == 2);
        m.to(ui::CouncilStage::answer_menu);
        m.walk->function(3);
        CHECK(m.walk->stack.finished());
        CHECK(m.answer == 2);  // neither accepted (0) nor refused (1)
    }
    Meeting remake(false);
    remake.walk->function(3);
    CHECK(remake.screen->state().stage == ui::CouncilStage::vote_menu);
    remake.walk->letter('2');
    CHECK(remake.screen->state().vote == 1);
}

TEST_CASE("classic keys: at the offer of a leader the right button opens the help of REJECT, Escape nothing (#2008)",
          "[ui][leaders][classic]") {
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        auto art = std::make_shared<ui::LeaderOfferArt>();
        auto strings = std::make_shared<formats::StringTable>();
        strings->strings.resize(800);
        strings->strings[447] = "Title";
        strings->strings[507] = "Tell %s %s no for %dBC.";
        strings->strings[776] = "Rank";
        art->texts.e = strings;
        sim::LeaderRow row;
        row.name = "Name";
        row.cost = 30;
        std::string told;
        auto made =
            std::make_unique<ui::LeaderOfferScreen>(art, row, 1, ui::LeaderOfferMode::after_turn, 100, "", [](bool) {});
        const auto& screen = *made;
        if (classic) {
            made->set_button_help([&told](std::string title, std::string text) {
                told = title + ": " + text;
                return std::make_unique<ui::HelpWindow>(nullptr, ui::HelpLook::map);
            });
        }
        test::KeyWalk walk(std::move(made), classic);
        walk.point({100, 100});
        walk.function(3);
        CHECK(walk.stack.size() == 1);
        walk.press({Key::escape});
        CHECK(told.empty());
        CHECK(walk.stack.size() == 1);
        ui::InputEvent right;
        right.type = ui::InputEvent::Type::mouse_down;
        right.button = ui::MouseButton::right;
        right.pos = {ui::kLeaderOfferRejectField.x + 5, ui::kLeaderOfferRejectField.y + 5};
        walk.stack.handle(right);
        CHECK(told.empty());  // Classic: at the release (#2437)
        right.type = ui::InputEvent::Type::mouse_up;
        walk.stack.handle(right);
        CHECK(told == (classic ? "Title: Tell Rank Name no for 30BC." : ""));
        CHECK(walk.stack.size() == (classic ? 2U : 1U));
        if (classic) {
            walk.press({Key::escape});
            CHECK(walk.stack.size() == 1);
            walk.letter('r');
            walk.function(3);  // the answered offer has no function key
            CHECK_FALSE(walk.stack.finished());
        }
        CHECK(screen.state() == (classic ? ui::LeaderOfferState::rejected : ui::LeaderOfferState::question));
    }
}

TEST_CASE("classic keys: the demand of a monster and the report of an arrival", "[ui][battle][reports][classic]") {
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        ui::MonsterDemandScreen::Model m;
        m.can_pay = true;
        m.star = 1;
        m.map.map_scale = 10;
        m.map.stars = {{.name = "a", .x = 100, .y = 100}, {.name = "b", .x = 300, .y = 200}};
        auto made = std::make_unique<ui::MonsterDemandScreen>(std::make_shared<ui::MonsterDemandArt>(), std::move(m));
        const auto& demand = *made;
        test::KeyWalk walk(std::move(made), classic);
        walk.point({400, 320});  // ACCEPT
        walk.letter('x');
        CHECK(demand.state() == ui::MonsterDemandScreen::State::demand);
        walk.press({Key::enter});
        CHECK((demand.state() == ui::MonsterDemandScreen::State::choose_star) == classic);
    }
    // The box of a find goes with a function key, not with a letter; the report itself with neither.
    auto report = std::make_unique<ui::ArrivalReportScreen>(std::make_shared<ui::StarSystemPopupArt>(),
                                                            std::make_shared<ui::FindBoxArt>(), nullptr);
    report->set_original(true);
    test::KeyWalk arrival(std::move(report), true);
    arrival.point({560, 420});
    arrival.letter('x');
    arrival.function(3);
    arrival.letter('x');
    arrival.function(3);
    CHECK_FALSE(arrival.stack.finished());
    arrival.press({Key::enter});  // a click: it ends the report, so the box had gone
    CHECK(arrival.stack.finished());
    auto remake = std::make_unique<ui::ArrivalReportScreen>(std::make_shared<ui::StarSystemPopupArt>(),
                                                            std::make_shared<ui::FindBoxArt>(), nullptr);
    test::KeyWalk keys(std::move(remake), false);
    keys.letter('x');  // any key closes the box of the find
    keys.press({Key::escape});
    CHECK(keys.stack.finished());
}
