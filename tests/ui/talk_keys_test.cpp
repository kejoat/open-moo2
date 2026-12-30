// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Talks, the demand of a monster, the target of a battle and the boxes of the map with keys alone (#1786, #1783,
// docs/design/play-without-mouse.md), without game data: from the first key to the answer, every place in reach, no
// answer by a quick second press, and nothing of it in Classic.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "key_walk.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/ui/audience_screen.hpp"
#include "openmoo2/ui/battle_dialogs.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/human_answer_screen.hpp"
#include "openmoo2/ui/leader_offer_screen.hpp"
#include "openmoo2/ui/map_boxes.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/monster_demand_screen.hpp"
#include "openmoo2/ui/star_system_popup.hpp"

using namespace openmoo2;
using openmoo2::test::KeyWalk;
using ui::Key;

namespace {

constexpr int kFade = 60;  // ticks: a window that fades out is gone

// An audience whose orders are noted; the answer of the rules is the same for each.
struct Talk {
    std::vector<std::string> sent{};
    sim::CommandResult result{};
    const ui::AudienceScreen* screen = nullptr;
    std::unique_ptr<KeyWalk> walk{};

    explicit Talk(sim::AudienceView view, bool classic = false) {
        view.viewer = 0;
        view.empire = 2;
        auto art = std::make_shared<ui::AudienceArt>();
        art->message = "hello";
        art->request_text = "give me";
        art->request_menu = {"well?", {"yes", "no"}};
        art->treaty_menu = {"which?", {"a", "b", "c", "d", "e", "cancel"}};
        art->break_menu = {"which?", {"a", "b", "c", "d", "e", "cancel"}};
        art->war_confirm = {"sure?", {"war", "cancel"}};
        art->counter_menu = {"", {"agree", "forget it"}};
        art->demand_menu = {"what?", {"0", "1", "2", "3", "4", "5", "tech", "system", "8", "cancel"}};
        art->gift_menu = {"what?", {"0", "1", "tech", "system", "money", "cancel"}};
        art->cancel = "cancel";
        art->next_page = "next";
        art->previous_page = "previous";
        art->replies[0x25] = {"pity"};
        art->replies[0xAA] = {"only if"};
        auto made = std::make_unique<ui::AudienceScreen>(std::move(view), art);
        made->set_escape_leaves(!classic);
        ui::AudienceHandlers handlers;
        handlers.send = [this](const sim::Command& c, bool preview) {
            sent.push_back((preview ? "asks " : "") + sim::to_text(c));
            return result;
        };
        made->set_handlers(std::move(handlers));
        screen = made.get();
        walk = std::make_unique<KeyWalk>(std::move(made), classic);
        walk->wait(1);                                     // the stack has seen the window
        walk->press({classic ? Key::enter : Key::space});  // the entrance
        walk->wait(ui::AudienceScreen::kTicksPerFrame);
    }
};

sim::AudienceView request(int message, std::vector<std::uint16_t> techs = {}) {
    sim::AudienceView v;
    v.request = {.message = static_cast<std::uint8_t>(message), .techs = std::move(techs)};
    return v;
}

sim::AudienceView menu() {
    sim::AudienceView v;
    v.enabled = {true, false, true, true, false, true, true, true};
    v.treaty_enabled = {false, true, true, false, true};
    v.offers.demand.fill(true);
    v.offers.gift.fill(true);
    return v;
}

// The line of the audience's menu that is lit.
std::int32_t chosen(const Talk& t) {
    return t.screen->state().selected;
}

// A box of a star with three planets, a belt, two fleets of which the second one covers a planet, and a gate.
std::shared_ptr<ui::StarSystemPopupArt> star_art() {
    auto art = std::make_shared<ui::StarSystemPopupArt>();
    const auto planet = [&art](std::uint8_t orbit, render::Point corner, bool own) {
        ui::PopupPlanet p;
        p.orbit = orbit;
        p.dim = 20;
        p.corner = corner;
        p.own = own;
        p.colony = static_cast<std::uint16_t>(own ? 7 : sim::kNoColony);
        art->planets.push_back(p);
    };
    planet(3, {60, 100}, false);
    planet(0, {200, 110}, false);
    planet(2, {230, 180}, true);
    ui::PopupPlanet belt;
    belt.orbit = 1;
    belt.kind = 1;
    art->planets.push_back(belt);
    for (const auto& [owner, x] : {std::pair{0, 20}, std::pair{4, 40}}) {
        ui::PopupIcon fleet;
        fleet.owner = static_cast<std::uint8_t>(owner);
        fleet.field = {x, 240, 16, 16};
        art->ships.push_back(fleet);
    }
    ui::PopupIcon gate;
    gate.field = {220, 240, 12, 12};
    art->gates.push_back(gate);
    return art;
}

// Presses every key that means something for a mark.
void all_mark_keys(KeyWalk& walk) {
    for (const Key k : {Key::tab, Key::down, Key::up, Key::left, Key::right, Key::page_up, Key::page_down, Key::home,
                        Key::end, Key::space}) {
        walk.press_quickly(k);
        walk.wait(1);
    }
}

}  // namespace

