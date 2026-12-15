// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The fleets screen without game data: the grid order of a fleet, the entering state, the small icons' places and the
// buttons that follow the state (docs/re/fleets-screen.md). Data-gated comparison with captures: fleets_data_test.cpp.
#include "openmoo2/ui/fleets_screen.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

namespace {

sim::FleetsShip ship(std::uint8_t kind, std::uint8_t hull, std::uint8_t picture) {
    sim::FleetsShip s;
    s.kind = kind;
    s.hull = hull;
    s.picture = picture;
    return s;
}

sim::FleetSight icon(std::uint8_t owner, sim::FleetSpot spot, std::uint16_t star) {
    sim::FleetSight f;
    f.owner = owner;
    f.picture = owner;
    f.spot = spot;
    f.star = star;
    return f;
}

// A map of three stars at the corners and in the middle of a 36-star galaxy (scale 15).
sim::FleetsView map_view() {
    sim::FleetsView v;
    v.viewer = 1;
    v.map_scale = 15;
    for (const auto& [x, y] : {std::pair<int, int>{0, 0}, {334, 124}, {600, 300}}) {
        sim::PlanetsMapStar s;
        s.x = static_cast<std::uint16_t>(x);
        s.y = static_cast<std::uint16_t>(y);
        v.stars.push_back(s);
    }
    return v;
}

ui::FleetsArt icon_art() {
    ui::FleetsArt art;
    auto sprite = std::make_shared<render::Sprite>();
    sprite->size = {10, 9};
    for (auto& pic : art.small_icons) {
        pic[0] = sprite;
    }
    return art;
}

}  // namespace

TEST_CASE("fleets screen: the grid lists the highest hull and picture first, then colony ships, transports, outposts",
          "[ui][fleets]") {
    std::vector<sim::FleetsShip> ships{ship(4, 0, 0), ship(1, 0, 45), ship(0, 0, 3),
                                       ship(2, 0, 9), ship(0, 2, 5),  ship(0, 0, 7)};
    sim::sort_fleet_ships(ships);
    REQUIRE(ships.size() == 6);
    CHECK(ships[0].hull == 2);     // key 105
    CHECK(ships[1].picture == 7);  // key 7
    CHECK(ships[2].picture == 3);
    CHECK(ships[3].kind == 1);  // -1
    CHECK(ships[4].kind == 2);  // -2
    CHECK(ships[5].kind == 4);  // -3
}

TEST_CASE("fleets screen: the screen starts with the first fleet of the viewer in list order", "[ui][fleets]") {
    sim::FleetsView v = map_view();
    CHECK(v.first_own_icon() == -1);
    v.icons = {icon(3, sim::FleetSpot::star_primary, 0), icon(1, sim::FleetSpot::star_second, 1),
               icon(1, sim::FleetSpot::star_primary, 2)};
    v.ships.resize(3);
    v.ships[1] = {ship(0, 0, 1), ship(0, 0, 2)};
    CHECK(v.first_own_icon() == 1);
    const ui::FleetsState s = ui::fleets_initial_state(v);
    CHECK(s.icon == 1);
    CHECK(s.first_row == 0);
    CHECK(s.selected.size() == 2);
}

TEST_CASE("fleets screen: a star's marker centre follows the map scale", "[ui][fleets]") {
    const sim::FleetsView v = map_view();
    // x0 + (x * 1000 / 15) * 10 / (506000 / 305), y likewise with 400000 / 182
    CHECK(ui::fleets_star_at(v, 0) == render::Point{15, 52});
    CHECK(ui::fleets_star_at(v, 1) ==
          render::Point{15 + (334 * 1000 / 15) * 10 / 1659, 52 + (124 * 1000 / 15) * 10 / 2197});
    CHECK(ui::fleets_star_at(v, 1) ==
          render::Point{149, 89});  // the home star of the sample game (checked in a capture)
}

TEST_CASE("fleets screen: small icons sit around the star by slot", "[ui][fleets]") {
    sim::FleetsView v = map_view();
    v.icons = {icon(0, sim::FleetSpot::star_primary, 1), icon(0, sim::FleetSpot::star_second, 1),
               icon(0, sim::FleetSpot::star_third, 1), icon(0, sim::FleetSpot::star_ordered, 1)};
    const ui::FleetsArt art = icon_art();
    // The star's anchor is its marker centre minus 3 (computed with the divisors + 1): (146, 86) here (checked in a
    // capture).
    CHECK(ui::fleets_icon_at(v, art, 0) == render::Point{150, 79});  // top right: (+4, -3 - h / 2)
    CHECK(ui::fleets_icon_at(v, art, 1) == render::Point{136, 81});  // left, (-w, -5)
    CHECK(ui::fleets_icon_at(v, art, 2) == render::Point{136, 90});  // the next one down (+h)
    CHECK(ui::fleets_icon_at(v, art, 3) == render::Point{141, 79});  // ordered: (-w / 2, -3 - h / 2)
}

TEST_CASE("fleets screen: an icon in transit sits at its own position", "[ui][fleets]") {
    sim::FleetsView v = map_view();
    sim::FleetSight f = icon(0, sim::FleetSpot::in_transit, sim::kNoStar);
    f.x = 334;
    f.y = 124;
    v.icons = {f};
    const ui::FleetsArt art = icon_art();
    // (334 * 10 / 15) = 222 -> 222 * 1000 / 1659 = 133; (124 * 10 / 15) = 82 -> 82 * 1000 / 2197 = 37; minus half the
    // icon
    CHECK(ui::fleets_icon_at(v, art, 0) == render::Point{15 + 133 - 5, 52 + 37 - 4});
}
