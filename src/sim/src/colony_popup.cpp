// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The colony box of an attack (colony_popup.hpp): the colony's data, the troops of both sides and the buttons offered.
#include "openmoo2/sim/colony_popup.hpp"

#include <cstddef>

namespace openmoo2::sim {
namespace {

// Offsets in the colony, planet, star and player records.
constexpr int kColonyPlanet = 0x02;
constexpr int kColonyPopulation = 0x0A;
constexpr int kColonyPops = 0x0C;
constexpr int kColonyBuildings = 0x136;
constexpr int kBuildingLast = 48;
constexpr std::array<int, 3> kShieldsBestFirst{0x17, 0x18, 0x1C};
constexpr int kPlanetStar = 0x02;
constexpr int kPlanetSize = 0x05;
constexpr int kPlanetType = 0x08;
constexpr int kStarNameSize = 15;
constexpr int kStarOrbits = 0x4A;
constexpr int kStarOrbitCount = 5;
constexpr int kPlayerRace = 0x25;
constexpr int kPlayerBestTanks = 0x12F;     // technology state 3 = known
constexpr int kPlayerBestInfantry = 0x1A7;  // technology state 3 = known
constexpr int kPlayerMindPick = 0x8B8;
constexpr int kKnown = 3;

// One side's troops with the empire's race picture and better equipment.
PopupTroops troops(const EconomyState& s, int player, const std::array<int, 4>& counts) {
    PopupTroops t;
    t.counts = counts;
    if (player >= 0 && player < s.players.count()) {
        t.race = s.players.u8(player, kPlayerRace);
        t.better_tanks = s.players.u8(player, kPlayerBestTanks) == kKnown;
        t.better_infantry = s.players.u8(player, kPlayerBestInfantry) == kKnown;
    }
    return t;
}

}  // namespace

// The box's data; `record` is a bombardment already run, whose losses come off the defenders.
ColonyPopupView colony_popup_view(const EconomyState& s, const ColonyChoice& choice, const BombRecord* record) {
    ColonyPopupView v;
    const int c = choice.colony;
    v.colony = c;
    v.planet = s.colonies.i16(c, kColonyPlanet);
    v.planet_type = s.planets.u8(v.planet, kPlanetType);
    v.planet_size = s.planets.u8(v.planet, kPlanetSize);
    const int star = s.planets.u8(v.planet, kPlanetStar);
    for (int k = 0; k < kStarNameSize && s.stars.u8(star, k) != 0; ++k) {
        v.star += static_cast<char>(s.stars.u8(star, k));
    }
    v.place = 0;
    for (int k = 0; k < kStarOrbitCount; ++k) {
        const int planet = s.stars.i16(star, kStarOrbits + 2 * k);
        v.place += planet >= 0 ? 1 : 0;
        if (planet == v.planet) {
            break;
        }
    }
    for (int b = 1; b <= kBuildingLast; ++b) {
        v.buildings += s.colonies.u8(c, kColonyBuildings + b) != 0 ? 1 : 0;
    }
    for (const int b : kShieldsBestFirst) {
        if (s.colonies.u8(c, kColonyBuildings + b) != 0) {
            v.shield = b;
            break;
        }
    }
    v.population = s.colonies.u8(c, kColonyPopulation);
    v.colonist_job = static_cast<int>((s.colonies.u32(c, kColonyPops) >> 7) & 3U);
    v.defender = troops(s, s.colonies.i8(c, 0), choice.defenders);
    v.attacker = troops(s, choice.attacker, choice.attackers);
    v.bombs = choice.bombs;
    if (record != nullptr) {
        const auto word = [record](std::size_t at) {
            return static_cast<int>(
                static_cast<std::int16_t>(static_cast<std::uint16_t>((*record).at(at) | ((*record).at(at + 1) << 8))));
        };
        v.defender.counts[1] -= word(8);
        v.defender.counts[0] -= word(0xA);
        v.biological = word(6) > 0;
    }
    v.mind_pick = s.players.u8(choice.attacker, kPlayerMindPick) != 0;
    v.mind_control = choice.mind_control;
    v.converter = choice.converter;
    return v;
}

// The buttons in the box's order, depending on whether bombs are falling.
ColonyPopupButtons colony_popup_buttons(const ColonyPopupView& v, const BombingState* bombing) {
    ColonyPopupButtons out;
    const auto add = [&out](bool present, ColonyPopupButton b) {
        if (present) {
            out.list.at(static_cast<std::size_t>(out.count++)) = b;
        }
    };
    const bool people = v.population > 0;
    add(true, ColonyPopupButton::cancel);
    if (bombing == nullptr) {
        add(people && v.bombs >= 0, ColonyPopupButton::bomb);
    } else {
        add(people && *bombing == BombingState::halted, ColonyPopupButton::bomb);
        add(people && v.bombs > 0 && *bombing == BombingState::falling, ColonyPopupButton::halt);
        add(people && v.bombs > 0 && (*bombing == BombingState::falling || *bombing == BombingState::halted),
            ColonyPopupButton::drop_all);
    }
    add(people && v.attacker.counts[1] > 0, ColonyPopupButton::invade);
    add(people && v.mind_pick, ColonyPopupButton::mind_control);
    add(people && v.converter, ColonyPopupButton::destroy);
    return out;
}

}  // namespace openmoo2::sim
