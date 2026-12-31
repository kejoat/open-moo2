// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated: small things of the running original that Classic did not do yet, played on the program's own screens in
// both modes: the name of a star after an outpost was founded with the animations off (#1640), the notice of an own
// outpost in the star box (#1648), the edges of POOL and DISMISS (#1649), the order in which transports land (#1652).
// Also compares open map boxes with fresh ones after a resize. Runs when MOO2_LBX_DIR names the data folder and
// MOO2_SAVE_DIR the folder of the recorded saves.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "battle_play.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/growing_box.hpp"
#include "openmoo2/ui/guide_places.hpp"
#include "openmoo2/ui/leaders_screen.hpp"
#include "openmoo2/ui/star_system_popup.hpp"

using namespace openmoo2;
using namespace openmoo2::test;
namespace fs = std::filesystem;

namespace {

constexpr std::uint8_t kOutpostShip = 4;

// The recorded game on its map, or a skipped test.
std::unique_ptr<Game> recorded(save::SidecarMode mode, const fs::path& folder) {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string saves = content::environment_variable("MOO2_SAVE_DIR");
    if (data.empty() || saves.empty()) {
        SKIP("MOO2_LBX_DIR or MOO2_SAVE_DIR is not set");
    }
    static const auto rules = [] {
        auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(loaded);
        return std::make_shared<const content::GameRules>(std::move(*loaded));
    }();
    fs::create_directories(folder);
    auto g = open(content::from_utf8(saves) / "SAVE_011.GAM", data, mode, rules, folder);
    g->stack.set_fade_speed(0);
    for (int n = 0; n < 20 && g->shown() != "galaxy-map"; ++n) {
        g->key(ui::Key::escape);
        g->run(30);
    }
    g->run(60);
    REQUIRE(g->shown() == "galaxy-map");
    return g;
}

struct Place {
    int star = -1, planet = -1;
};

// An outpost ship of the viewer in orbit of a star where nobody lives, with a planet to settle; `asks`: the turn has
// just ended and the ship has its order, so the question comes. No other ship of the viewer is left on the map.
Place settler(Game& g, bool asks) {
    constexpr int kNone = -1, kPlanetStar = 2, kPlanetKind = 4, kPlanet = 3, kController = 0x37, kDeclined = 0x35,
                  kExplored = 0x33, kFreeMode = 5;
    auto next = *g.session.save;
    auto state = save::to_turn_state(next, "settler");
    REQUIRE(state);
    const int viewer = g.session.viewer;
    Place to;
    for (int p = 0; p < state->num_planets && to.planet == kNone; ++p) {
        const int star = state->planets.u8(p, kPlanetStar);
        bool empty = state->planets.u8(p, kPlanetKind) == kPlanet;
        for (int other = 0; other < state->num_planets; ++other) {
            empty = empty && (state->planets.u8(other, kPlanetStar) != star || state->planets.i16(other, 0) == kNone);
        }
        for (int s = 0; s < state->num_ships; ++s) {  // nor a ship of somebody else
            empty = empty && (state->ships.u8(s, 0x64) > 2 || state->ships.u16(s, 0x65) != star);
        }
        if (empty) {
            to = {star, p};
        }
    }
    REQUIRE(to.planet != kNone);
    for (int s = 0; s < state->num_ships; ++s) {
        if (state->ships.u8(s, 0x63) == viewer) {
            state->ships.w8(s, 0x64, kFreeMode);
        }
    }
    const int ship = state->num_ships;
    REQUIRE(ship < state->ships.count());
    state->num_ships = ship + 1;
    for (int k = 0; k < state->ships.record_size(); ++k) {
        state->ships.w8(ship, k, 0);
    }
    state->ships.w8(ship, 0x11, kOutpostShip);
    state->ships.w8(ship, 0x63, viewer);
    state->ships.w16(ship, 0x65, to.star);
    const save::Star& star = next.stars[static_cast<std::size_t>(to.star)];
    state->ships.w16(ship, 0x67, star.x);
    state->ships.w16(ship, 0x69, star.y);
    state->ships.w16(ship, 0x74, 0xFFFF);
    state->ships.w16(ship, 0x1C, asks ? to.planet : 0xFFFF);
    state->ships.w8(ship, 0x24, asks ? 1 : 0);
    state->stars.w8(to.star, kController, viewer);
    state->stars.add_to_mask(to.star, kExplored, static_cast<int>(sim::layout_of(state->players).bit(viewer)));
    state->stars.set_mask(to.star, kDeclined, 0);
    if (asks) {
        state->colonise_done.fill(0);
        state->reports_done = 0;
    }
    REQUIRE_FALSE(save::apply_turn_state(next, *state));
    g.session.save = std::make_shared<const save::SaveFile>(std::move(next));
    auto map = app::build_galaxy_map(g.session, "settler");
    REQUIRE(map);
    if (asks) {
        app::arm_research_prompt(g.session, **map);
    }
    g.stack.request(ui::Transition::restart(std::move(*map)));
    return to;
}

// Closes the windows before the one called `name`; false when the map stays instead.
bool come_to(Game& g, const std::string& name) {
    for (int n = 0; n < 40; ++n) {
        g.run(120);
        if (g.shown() == name) {
            return true;
        }
        if (g.shown() == "galaxy-map") {
            return false;
        }
        g.key(ui::Key::escape);
        g.run(5);
        if (g.shown() != name) {
            g.click({320, 300});
        }
    }
    return false;
}

// Clicks through the open box until something else is on top or the game has changed: where its planets lie depends on
// the system.
void click_a_planet(Game& g) {
    const std::string box = g.shown();
    ui::GuideAnswer close;
    g.stack.top()->guide_place({.part = ui::GuidePart::button, .button = ui::GuideButton::back}, close);
    for (int y = 60; y < 420; y += 4) {
        for (int x = 60; x < 580; x += 4) {
            const auto before = g.session.save;
            if (box == "planet-choice" && close.field.contains({x, y})) {
                continue;
            }
            g.click({x, y});
            g.run(2);
            if (g.shown() == "notice-box" && box == "planet-choice") {
                g.key(ui::Key::escape);
                g.run(2);
            }
            if (g.shown() != box || g.session.save != before) {
                return;
            }
        }
    }
}

// Presses the outpost button of the only fleet: the question for the planet opens.
void press_outpost(Game& g) {
    g.run(60);
    REQUIRE(g.shown() == "galaxy-map");
    const auto& map = dynamic_cast<const ui::GalaxyMapScreen&>(*g.stack.top());
    std::optional<render::Point> icon;
    for (std::size_t i = 0; i < map.view().fleets.size() && !icon; ++i) {
        if (map.view().fleets[i].owner == g.session.viewer) {
            icon = map.icon_position(i);
        }
    }
    REQUIRE(icon);
    g.click({icon->x + 2, icon->y + 2});
    g.run(60);
    REQUIRE(g.shown() == "fleet-panel");
    const auto layout = dynamic_cast<const ui::FleetPanel&>(*g.stack.top()).layout();
    const auto at = std::ranges::find(layout.buttons, ui::PanelButton::outpost);
    REQUIRE(at != layout.buttons.end());
    const render::Rect r = layout.button(static_cast<std::size_t>(at - layout.buttons.begin()));
    g.click({r.x + r.w / 2, r.y + r.h / 2});
    g.run(60);
    REQUIRE(g.shown() == "planet-choice");
}

// ... and takes a planet of its star.
void found_by_button(Game& g) {
    press_outpost(g);
    click_a_planet(g);
}

}  // namespace