TEST_CASE("request with keys: agreed to with the mark and Enter, refused by itself first (#1783)",
          "[ui][audience][diplomacy][mark]") {
    SECTION("agree") {
        Talk t(request(0x61));
        t.walk->press({Key::enter});  // the greeting
        t.walk->wait(1);
        REQUIRE(t.screen->state().message == "give me");
        REQUIRE(t.walk->stack.marked_place());
        CHECK(chosen(t) == 1);
        CHECK(t.sent.empty());
        t.walk->press({Key::up});
        CHECK(chosen(t) == 0);
        t.walk->press({Key::enter});
        t.walk->wait(kFade);
        CHECK(t.sent == std::vector<std::string>{"answer 0 2 1 0"});
        CHECK(t.walk->stack.finished());
    }
    SECTION("Enter where the mark appears refuses") {
        Talk t(request(0x61));
        t.walk->press({Key::enter, Key::enter});
        CHECK(t.sent == std::vector<std::string>{"answer 0 2 0 0"});
    }
    SECTION("quick presses answer nothing") {
        Talk t(request(0x61));
        t.walk->press({Key::enter});
        for (int n = 0; n < 10; ++n) {
            t.walk->press_quickly(n % 2 == 0 ? Key::enter : Key::space);
            t.walk->wait(5);
        }
        CHECK(t.sent.empty());
    }
    SECTION("somebody with a mouse sees the mark before Enter answers") {
        Talk t(request(0x61));
        t.walk->press({Key::enter});
        t.walk->point({500, 300});
        CHECK_FALSE(t.walk->stack.marked_place());
        t.walk->press({Key::enter});
        CHECK(t.walk->stack.marked_place());
        CHECK(t.sent.empty());
    }
    SECTION("the reply is only read") {
        Talk t(request(0x69));
        t.result.reply = 0x25;
        t.walk->press({Key::enter, Key::up, Key::enter});
        CHECK(t.screen->closing());
        CHECK_FALSE(t.walk->stack.marked_place());
        t.walk->press({Key::enter});
        t.walk->wait(kFade);
        CHECK(t.walk->stack.finished());
        CHECK(t.sent.size() == 1);
    }
    SECTION("the technology for an exchange") {
        Talk t(request(0x65, {7, 9}));
        t.walk->press({Key::enter});
        t.walk->wait(1);
        CHECK(chosen(t) == 2);  // forget it
        CHECK(openmoo2::test::arrows_reach_all(t.screen->mark_fields()));
        t.walk->press({Key::up, Key::enter});
        CHECK(t.sent == std::vector<std::string>{"answer 0 2 1 9"});
    }
    SECTION("Classic") {
        Talk t(request(0x61), true);
        t.walk->point({500, 300});
        t.walk->press({Key::enter});
        all_mark_keys(*t.walk);
        CHECK_FALSE(t.walk->stack.marked_place());
        CHECK(t.sent.empty());
        t.walk->press({Key::enter});  // a click beside the answers
        CHECK(t.sent.empty());
    }
}

TEST_CASE("audience with keys: only what a click can choose, and war begins on the refusal (#1786)",
          "[ui][audience][mark]") {
    Talk t(menu());
    REQUIRE(t.walk->stack.marked_place());              // a key has ended the entrance: it is there with the menu
    CHECK(t.screen->mark_fields().places.size() == 6);  // two entries are off
    // The light has the letters in its middle, the field that takes the click begins a row above them (#2432).
    for (const ui::MarkFields talk = t.screen->mark_fields(); const render::Rect& place : talk.places) {
        constexpr std::int32_t kCapitals = 12;
        const render::Rect lit = talk.row_of(place);
        const std::int32_t above = place.y + 1 - lit.y;
        CAPTURE(place.y, lit.y, lit.h);
        CHECK(std::abs(above - (lit.h - above - kCapitals)) <= 1);
    }
    CHECK(openmoo2::test::arrows_reach_all(t.screen->mark_fields()));
    // Down and round once, past what is off.
    std::vector<std::int32_t> way;
    for (int n = 0; n < 6; ++n) {
        way.push_back(chosen(t));
        t.walk->press({Key::down});
    }
    CHECK(way == std::vector<std::int32_t>{0, 2, 3, 5, 6, 7});
    CHECK(chosen(t) == 0);
}

