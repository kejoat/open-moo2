// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The comforts of the running program (#234): idle colonies and fleets, the quick save, the auto-save files and the
// question before the turn. Synthetic data.
#include "openmoo2/app/comforts.hpp"

#include <catch2/catch_test_macros.hpp>

#include "openmoo2/app/app.hpp"

using namespace openmoo2;

namespace {

sim::ColoniesListRow row_of(std::uint16_t colony, std::int16_t item, bool autobuild = false) {
    sim::ColoniesListRow row;
    row.colony = colony;
    row.item = item;
    row.autobuild = autobuild;
    return row;
}

}  // namespace

TEST_CASE("app: the next idle colony goes round the colonies that build nothing", "[app][comforts]") {
    sim::ColoniesListView view;
    view.rows = {row_of(3, sim::kNoQueueItem), row_of(5, 12), row_of(8, sim::kNoQueueItem, true),
                 row_of(9, sim::kNoQueueItem)};
    CHECK(app::next_idle_colony(view, std::nullopt) == 3);
    CHECK(app::next_idle_colony(view, std::uint16_t{3}) == 9);  // 5 builds, 8 builds automatically
    CHECK(app::next_idle_colony(view, std::uint16_t{9}) == 3);
    view.rows = {row_of(5, 12)};
    CHECK_FALSE(app::next_idle_colony(view, std::nullopt).has_value());
}

TEST_CASE("app: the next idle fleet goes round the viewer's fleets at stars", "[app][comforts]") {
    sim::GalaxyView view;
    view.stars.resize(6);
    const auto add = [&](std::uint8_t owner, sim::FleetSpot spot, std::uint16_t star) {
        sim::FleetSight f{};
        f.owner = owner;
        f.spot = spot;
        f.star = star;
        view.fleets.push_back(f);
    };
    add(0, sim::FleetSpot::star_primary, 4);
    add(1, sim::FleetSpot::star_primary, 2);  // another empire's
    add(0, sim::FleetSpot::star_primary, 1);
    CHECK(app::next_idle_fleet(view, 0, std::nullopt) == std::size_t{2});
    CHECK(app::next_idle_fleet(view, 0, std::uint16_t{1}) == std::size_t{0});
    CHECK(app::next_idle_fleet(view, 0, std::uint16_t{4}) == std::size_t{2});
    CHECK_FALSE(app::next_idle_fleet(view, 5, std::nullopt).has_value());
}