TEST_CASE("map boxes: the fleet panel that comes back after another window size stands at its fleet (#2599)",
          "[app][wide][data]") {
    const fs::path folder = unique_root("openmoo2-panel-comes-back");
    for (const bool resized : {false, true}) {
        CAPTURE(resized);
        auto g = recorded(save::SidecarMode::modern, folder);
        const auto star = static_cast<std::size_t>(settler(*g, false).star);
        g->session.options.expanding_help = false;
        g->run(60);
        // The side on which it opens at first: it comes back there while there is room (#2835).
        ui::MapBoxSide side;
        {
            auto& map = dynamic_cast<ui::GalaxyMapScreen&>(*g->stack.top());
            const auto icon = sim::fleet_at_star(map.view(), star, static_cast<std::uint8_t>(g->session.viewer));
            REQUIRE(icon);
            const auto first = map.open_fleet(*icon);
            side = ui::side_of_map_box(dynamic_cast<const ui::FleetPanel&>(*first.next).place());
        }
        press_outpost(*g);
        if (resized) {
            g->stack.set_canvas({1080, 720});
        }
        g->key(ui::Key::escape);
        g->run(60);
        REQUIRE(g->shown() == "fleet-panel");
        const auto& back = dynamic_cast<const ui::FleetPanel&>(*g->stack.top());
        const render::Point place = back.place(), shift{back.frame_x(), back.frame_y()};
        g->key(ui::Key::escape);
        g->run(60);
        REQUIRE(g->shown() == "galaxy-map");
        auto& map = dynamic_cast<ui::GalaxyMapScreen&>(*g->stack.top());
        const auto icon = sim::fleet_at_star(map.view(), star, static_cast<std::uint8_t>(g->session.viewer));
        REQUIRE(icon);
        auto fresh = map.open_fleet(*icon);
        REQUIRE(fresh.next);
        fresh.next->set_canvas(map.whole_picture());
        auto& panel = dynamic_cast<ui::FleetPanel&>(*fresh.next);
        (void)panel.stand_on(side);
        CHECK(panel.place() == place);
        CHECK(render::Point{panel.frame_x(), panel.frame_y()} == shift);
    }
    fs::remove_all(folder);
}