TEST_CASE("audience with keys: war, a counter-offer and lists of several pages (#1786)", "[ui][audience][mark]") {
    sim::AudienceView v = menu();
    for (std::uint16_t k = 0; k < 30; ++k) {
        v.offers.demand_techs.push_back(static_cast<std::uint16_t>(k + 1));
    }
    v.messages = {31, 32, 33, 34, 35, 36, 37, 38};
    SECTION("war") {
        Talk t(v);
        t.walk->choose(3);  // the sixth entry, the fourth that is on
        REQUIRE(t.screen->state().level == ui::AudienceLevel::confirm_war);
        CHECK(chosen(t) == 1);
        t.walk->press_quickly(Key::enter);
        t.walk->press_quickly(Key::up);  // an arrow does not make a press count that comes too soon
        t.walk->press_quickly(Key::enter);
        CHECK(t.sent.empty());
        t.walk->press({Key::enter});
        REQUIRE(t.sent.size() == 1);
        CHECK(t.sent[0].starts_with("war"));
    }
    SECTION("the end of a treaty begins on the way back") {
        v.enabled[1] = true;
        v.break_enabled.fill(true);
        Talk t(v);
        t.walk->choose(1);
        REQUIRE(t.screen->state().level == ui::AudienceLevel::break_treaty);
        CHECK(chosen(t) == 5);
        t.walk->press({Key::enter});
        CHECK(t.sent.empty());
        CHECK(t.screen->state().level == ui::AudienceLevel::main);
        t.walk->choose(1);
        t.walk->press({Key::up, Key::enter});
        REQUIRE(t.sent.size() == 1);
        CHECK(t.sent[0].starts_with("break"));
    }
    SECTION("counter-offer") {
        Talk t(v);
        t.result.offer_kind = 1;
        t.walk->choose(0);
        REQUIRE(t.screen->state().level == ui::AudienceLevel::treaty);
        CHECK(chosen(t) == 1);  // the first one that can be proposed
        t.walk->press({Key::enter});
        REQUIRE(t.screen->state().level == ui::AudienceLevel::counter);
        CHECK(chosen(t) == 1);
        REQUIRE(t.sent.size() == 1);  // only asked
        t.walk->press({Key::enter});
        CHECK(t.sent.size() == 2);
        CHECK(t.screen->state().level == ui::AudienceLevel::main);
    }
    SECTION("pages") {
        Talk t(v);
        t.walk->choose(1);  // demand
        REQUIRE(t.screen->state().level == ui::AudienceLevel::demand);
        t.walk->choose(6);
        REQUIRE(t.screen->state().level == ui::AudienceLevel::pick);
        CHECK(chosen(t) == 0);
        CHECK(t.screen->state().pick.entries.size() == 13);
        t.walk->choose(11);  // the next page
        CHECK(t.screen->state().pick.entries.size() == 14);
        CHECK(t.screen->state().pick.entries.at(static_cast<std::size_t>(chosen(t))) == "next");
        t.walk->press({Key::enter});
        CHECK(t.screen->state().pick.entries.size() == 10);  // previous, eight, cancel
        t.walk->press({Key::page_up});
        CHECK(t.screen->state().pick.entries.size() == 14);
        t.walk->press({Key::page_down});
        CHECK(t.screen->state().pick.entries.size() == 10);
        CHECK(t.sent.empty());
        t.walk->choose(1);  // the 23rd technology
        CHECK(t.sent == std::vector<std::string>{"demand 0 2 6 23"});
    }
}

TEST_CASE("audience with keys: a star of the small map (#1786)", "[ui][audience][mark]") {
    sim::AudienceView v = menu();
    v.messages = {31, 32, 33, 34, 35, 36, 37, 38};
    v.offers.demand_systems = {1, 2, 3, 4};
    v.star_names = {"s0", "s1", "s2", "s3", "s4"};
    v.star_dots.resize(5);
    v.star_dots[0] = {.x = 30, .y = 200};
    v.star_dots[1] = {.x = 60, .y = 210};
    v.star_dots[2] = {.x = 120, .y = 250};
    v.star_dots[3] = {.x = 90, .y = 190};
    v.star_dots[4] = {.x = 90, .y = 190};  // the mouse cannot choose it either
    Talk t(v);
    t.walk->choose(1);
    t.walk->choose(7);
    REQUIRE(t.screen->state().map_pick);
    const ui::MarkFields fields = t.screen->mark_fields();
    CHECK(fields.places.size() == 4);  // cancel and three stars
    CHECK(openmoo2::test::arrows_reach_all(fields));
    CHECK(t.walk->stack.top()->marked() == std::size_t{1});
    t.walk->choose(2);
    CHECK(t.sent == std::vector<std::string>{"demand 0 2 7 2"});
}

TEST_CASE("audience with keys: Classic has no mark (#1786)", "[ui][audience][mark][classic]") {
    Talk t(menu(), true);
    t.walk->point({500, 300});
    const std::int32_t before = chosen(t);
    all_mark_keys(*t.walk);
    CHECK_FALSE(t.walk->stack.marked_place());
    CHECK(chosen(t) == before);
    CHECK(t.sent.empty());
}

