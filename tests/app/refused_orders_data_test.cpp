// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated (#1500, #1503): what the player is told after an order the game did not or only partly carry out.
// Transports sent to full barracks stay in orbit and the Remake says so; in a game in which no order is possible at
// all, the planets list and the colonies list give no reason of their own beside the program's notice; a war that is on
// already (#2383). Runs when MOO2_LBX_DIR names the data folder and, but for the last, OPENMOO2_HOTSEAT_BATTLE_SAVE a
// save of two humans.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "../../src/app/src/planets_undo.hpp"
#include "../new_game_input.hpp"
#include "openmoo2/app/colonist_orders.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/save/leaders_screen.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/races_screen.hpp"
#include "seat_table.hpp"

using namespace openmoo2;

namespace {

constexpr std::size_t kShipKind = 0x11, kShipOwner = 0x63, kShipMode = 0x64, kShipStar = 0x65;  // in a ship's record
constexpr std::size_t kInfantry = 0x130;                                                        // in a colony's record
constexpr std::uint8_t kTransport = 2;

void word_at(auto& raw, std::size_t at, std::uint16_t value) {
    raw[at] = static_cast<std::uint8_t>(value);
    raw[at + 1] = static_cast<std::uint8_t>(value >> 8);
}

// The planet of the capital of empire 0.
std::size_t capital(const save::SaveFile& game) {
    const auto& raw = game.players[0].raw;
    return static_cast<std::size_t>(raw[save::kPlayerCapitalOffset] | (raw[save::kPlayerCapitalOffset + 1] << 8));
}

// Two transports, and no other ship of empire 0, in orbit of its home star; `infantry` in the colony there.
void transports_at_home(save::SaveFile& game, std::uint16_t infantry) {
    const std::size_t planet = capital(game);
    const std::uint8_t star = game.planets[planet].star;
    word_at(game.colonies[game.planets[planet].colony].raw, kInfantry, infantry);
    seat_test::take_ships(game, 0);
    seat_test::take_ships(game, 1);
    int made = 0;
    for (std::size_t i = 0; i < game.ships.size() && made < 2; ++i) {
        save::Ship& s = game.ships[i];
        if (s.used()) {
            continue;
        }
        s.owner = 0;
        s.mode = 0;
        s.star_or_trip = star;
        s.x = game.stars[star].x;
        s.y = game.stars[star].y;
        s.raw[kShipKind] = kTransport;
        s.raw[kShipOwner] = 0;
        s.raw[kShipMode] = 0;
        word_at(s.raw, kShipStar, star);
        ++made;
    }
    REQUIRE(made == 2);
}

// Transports of empire 0 that have not landed.
std::size_t in_orbit(const seat_test::Table& t) {
    return static_cast<std::size_t>(std::ranges::count_if(
        t.session.save->ships, [](const save::Ship& s) { return s.owner == 0 && s.used() && s.mode <= 2; }));
}

void escape(seat_test::Table& t) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::escape;
    t.stack.handle(e);
    for (int n = 0; n < seat_test::kScreenTicks; ++n) {
        t.stack.tick();
    }
}

render::Point middle(const render::Rect& r) {
    return {r.x + (r.w / 2), r.y + (r.h / 2)};
}

// Opens the fleet panel of the two transports and presses the transport button.
void press_transport(seat_test::Table& t) {
    for (int n = 0; n < 20 && t.shown() != "galaxy-map"; ++n) {
        escape(t);
    }
    REQUIRE(t.shown() == "galaxy-map");
    const auto& map = dynamic_cast<const ui::GalaxyMapScreen&>(*t.stack.top());
    std::optional<render::Point> icon;
    for (std::size_t i = 0; i < map.view().fleets.size() && !icon; ++i) {
        if (map.view().fleets[i].owner == 0) {
            icon = map.icon_position(i);
        }
    }
    REQUIRE(icon);
    t.click(*icon);
    REQUIRE(t.shown() == "fleet-panel");
    const auto* panel = dynamic_cast<const ui::FleetPanel*>(t.stack.top());
    REQUIRE(panel != nullptr);
    if (panel->marked_slots().empty()) {
        t.click(middle(panel->layout().all_button()));
    }
    REQUIRE(panel->marked_slots().size() == 2);
    const auto& buttons = panel->layout().buttons;
    const auto at = std::ranges::find(buttons, ui::PanelButton::transport);
    REQUIRE(at != buttons.end());
    t.click(middle(panel->layout().button(static_cast<std::size_t>(at - buttons.begin()))));
    REQUIRE(t.shown() == "planet-choice");
}

// The home colony is one of the bodies of the choice: the box is clicked until the transports have been sent there,
// which closes it. The notice of a body that cannot be picked is put away.
void pick_home(seat_test::Table& t) {
    for (std::int32_t y = 80; y < 300; y += 9) {
        for (std::int32_t x = 120; x < 440; x += 9) {
            const std::uint64_t before = t.session.revision;
            t.click({x, y});
            if (t.session.revision != before) {
                return;
            }
            if (t.shown() != "planet-choice") {
                escape(t);
                REQUIRE(t.shown() == "planet-choice");
            }
        }
    }
    FAIL("no body of the choice took the transports");
}

}  // namespace

