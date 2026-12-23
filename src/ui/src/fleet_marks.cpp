// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which ships of a fleet the mark keys select.
#include "openmoo2/ui/fleet_marks.hpp"

#include <algorithm>
#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::ui {
namespace {

using ShipClass = std::pair<std::uint8_t, std::uint8_t>;  // kind, hull (only of warships)

// Ships are of one class by kind, and warships also by hull.
ShipClass class_of(const sim::FleetsShip& ship) {
    return {ship.kind, ship.kind == 0 ? ship.hull : std::uint8_t{0}};
}

}  // namespace

// The new marks, nullopt when nothing fits; one class cycles through the listed classes.
std::optional<std::vector<bool>> fleet_marks(const std::vector<sim::FleetsShip>& ships, FleetMark what,
                                             const std::vector<bool>& now, std::optional<std::size_t> pointed,
                                             const std::vector<bool>& listed) {
    OPENMOO2_LOG_TRACE("ui", "fleet marks: rule {}, {} ships", static_cast<int>(what), ships.size());
    const auto pick = [&](const auto& wanted) {
        std::vector<bool> out(ships.size(), false);
        for (std::size_t i = 0; i < ships.size(); ++i) {
            out[i] = i < listed.size() && listed[i] && wanted(ships[i]);
        }
        return out;
    };
    const auto some = [](std::vector<bool> marks) -> std::optional<std::vector<bool>> {
        if (std::ranges::find(marks, true) == marks.end()) {
            return std::nullopt;
        }
        return marks;
    };
    const auto of_class = [&](ShipClass c) { return pick([c](const sim::FleetsShip& s) { return class_of(s) == c; }); };
    switch (what) {
        case FleetMark::none:
            return std::vector<bool>(ships.size(), false);
        case FleetMark::all:
            return some(pick([](const sim::FleetsShip&) { return true; }));
        case FleetMark::armed:
            return some(pick([](const sim::FleetsShip& s) { return s.armed; }));
        case FleetMark::one_class:
            break;
    }
    if (pointed && *pointed < ships.size()) {
        return some(of_class(class_of(ships[*pointed])));
    }
    std::vector<ShipClass> classes;
    for (std::size_t i = 0; i < ships.size(); ++i) {
        if (i < listed.size() && listed[i] && std::ranges::find(classes, class_of(ships[i])) == classes.end()) {
            classes.push_back(class_of(ships[i]));
        }
    }
    for (std::size_t k = 0; k < classes.size(); ++k) {
        if (of_class(classes[k]) == now) {
            return of_class(classes[(k + 1) % classes.size()]);
        }
    }
    return classes.empty() ? std::nullopt : std::optional{of_class(classes.front())};
}

}  // namespace openmoo2::ui