TEST_CASE("answer to another human with keys: the mark begins on a refusal (#1786)", "[ui][audience][mark]") {
    for (const bool picker : {false, true}) {
        CAPTURE(picker);
        const auto open = [picker](std::vector<int>& answers, bool classic) {
            auto art = std::make_shared<ui::AudienceArt>();
            art->counter_menu = {"well?", {"accept", "reject", "more"}};
            if (picker) {
                art->counter_menu.entries.assign(15, "item");
                art->counter_menu.entries.push_back("cancel");
            }
            art->next_page = "next";
            art->previous_page = "previous";
            return std::make_unique<KeyWalk>(
                std::make_unique<ui::HumanAnswerScreen>(
                    sim::AudienceView{}, art, "words", render::Point{500, 300},
                    [&answers](int entry, render::Point) { answers.push_back(entry); }, picker),
                classic);
        };
        std::vector<int> answers;
        auto walk = open(answers, false);
        walk->press({Key::down});
        REQUIRE(walk->stack.marked_place());
        const ui::MarkFields fields = walk->stack.top()->mark_fields();
        CHECK(openmoo2::test::arrows_reach_all(fields));
        // The capitals stand in the middle of the light: the first line begins at row 139, each is 21 rows below
        // (#2432).
        REQUIRE_FALSE(fields.lit_rows.empty());
        for (std::size_t i = 0; i < fields.lit_rows.size(); ++i) {
            constexpr std::int32_t kFirstText = 139, kPitch = 21, kCapitals = 12;
            CAPTURE(i);
            const render::Rect& lit = fields.lit_rows[i];
            const std::int32_t above = kFirstText + kPitch * static_cast<std::int32_t>(i) - lit.y;
            CHECK(std::abs(above - (lit.h - above - kCapitals)) <= 1);
        }
        SECTION(picker ? "the refusal of the list" : "the refusal") {
            walk->press({Key::enter});
            CHECK(answers == std::vector<int>{picker ? -1 : 1});
        }
        SECTION(picker ? "an item of the second page" : "accept") {
            if (picker) {
                walk->press({Key::page_down});
                walk->choose(2);
                CHECK(answers == std::vector<int>{12});
            } else {
                walk->press({Key::up, Key::enter});
                CHECK(answers == std::vector<int>{0});
            }
        }
        SECTION(picker ? "Classic with a list" : "Classic") {
            auto old = open(answers, true);
            all_mark_keys(*old);
            CHECK_FALSE(old->stack.marked_place());
            CHECK(answers.empty());
        }
    }
}

TEST_CASE("demand of a monster with keys: pay, choose a star, or refuse (#1786)", "[ui][battle][mark]") {
    using State = ui::MonsterDemandScreen::State;
    std::optional<int> answer;
    const ui::MonsterDemandScreen* screen = nullptr;
    const auto open = [&](bool can_pay, bool classic = false) {
        ui::MonsterDemandScreen::Model m;
        m.can_pay = can_pay;
        m.star = 0;
        m.map.map_scale = 10;
        m.map.stars = {{.name = "a", .x = 100, .y = 100},
                       {.name = "b", .x = 300, .y = 200},
                       {.name = "c", .x = 200, .y = 300},
                       {.name = "covered", .x = 200, .y = 300}};
        m.answer = [&answer](int star) { answer = star; };
        auto made = std::make_unique<ui::MonsterDemandScreen>(std::make_shared<ui::MonsterDemandArt>(), std::move(m));
        screen = made.get();
        return std::make_unique<KeyWalk>(std::move(made), classic);
    };
    SECTION("pay") {
        auto walk = open(true);
        walk->press({Key::tab});
        CHECK(walk->stack.marked_place() == ui::kMonsterDemandButtons[0]);
        walk->press({Key::right, Key::enter});
        REQUIRE(screen->state() == State::choose_star);
        CHECK_FALSE(answer.has_value());
        const ui::MarkFields fields = screen->mark_fields();
        CHECK(fields.places.size() == 4);  // three stars that can be seen, and the refusal
        CHECK(openmoo2::test::arrows_reach_all(fields));
        CHECK(screen->marked() == std::size_t{1});  // not the star it comes from
        walk->press_quickly(Key::enter);
        CHECK_FALSE(answer.has_value());
        walk->choose(2);
        CHECK(answer == 2);
    }
    SECTION("refuse") {
        auto walk = open(true);
        walk->press({Key::enter});  // only shows the mark
        CHECK_FALSE(answer.has_value());
        walk->press({Key::enter});
        CHECK(answer == -1);
    }
    SECTION("without the money") {
        auto walk = open(false);
        walk->press({Key::tab, Key::right, Key::enter});
        REQUIRE(screen->state() == State::no_money);
        CHECK(screen->mark_fields().places.size() == 1);
        walk->press({Key::enter});
        CHECK(answer == -1);
    }
    SECTION("Classic") {
        auto walk = open(true, true);
        all_mark_keys(*walk);
        CHECK_FALSE(walk->stack.marked_place());
        CHECK(screen->state() == State::demand);
        CHECK_FALSE(answer.has_value());
    }
}