TEST_CASE("map boxes: after a resize the box and growing frame match one opened there on its side (#2835)",
          "[app][wide][classic][data]") {
    const fs::path folder = unique_root("openmoo2-map-box-resize");
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        for (const bool fleet : {false, true}) {
            const bool classic = mode == save::SidecarMode::classic;
            CAPTURE(classic, fleet);
            auto g = recorded(mode, folder);
            const auto star = static_cast<std::size_t>(settler(*g, false).star);
            g->run(60);
            REQUIRE(g->shown() == "galaxy-map");
            auto& map = dynamic_cast<ui::GalaxyMapScreen&>(*g->stack.top());
            const auto icon = sim::fleet_at_star(map.view(), star, static_cast<std::uint8_t>(g->session.viewer));
            REQUIRE(icon);
            g->session.options.auto_select_colony = false;
            g->session.options.expanding_help = true;
            const auto open = [&] { return fleet ? map.open_fleet(*icon) : map.open_star(star); };
            const auto corner = [fleet](const ui::Screen& screen) {
                return fleet ? dynamic_cast<const ui::FleetPanel&>(screen).place()
                             : dynamic_cast<const ui::StarSystemPopup&>(screen).origin();
            };
            const auto side_now = [&corner](const ui::Screen& screen) { return ui::side_of_map_box(corner(screen)); };
            g->session.options.expanding_help = false;
            const ui::MapBoxSide side = side_now(*open().next);
            g->session.options.expanding_help = true;
            const auto width = *g->session.panel_width;
            auto first = open();
            REQUIRE(first.next);
            REQUIRE(first.next->name() == "growing-box");
            g->stack.push(std::move(first.next));
            for (int step = 0; step < 4; ++step) {
                g->stack.tick();
            }
            const render::Size large{1080, 720};
            if (!classic) {
                g->stack.set_canvas(large);
            } else {
                *g->session.panel_width = width;  // Classic places the panel by its predecessor's width.
            }
            auto fresh = open();
            REQUIRE(fresh.next);
            REQUIRE(fresh.next->name() == "growing-box");
            fresh.next->set_canvas(map.whole_picture());
            for (int step = 0; step < 4; ++step) {
                (void)fresh.next->tick();
            }
            ui::Surface actual, expected;
            g->stack.top()->draw(actual);
            fresh.next->draw(expected);
            const auto opened = dynamic_cast<ui::GrowingBoxScreen&>(*fresh.next).take_box();
            const bool same_side = side_now(*opened) == side;
            CAPTURE(same_side);
            if (same_side) {  // else the frame grows to its old side (fleet_panel_test.cpp)
                CHECK(std::ranges::equal(actual.pixels().pixels(), expected.pixels().pixels()));
            }
            if (!classic) {
                (void)dynamic_cast<ui::MapBoxScreen&>(*opened).stand_on(side);
            }
            CHECK(g->stack.top()->frame_x() == opened->frame_x());
            CHECK(g->stack.top()->frame_y() == opened->frame_y());
            for (int step = 4; step <= ui::kGrowingSteps; ++step) {
                g->stack.tick();
            }
            REQUIRE(g->shown() == (fleet ? "fleet-panel" : "star-system-popup"));
            const auto original = corner(*g->stack.top());
            g->session.options.expanding_help = false;
            for (const auto size : {ui::kScreenSize, large, render::Size{840, 480}, ui::kScreenSize}) {
                CAPTURE(size.w, size.h);
                const ui::MapBoxSide before = side_now(*g->stack.top());
                g->stack.set_canvas(size);
                const auto& box = *g->stack.top();
                if (classic) {
                    CHECK(box.frame_shift() == 0);
                    CHECK(corner(box) == original);
                } else {
                    auto again = open();
                    REQUIRE(again.next);
                    again.next->set_canvas(map.whole_picture());
                    (void)dynamic_cast<ui::MapBoxScreen&>(*again.next).stand_on(before);
                    CHECK(box.frame_x() == again.next->frame_x());
                    CHECK(box.frame_y() == again.next->frame_y());
                    CHECK(corner(box) == corner(*again.next));
                }
            }
        }
    }
    fs::remove_all(folder);
}