TEST_CASE("refused orders: transports that the barracks cannot take are named in the Remake (#1500)",
          "[app][orders][data]") {
    const seat_test::Given given;
    for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
        for (const std::uint16_t infantry : {std::uint16_t{500}, std::uint16_t{0}}) {
            CAPTURE(mode == save::SidecarMode::classic, infantry);
            const auto t =
                given.open(given.made([&](save::SaveFile& game) { transports_at_home(game, infantry); }), mode);
            t->sit(0);
            press_transport(*t);
            pick_home(*t);
            const bool full = infantry != 0;
            CHECK(in_orbit(*t) == (full ? 2U : 0U));
            CHECK((t->shown() == "notice-box") == (full && mode == save::SidecarMode::modern));
        }
    }
}

TEST_CASE("refused orders: no second reason when no order is possible at all (#1503)", "[app][orders][data]") {
    const seat_test::Given given;
    const auto t = given.open(given.made([](save::SaveFile&) {}));
    t->sit(0);
    app::Session& s = t->session;
    // A save from the middle of a turn that waits for a file of the data: every order is refused and says why.
    s.turn = std::make_shared<app::TurnRecord>();
    s.turn->kept = true;
    const std::size_t planet = capital(*s.save);
    const std::uint16_t colony = s.save->planets[planet].colony;

    // The colonists of a colony put down on another job of their own.
    const auto handlers = app::colonist_handlers(s);
    const ui::Transition dropped =
        handlers.drop({.colony = colony, .pop = 0}, colony, 1, [](std::optional<ui::CarriedColonists>) {}, [] {});
    CHECK(dropped.next == nullptr);
    CHECK_FALSE(s.data_notice.empty());

    // A colonise order taken back on the planets list, answered with YES.
    s.data_notice.clear();
    sim::PlanetsListShip ship;
    ship.eta.assign(s.save->stars.size(), 1);
    ship.star = static_cast<std::int16_t>(s.save->planets[planet].star);
    sim::PlanetsListPlanet goal;
    goal.name = "X";
    ui::Transition asked = app::undo_send_flow(s, ship, goal);
    REQUIRE(asked.next != nullptr);
    ui::ScreenStack stack;
    stack.set_fade_speed(0);
    stack.push(std::move(asked.next));
    ui::InputEvent yes;
    yes.type = ui::InputEvent::Type::key_down;
    yes.key = ui::Key::character;
    yes.character = 'y';
    stack.handle(yes);
    for (int n = 0; n < seat_test::kScreenTicks; ++n) {
        stack.tick();
    }
    CHECK_FALSE(s.data_notice.empty());  // the order was tried
    CHECK(stack.empty());
}

// DECLARE WAR and a click on the portrait: at peace the question, at war already a notice in the Remake and nothing in
// Classic, as in the original (docs/re/diplomacy-screen.md); no order is given.
TEST_CASE("refused orders: a war that is on already is named in the Remake (#2383)", "[app][orders][races][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
        for (const auto language : {Language::english, Language::german}) {
            for (const std::uint8_t treaty : {std::uint8_t{0}, std::uint8_t{4}, std::uint8_t{5}, std::uint8_t{6}}) {
                CAPTURE(mode == save::SidecarMode::classic, language == Language::german, treaty);
                auto built = save::build_new_game_save(test::make_input(2, 1, 1, 0x13572468), "test");
                REQUIRE(built.has_value());
                built->players[0].raw[save::kPlayerContactOffset + 1] = 1;
                built->players[0].raw[save::kPlayerTreatyOffset + 1] = treaty;
                app::Session s;
                s.rules = std::make_shared<const content::GameRules>(test::rules());
                s.save = std::make_shared<const save::SaveFile>(std::move(*built));
                s.save_name = "test";
                s.game_mode = mode;
                s.program_mode = mode;
                s.language = language;
                s.language_chosen = true;
                s.files = std::make_unique<content::DataFiles>(content::from_utf8(data));
                app::open_assets(s);
                auto screen = app::open_diplomacy_screen(s);
                INFO((screen ? std::string{} : screen.error()));
                REQUIRE(screen);
                ui::InputEvent press;
                press.type = ui::InputEvent::Type::mouse_down;
                press.button = ui::MouseButton::left;
                press.pos = middle(ui::kRacesButtons[2]);
                (void)(*screen)->handle(press);
                REQUIRE(dynamic_cast<const ui::RacesScreen&>(**screen).state().mode == ui::RacesMode::declare_war);
                press.pos = middle(ui::races_portrait_rect(0));
                const ui::Transition next = (*screen)->handle(press);
                CHECK(s.journal.empty());
                if (treaty == 0) {
                    REQUIRE(next.next != nullptr);
                    CHECK(next.next->name() == "confirm-box");
                } else if (mode == save::SidecarMode::classic) {
                    CHECK(next.next == nullptr);
                } else {
                    REQUIRE(next.next != nullptr);
                    REQUIRE(next.next->name() == "notice-box");
                    const std::string& said = dynamic_cast<const ui::NoticeBoxScreen&>(*next.next).text();
                    CHECK(said.starts_with(language == Language::german ? "Mit diesem Reich" : "You are already"));
                }
            }
        }
    }
}