TEST_CASE("places of a star's box: exactly what the pointer finds there (#1786)", "[ui][popup][mark]") {
    auto art = star_art();
    art->ships[1].field = {205, 115, 16, 16};  // over the middle of the innermost planet
    constexpr render::Point kOrigin{147, 104};
    const ui::MarkFields fields = ui::popup_mark_fields(*art, kOrigin, {.ships = true, .gates = true});
    CHECK(fields.names == std::vector<std::int64_t>{0, 1, 2, 3, 100, 104, 200});
    CHECK(openmoo2::test::arrows_reach_all(fields));
    for (std::size_t i = 0; i < fields.places.size(); ++i) {
        INFO("name " << fields.names[i]);
        const render::Rect& r = fields.places[i];
        const ui::PopupHover on = ui::popup_hover_at(*art, kOrigin, {r.x + r.w / 2, r.y + r.h / 2}, {});
        if (fields.names[i] < ui::kPopupShipName) {
            REQUIRE(on.planet);
            CHECK(art->planets[*on.planet].orbit == fields.names[i]);
        } else if (fields.names[i] < ui::kPopupGateName) {
            REQUIRE(on.ship);
            CHECK(ui::kPopupShipName + art->ships[*on.ship].owner == fields.names[i]);
        } else {
            CHECK(on.gate);
        }
    }
    // What the map's window cuts off is no place.
    const ui::MarkFields cut = ui::popup_mark_fields(*art, kOrigin, {.seen = {147, 104, 347, 100}, .ships = true});
    CHECK(std::ranges::find(cut.names, ui::kPopupShipName) == cut.names.end());
}

TEST_CASE("star's box with keys: the own colony, a fleet, the facts of a planet and CLOSE (#1786)",
          "[ui][popup][mark]") {
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        std::vector<std::string> did;
        auto made = std::make_unique<ui::StarSystemPopup>(star_art(), render::Point{147, 104}, [&did](std::uint16_t c) {
            did.push_back("colony " + std::to_string(c));
            return ui::Transition::stay();
        });
        made->set_planet_facts([&did](std::uint8_t orbit) {
            did.push_back("facts " + std::to_string(orbit));
            return ui::Transition::stay();
        });
        made->set_map_hooks({.open_fleet = [&did](std::uint8_t owner) {
            did.push_back("fleet " + std::to_string(owner));
            return ui::Transition::stay();
        }});
        const ui::StarSystemPopup& box = *made;
        KeyWalk walk(std::move(made), classic);
        if (classic) {
            walk.point({600, 20});
            all_mark_keys(walk);
            CHECK_FALSE(walk.stack.marked_place());
            CHECK_FALSE(box.hover().planet);
            CHECK(did.empty());
            continue;
        }
        walk.press({Key::tab});
        REQUIRE(box.hover().planet);
        CHECK(box.art().planets[*box.hover().planet].own);
        walk.press({Key::enter});
        CHECK(did == std::vector<std::string>{"colony 7"});
        walk.explain();
        walk.choose(0);  // a planet of nobody: only its words
        CHECK(did == std::vector<std::string>{"colony 7", "facts 2"});
        walk.explain();
        walk.choose(5);
        CHECK(did == std::vector<std::string>{"colony 7", "facts 2", "facts 0", "fleet 4"});
        walk.choose(box.mark_fields().places.size() - 1);
        CHECK(walk.stack.finished());
    }
}

TEST_CASE("planet choice with keys: begins on a planet that can be picked (#1786)", "[ui][popup][mark]") {
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        std::vector<int> picked;
        int closed = 0;
        auto made = std::make_unique<ui::PlanetChoiceScreen>(
            star_art(), ui::kArrivalReportOrigin,
            [&picked](ui::PlanetChoiceScreen& self, std::uint8_t orbit) {
                picked.push_back(orbit);
                self.finish(ui::Transition::pop());
                return ui::Transition::stay();
            },
            [&closed] {
                ++closed;
                return ui::Transition::pop();
            });
        made->set_likely(std::uint8_t{3});
        const ui::PlanetChoiceScreen& box = *made;
        KeyWalk walk(std::move(made), classic);
        if (classic) {
            all_mark_keys(walk);
            CHECK_FALSE(walk.stack.marked_place());
            CHECK(picked.empty());
            continue;
        }
        const ui::MarkFields fields = box.mark_fields();
        CHECK(fields.places.size() == 5);  // four planets and CLOSE
        CHECK(fields.names.at(fields.first) == 3);
        CHECK(openmoo2::test::arrows_reach_all(fields));
        walk.press({Key::tab, Key::enter});
        CHECK(picked == std::vector<int>{3});
        CHECK(closed == 0);
        walk.wait(1);
        CHECK(walk.stack.finished());
    }
}

TEST_CASE("target of a battle with keys: begins on one that can be attacked (#1786)", "[ui][battle][mark]") {
    using Kind = ui::TargetPick::Kind;
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        std::vector<std::pair<Kind, int>> picks;
        auto made = std::make_unique<ui::TargetDialog>(star_art(), [&picks](const ui::TargetPick& p) {
            picks.emplace_back(p.kind, p.value);
            return ui::Transition::stay();
        });
        made->set_attackable([](const ui::TargetPick& p) { return p.kind == Kind::fleet && p.value == 4; });
        KeyWalk walk(std::move(made), classic);
        if (classic) {
            all_mark_keys(walk);
            CHECK_FALSE(walk.stack.marked_place());
            CHECK(picks.empty());
            continue;
        }
        walk.press_quickly(Key::enter);  // shows the mark
        CHECK(picks.empty());
        CHECK(walk.stack.top()->marked() == std::size_t{5});
        CHECK(openmoo2::test::arrows_reach_all(walk.stack.top()->mark_fields()));
        walk.press_quickly(Key::enter);
        CHECK(picks.empty());
        walk.press({Key::enter});
        walk.choose(3);
        walk.choose(6);
        CHECK(picks == std::vector<std::pair<Kind, int>>{{Kind::fleet, 4}, {Kind::planet, 3}, {Kind::none, 0}});
    }
}