TEST_CASE("classic details: a star's name is asked for after an outpost when the animations are off (#1640)",
          "[app][classic][data]") {
    const fs::path folder = unique_root("openmoo2-outpost-name");
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        for (const bool animations : {false, true}) {
            for (const bool button : {false, true}) {
                CAPTURE(mode == save::SidecarMode::classic, animations, button);
                auto g = recorded(mode, folder);
                g->session.options.animations = animations;
                const Place to = settler(*g, !button);
                if (button) {
                    found_by_button(*g);
                } else {
                    REQUIRE(come_to(*g, "confirm-box"));
                    g->key(ui::Key::character, 'y');
                }
                g->run(5);
                const auto star = static_cast<std::size_t>(to.star);
                const auto lives = [&] {  // somebody lives at the star now
                    return std::ranges::any_of(g->session.save->stars[star].orbit, [&](std::uint16_t planet) {
                        return planet < g->session.save->planets.size() &&
                               g->session.save->planets[planet].colony != 0xFFFF;
                    });
                };
                CHECK(lives());
                const std::string name = g->session.save->stars[star].name;
                const bool asks = mode == save::SidecarMode::classic && !animations;
                CHECK((g->shown() == "home-star-prompt") == asks);
                CHECK(g->shown() != "landing");
                if (g->shown() != "home-star-prompt") {
                    continue;
                }
                // The new name counts, and the map goes on: no scene and no colony screen.
                g->key(ui::Key::character, 'Q');
                const auto held = g->stack.top()->held_buttons();  // ACCEPT; Enter is a click at the pointer in Classic
                REQUIRE_FALSE(held.empty());
                const render::Rect accept = held.front().field;
                g->click({accept.x + accept.w / 2, accept.y + accept.h / 2});
                g->run(3);
                CHECK(g->session.save->stars[star].name != name);
                CHECK(g->shown() != "home-star-prompt");
                CHECK(g->shown() != "colony");
                CHECK(g->shown() != "landing");
                CHECK_FALSE(g->session.pending_landing);
            }
        }
    }
    fs::remove_all(folder);
}

TEST_CASE("classic details: a click on an own outpost in the star box says that it is one (#1648)",
          "[app][classic][data]") {
    const fs::path folder = unique_root("openmoo2-outpost-notice");
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        for (const bool outpost : {true, false}) {
            CAPTURE(mode == save::SidecarMode::classic, outpost);
            auto g = recorded(mode, folder);
            g->session.options.auto_select_colony = false;
            // An own colony becomes an outpost.
            auto next = *g->session.save;
            const auto own = std::ranges::find_if(next.colonies, [&](const save::Colony& c) {
                return c.used() && c.owner == g->session.viewer && c.raw[6] == 0;
            });
            REQUIRE(own != next.colonies.end());
            own->raw[6] = outpost ? 1 : 0;
            const auto colony = static_cast<std::uint16_t>(own - next.colonies.begin());
            const std::size_t star = next.planets[own->planet].star;
            g->session.save = std::make_shared<const save::SaveFile>(std::move(next));
            auto map = app::build_galaxy_map(g->session, "outpost");
            REQUIRE(map);
            const auto& stars = dynamic_cast<const ui::GalaxyMapScreen&>(**map);
            std::optional<render::Point> at;
            for (int k = 0; k < 505 * 399 && !at; ++k) {
                const render::Point p{22 + k % 505, 22 + k / 505};
                at = stars.star_at(p) == star && !stars.icon_at(p) ? std::optional{p} : std::nullopt;
            }
            REQUIRE(at);
            g->stack.request(ui::Transition::restart(std::move(*map)));
            g->run(30);
            g->click(*at);
            g->run(30);
            REQUIRE(g->shown() == "star-system-popup");
            const auto& box = dynamic_cast<const ui::StarSystemPopup&>(*g->stack.top());
            const auto planet = std::ranges::find(box.art().planets, colony, &ui::PopupPlanet::colony);
            REQUIRE(planet != box.art().planets.end());
            const render::Rect field = ui::popup_planet_field(box.art(), *planet);
            g->click({box.origin().x + field.x + field.w / 2, box.origin().y + field.y + field.h / 2});
            g->run(5);
            CHECK(g->shown() == (outpost ? "notice-box" : "colony"));
            if (outpost) {  // closed like every notice, the star box stays
                g->key(ui::Key::escape);
                g->run(5);
                CHECK(g->shown() == "star-system-popup");
            }
        }
    }
    fs::remove_all(folder);
}