TEST_CASE("beaten colony with keys: the mark begins on the button that leaves (#1786)", "[ui][battle][mark]") {
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        std::vector<int> answers;
        auto art = std::make_shared<ui::ColonyPopupArt>();
        sim::ColonyPopupView v;
        v.population = 5;
        v.bombs = 7;
        v.attacker.counts[1] = 4;
        KeyWalk walk(std::make_unique<ui::ColonyPopup>(
                         art, ui::ColonyPopup::Model{.view = [v] { return v; },
                                                     .answer = [&answers](int a) { answers.push_back(a); }}),
                     classic);
        if (classic) {
            all_mark_keys(walk);
            CHECK_FALSE(walk.stack.marked_place());
            CHECK(answers.empty());
            continue;
        }
        walk.press({Key::tab});
        const ui::MarkFields fields = walk.stack.top()->mark_fields();
        CHECK(fields.names.at(walk.stack.top()->marked().value()) ==
              static_cast<std::int64_t>(sim::ColonyPopupButton::cancel));
        CHECK(openmoo2::test::arrows_reach_all(fields));
        const auto invade = fields.named(static_cast<std::int64_t>(sim::ColonyPopupButton::invade));
        REQUIRE(invade);
        walk.choose(*invade);
        CHECK(answers == std::vector<int>{3});
    }
}

TEST_CASE("tax and freighters with keys (#1786)", "[ui][map-boxes][mark]") {
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        std::vector<int> rates;
        KeyWalk tax(std::make_unique<ui::TaxBoxScreen>(nullptr, 20,
                                                       [&rates](int percent) {
                                                           rates.push_back(percent);
                                                           return true;
                                                       }),
                    classic);
        std::vector<int> scrapped;
        auto made = std::make_unique<ui::FreighterBoxScreen>(nullptr, ui::FreighterBoxScreen::Options{.most = 40},
                                                             [&scrapped](int count) {
                                                                 scrapped.push_back(count);
                                                                 return ui::Transition::pop();
                                                             });
        const ui::FreighterBoxScreen& box = *made;
        KeyWalk ships(std::move(made), classic);
        if (classic) {
            all_mark_keys(tax);
            all_mark_keys(ships);
            CHECK_FALSE(tax.stack.marked_place());
            CHECK_FALSE(ships.stack.marked_place());
            CHECK(rates.empty());
            CHECK(box.value() == 0);
            continue;
        }
        tax.press({Key::right});
        CHECK(tax.stack.marked_place() == ui::kTaxChoiceFields[2]);
        CHECK(openmoo2::test::arrows_reach_all(tax.stack.top()->mark_fields()));
        tax.press({Key::right, Key::enter});
        CHECK(rates == std::vector<int>{30});
        tax.press({Key::down, Key::enter});
        CHECK(tax.stack.finished());

        ships.press({Key::tab, Key::enter});
        for (int n = 0; n < 4; ++n) {
            ships.press_quickly(Key::enter);  // a step counts as fast as it is pressed
        }
        CHECK(box.value() == 5);
        ships.press({Key::page_up, Key::page_up, Key::page_up});
        CHECK(box.value() == 35);
        ships.press({Key::page_up});
        CHECK(box.value() == 40);
        ships.press({Key::page_down});
        CHECK(box.value() == 30);
        ships.press({Key::left, Key::enter});
        CHECK(box.value() == 29);
        CHECK(openmoo2::test::arrows_reach_all(box.mark_fields()));
        ships.choose(3);
        CHECK(scrapped == std::vector<int>{29});
    }
    // Page Up and Page Down meet the number they mean on every bar.
    for (const int most : {1, 7, 40, 206, 207, 255}) {
        ui::FreighterBoxScreen box(nullptr, {.most = most}, nullptr);
        for (int value = 0; value <= most; ++value) {
            box.set_value(value);
            for (const bool up : {true, false}) {
                const ui::MarkFields fields = box.mark_fields();
                ui::InputEvent e;
                e.type = ui::InputEvent::Type::mouse_down;
                const render::Rect at = up ? fields.page_up.value() : fields.page_down.value();
                e.pos = {at.x, at.y};
                (void)box.handle(e);
                e.type = ui::InputEvent::Type::mouse_up;
                (void)box.handle(e);
                INFO("of " << most << " from " << value << " up " << up);
                CHECK(std::abs(box.value() - std::clamp(value + (up ? 10 : -10), 0, most)) <= (most > 206 ? 1 : 0));
                box.set_value(value);
            }
        }
    }
}

TEST_CASE("a question that weighs: Enter alone is no YES (#1786)", "[ui][boxes][mark]") {
    for (const bool classic : {false, true}) {
        for (const bool weighs : {false, true}) {
            CAPTURE(classic, weighs);
            std::vector<bool> answers;
            const auto open = [&] {
                auto box = std::make_unique<ui::ConfirmBoxScreen>(nullptr, nullptr, "?",
                                                                  [&answers](bool yes) { answers.push_back(yes); });
                if (weighs) {
                    box->set_weighs();
                }
                return std::make_unique<KeyWalk>(std::move(box), classic);
            };
            auto walk = open();
            walk->wait(1);  // the stack has seen the window
            walk->press({Key::enter});
            if (classic) {
                CHECK(answers.empty());  // a click at the pointer, beside both buttons
                all_mark_keys(*walk);
                CHECK_FALSE(walk->stack.marked_place());
                CHECK(answers.empty());
                continue;
            }
            if (!weighs) {
                CHECK(answers == std::vector<bool>{true});
                continue;
            }
            CHECK(answers.empty());
            walk->press({Key::enter});
            CHECK(answers == std::vector<bool>{false});
            walk = open();
            walk->press({Key::tab, Key::left, Key::enter});
            CHECK(answers == std::vector<bool>{false, true});
            walk = open();
            walk->letter('y');
            CHECK(answers.size() == 3);
        }
    }
}

TEST_CASE("offer of a leader with keys: the mark begins on REJECT (#1786)", "[ui][leaders][mark]") {
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        std::vector<bool> answers;
        const auto open = [&] {
            sim::LeaderRow row;
            row.cost = 30;
            return std::make_unique<KeyWalk>(
                std::make_unique<ui::LeaderOfferScreen>(std::make_shared<ui::LeaderOfferArt>(), row, 1,
                                                        ui::LeaderOfferMode::after_turn, 100, "",
                                                        [&answers](bool hired) { answers.push_back(hired); }),
                classic);
        };
        auto walk = open();
        if (classic) {
            all_mark_keys(*walk);
            CHECK_FALSE(walk->stack.marked_place());
            CHECK(answers.empty());
            continue;
        }
        walk->press({Key::tab});
        CHECK(walk->stack.marked_place() == ui::kLeaderOfferRejectField);
        walk->press({Key::right, Key::enter, Key::enter});  // HIRE, then the box with the answer
        CHECK(answers == std::vector<bool>{true});
        walk = open();
        walk->press({Key::tab, Key::enter, Key::enter});
        CHECK(answers == std::vector<bool>{true, false});
    }
}

TEST_CASE("bombing with keys: when the bombs are used up the mark goes to the button that leaves (#1788)",
          "[ui][battle][mark]") {
    using Button = sim::ColonyPopupButton;
    for (const bool all : {true, false}) {  // DROP ALL pressed; HALT marked while the last ones fall
        CAPTURE(all);
        std::vector<int> answers;
        int bombs = 3;
        const auto view = [&bombs] {
            sim::ColonyPopupView v;
            v.population = 5;
            v.bombs = bombs;
            v.attacker.counts[1] = 4;
            return v;
        };
        auto made = std::make_unique<ui::ColonyPopup>(
            std::make_shared<ui::ColonyPopupArt>(),
            ui::ColonyPopup::Model{.view = view,
                                   .drop = [&bombs] { return --bombs; },
                                   .answer = [&answers](int a) { answers.push_back(a); }});
        const ui::ColonyPopup& popup = *made;
        KeyWalk walk(std::move(made));
        const auto at = popup.mark_fields().named(static_cast<std::int64_t>(all ? Button::drop_all : Button::halt));
        REQUIRE(at);
        walk.go_to(*at);
        if (all) {
            walk.press_quickly(Key::enter);  // too soon after the window came, then in time
            walk.wait(ui::kMarkRestTicks);
            walk.press_quickly(Key::enter);
        }
        for (int n = 0; n < 600 && popup.bombing() != sim::BombingState::finished; ++n) {
            walk.wait(1);
        }
        REQUIRE(popup.bombing() == sim::BombingState::finished);
        walk.wait(1);
        const ui::MarkFields left = popup.mark_fields();
        REQUIRE(left.named(static_cast<std::int64_t>(Button::invade)));
        CHECK(popup.marked_name() == static_cast<std::int64_t>(Button::cancel));
        walk.press_quickly(Key::enter);
        CHECK(answers.empty());  // it has just come there
        walk.press({Key::enter});
        CHECK(answers == std::vector<int>{-1});
    }
}