TEST_CASE("classic details: transports land in the order of the fleet panel (#1652)", "[app][classic][data]") {
    const fs::path folder = unique_root("openmoo2-transport-order");
    constexpr std::size_t kKind = 0x11, kInfantry = 0x130, kHomeColony = 4, kWarship = 12;
    constexpr std::uint8_t kGone = 5;
    // As played in the original: the ships 12, 13 and 14 are transports, a warship stands behind them in the table, and
    // the panel shows it first, then 13, 14 and 12. The barracks hold 7: with 6 there is room for one, with 2 for two.
    struct Case {
        std::uint8_t infantry;
        std::vector<std::size_t> landed;
    };
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        for (const Case& c : {Case{6, {13}}, Case{2, {13, 14}}}) {
            CAPTURE(mode == save::SidecarMode::classic, c.infantry);
            auto g = recorded(mode, folder);
            auto next = *g->session.save;
            const std::size_t behind = next.ship_count;
            next.ships[behind] = next.ships[kWarship];
            next.ship_count = static_cast<std::uint16_t>(behind + 1);
            for (const std::size_t ship : {12U, 13U, 14U}) {
                next.ships[ship].raw[kKind] = 2;
            }
            next.colonies[kHomeColony].raw[kInfantry] = c.infantry;
            g->session.save = std::make_shared<const save::SaveFile>(std::move(next));
            auto map = app::build_galaxy_map(g->session, "transports");
            REQUIRE(map);
            g->stack.request(ui::Transition::restart(std::move(*map)));
            g->run(30);
            g->click({374, 38});
            g->run(30);
            REQUIRE(g->shown() == "fleet-panel");
            const auto& panel = dynamic_cast<const ui::FleetPanel&>(*g->stack.top());
            CHECK(panel.slots() == std::vector<std::uint16_t>{static_cast<std::uint16_t>(behind), 13, 14, 12});
            const auto& buttons = panel.layout().buttons;
            const auto at = std::ranges::find(buttons, ui::PanelButton::transport);
            REQUIRE(at != buttons.end());
            const render::Rect r = panel.layout().button(static_cast<std::size_t>(at - buttons.begin()));
            g->click({r.x + r.w / 2, r.y + r.h / 2});
            g->run(30);
            REQUIRE(g->shown() == "planet-choice");
            click_a_planet(*g);
            std::vector<std::size_t> landed;
            for (const std::size_t ship : {12U, 13U, 14U}) {
                if (g->session.save->ships[ship].mode == kGone) {
                    landed.push_back(ship);
                }
            }
            CHECK(landed == c.landed);
        }
    }
    fs::remove_all(folder);
}

TEST_CASE("classic details: POOL and DISMISS answer in their last column and row (#1649)", "[app][classic][data]") {
    const fs::path folder = unique_root("openmoo2-pool-edge");
    struct Case {
        render::Point at;
        ui::LeadersMode mode;
    };
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        // The original's fields: 75 x 28 from 388,441 and 463,441. 462,455 was clicked there.
        for (const Case& c : {Case{{462, 455}, ui::LeadersMode::pool}, Case{{388, 468}, ui::LeadersMode::pool},
                              Case{{463, 441}, ui::LeadersMode::dismiss}, Case{{537, 468}, ui::LeadersMode::dismiss},
                              Case{{470, 469}, ui::LeadersMode::none}}) {
            CAPTURE(mode == save::SidecarMode::classic, c.at.x, c.at.y);
            auto g = recorded(mode, folder);
            g->click({356, 452});
            g->run(90);
            REQUIRE(g->shown() == "leaders");
            g->click(c.at);
            CHECK(dynamic_cast<const ui::LeadersScreen&>(*g->stack.top()).state().mode == c.mode);
        }
    }
    fs::remove_all(folder);
}