TEST_CASE("set-up for several people with keys: a button that goes takes the mark from no other one (#1788)",
          "[ui][hotseat][mark]") {
    auto art = std::make_shared<ui::MultiplayerSetupArt>();
    auto picture = std::make_shared<render::Sprite>();
    picture->size = {20, 10};
    picture->coding = render::Sprite::Coding::raw;
    picture->bytes.assign(200, 7);
    for (auto& mode : art->modes) {
        mode.fill(picture);
    }
    for (auto& button : art->buttons) {
        button.fill(picture);
    }
    std::size_t stayed = 0;
    for (std::size_t place = 0, count = 1; place < count; ++place) {
        KeyWalk walk(std::make_unique<ui::MultiplayerSetupScreen>(art, ui::MultiplayerMode::modem, nullptr));
        count = walk.stack.top()->mark_fields().places.size();
        walk.go_to(place);
        const auto before = walk.stack.marked_place();
        REQUIRE(before);
        walk.letter('h');  // one computer: two buttons are gone
        walk.wait(1);
        const std::vector<render::Rect> left = walk.stack.top()->mark_fields().places;
        REQUIRE(left.size() < count);
        INFO("place " << place);
        if (std::ranges::find(left, *before) != left.end()) {
            ++stayed;
            CHECK(walk.stack.marked_place() == before);
        } else {
            CHECK(walk.stack.marked_place() == left.at(walk.stack.top()->mark_fields().first));
        }
    }
    CHECK(stayed > 2);
}

// The fields read in the original while the second human answers (2026-12-28).
TEST_CASE("answer to another human: a line takes the click on its whole width (#2060)", "[ui][audience]") {
    std::vector<int> answers;
    const auto click = [&](render::Point at) {
        auto art = std::make_shared<ui::AudienceArt>();
        art->counter_menu = {"well?", {"accept", "reject", "more"}};
        ui::ScreenStack stack;
        stack.push(std::make_unique<ui::HumanAnswerScreen>(
            sim::AudienceView{}, art, "words", render::Point{500, 300},
            [&answers](int entry, render::Point) { answers.push_back(entry); }));
        ui::InputEvent e;
        e.pos = at;
        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            e.type = type;
            stack.handle(e);
        }
    };
    for (const render::Point at : {render::Point{255, 138}, {220, 158}, {10, 159}, {255, 180}, {10, 181}, {200, 201}}) {
        click(at);
    }
    CHECK(answers == std::vector<int>{0, 0, 0, 1, 2, 2});
    for (const render::Point at : {render::Point{60, 137}, {256, 145}, {9, 145}, {60, 202}}) {
        click(at);
    }
    CHECK(answers.size() == 6);
}

TEST_CASE("answer to another human: over the map of a demanded system the answers stand higher (#2068)",
          "[ui][audience]") {
    auto art = std::make_shared<ui::AudienceArt>();
    art->counter_menu = {"well?", {"yes", "no"}};
    // The entry a click at this row chooses, with and without a system; -5 = none. The rows are those of the original.
    const auto chosen = [&](std::int32_t y, bool system) {
        int got = -5;
        ui::HumanAnswerScreen screen({}, art, "give it", {}, [&got](int entry, render::Point) { got = entry; });
        if (system) {
            screen.show_system({.name = "star", .planets = {"small"}});
        }
        (void)screen.handle(
            {.type = ui::InputEvent::Type::mouse_down, .pos = {40, y}, .button = ui::MouseButton::left});
        const auto lit = screen.mark_fields().places;
        CHECK(lit.front().y == (system ? 119 : 135));
        return got;
    };
    CHECK(chosen(129, true) == 0);
    CHECK(chosen(150, true) == 1);
    CHECK(chosen(170, true) == -5);
    CHECK(chosen(129, false) == -5);
    CHECK(chosen(150, false) == 0);
    CHECK(chosen(170, false) == 1);
    // The pointer still rests on the map, where the second answer would stand without it: the first one is lit.
    ui::HumanAnswerScreen screen({}, art, "give it", {40, 170}, ui::HumanAnswer{});
    CHECK(screen.lit_line() == 1);
    screen.show_system({.name = "star"});
    CHECK(screen.lit_line() == 0);
}

TEST_CASE("answer to another human: after a page is turned the line under the pointer is lit (#2060)",
          "[ui][audience]") {
    auto art = std::make_shared<ui::AudienceArt>();
    art->counter_menu.entries.assign(30, "item");
    art->counter_menu.entries.push_back("cancel");
    art->next_page = "next";
    art->previous_page = "previous";
    std::vector<int> answers;
    ui::HumanAnswerScreen screen(
        sim::AudienceView{}, art, "words", render::Point{500, 300},
        [&answers](int entry, render::Point) { answers.push_back(entry); }, true);
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    const auto line = [](std::int32_t i) { return render::Point{60, 138 + 21 * i + 8}; };
    e.pos = line(11);  // "next page"; the second page has an item there
    screen.handle(e);
    CHECK(screen.lit_line() == 11);
    e.pos = line(0);  // "previous page"
    screen.handle(e);
    CHECK(screen.lit_line() == 0);
    CHECK(answers.empty());
    e.pos = line(11);
    screen.handle(e);
    screen.handle(e);
    CHECK(answers == std::vector<int>{21});  // the item that was lit
    e.type = ui::InputEvent::Type::mouse_move;
    e.pos = line(3);
    screen.handle(e);
    CHECK(screen.lit_line() == 3);
}
