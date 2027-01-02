// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The figures of the fleet screen's ship boxes: officer, beam values, hit points, weapons, range and speed.
#include "openmoo2/sim/fleet_details.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include "command_support.hpp"
#include "movement_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/ship_design.hpp"

namespace openmoo2::sim {
namespace {

// Offsets in the ship, player and leader records.
constexpr int kShHull = 0x10, kShShield = 0x12, kShComputer = 0x15, kShWeapons = 0x1C, kShSpeedByte = 0x60,
              kShCrew = 0x71, kShExperience = 0x72, kShDamagedSpecials = 0x76, kShStructDamage = 0x7B,
              kShArmourDamage = 0x7D;
constexpr int kPlayerAttack = 0x8A6, kPlayerDefence = 0x8A5, kPlayerEvasive = 0x8BC;
constexpr int kSpecials = 39;
// The specials with a say in a ship's beam values.
constexpr int kSpeedSpecial = 2, kTargetingSpecial = 5, kJammerStrong = 0x11, kJammerWeak = 0x12;
// The specials that let a ship evade missiles, with their percent.
constexpr std::array<std::pair<int, int>, 5> kEvasionSpecials{
    {{9, 70}, {kJammerStrong, 50}, {kJammerWeak, 25}, {0x15, 100}, {0x26, 130}}};
constexpr int kLeaderSkills = 0x2A;  // u32: bits 6, 7 the defence skill, 14, 15 the attack skill (single, double)
constexpr int kLeaderPortrait = 0x31;
constexpr int kLeaderName = 0, kLeaderNameLength = 15, kLeaderTitle = 0x0F, kLeaderTitleLength = 20;

// A table cell with the row held inside the table.
template <typename Matrix>
int cell(const Matrix& matrix, int row, int column) {
    const int last = static_cast<int>(matrix.size()) - 1;
    return matrix[static_cast<std::size_t>(std::clamp(row, 0, last))][static_cast<std::size_t>(column)];
}

// An officer's bonus by the two skill bits of a byte: 5 points per level, or 7.5 with the double skill.
int officer_bonus(const TurnState& ts, int officer, int skill_byte, int level) {
    const int bits = ts.leaders.u8(officer, kLeaderSkills + skill_byte);
    if ((bits & 0x40) != 0) {
        return 5 * (level + 1);
    }
    return (bits & 0x80) != 0 ? 15 * (level + 1) / 2 : 0;
}

// A name field of a leader record.
std::string leader_text(const RecordTable& leaders, int officer, int at, int length) {
    std::string out;
    for (int k = 0; k < length && leaders.u8(officer, at + k) != 0; ++k) {
        out.push_back(static_cast<char>(leaders.u8(officer, at + k)));
    }
    return out;
}

// The officer's level, by the economy rules on lent tables.
int leader_level(TurnState& ts, const TurnRules& rules, int officer) {
    const cmd::EconomyLoan loan(ts);
    return Economy(ts.economy_shell, rules.economy).officer_level(officer);
}

// A copy of the tables the design rules read.
DesignState design_state(const TurnState& ts) {
    DesignState ds;
    ds.players = ts.players;
    ds.ships = ts.ships;
    ds.num_ships = ts.num_ships;
    ds.num_players = ts.num_players;
    return ds;
}

// 0x702EA's two numbers: the hit points of an undamaged ship (structure and armour, or the strategic value with
// Tactical Combat off) and the ones this ship has left. `unmet`: with Tactical Combat off the original counts with the
// best armour the owner knows; of an owner nobody has met that would tell his technology, so the first one counts.
void fill_hits(FleetsShip& ship, const TurnState& ts, const TurnRules& rules, const ShipDesign& designs,
               bool unmet = false) {
    const int slot = ship.slot;
    if (slot >= ts.num_ships || ship.kind != 0) {
        return;
    }
    const int damage = ts.ships.u16(slot, kShArmourDamage);
    if (ts.options.tactical_combat_off != 0) {
        constexpr int kAutoHits = 8, kArmourPercent = 1, kFirstArmour = 1;
        const int hull_hits = cell(rules.design.hull, ts.ships.u8(slot, kShHull), kAutoHits);
        const int armour = unmet ? kFirstArmour : designs.look_armour(ts.ships.i8(slot, mov::kShOwner));
        ship.max_hits =
            hull_hits + (armour > 0 ? cell(rules.design.armour, armour, kArmourPercent) * hull_hits / 100 : 0);
        ship.hits = ship.max_hits - damage;
        return;
    }
    RecordTable design(kDesignRecord, 1);
    for (int k = 0; k < kDesignRecord; ++k) {
        design.w8(0, k, ts.ships.u8(slot, k));
    }
    ship.max_hits = static_cast<std::int32_t>(designs.design_structure(design, 0) + designs.ship_armour_hits(slot));
    ship.hits = ship.max_hits - damage - ts.ships.u16(slot, kShStructDamage);
}

// The owner of a ship is an empire that `viewer` has not met; -1 = nobody looks.
bool unmet_owner(const TurnState& ts, int slot, int viewer) {
    constexpr int kMet = 0x584;  // player byte per empire
    if (viewer < 0 || viewer >= ts.num_players || slot >= ts.num_ships) {
        return false;
    }
    const int owner = ts.ships.i8(slot, mov::kShOwner);
    return owner != viewer && layout_of(ts.players).empire(owner) && ts.players.u8_of(viewer, kMet, owner) == 0;
}

}  // namespace

ShipHits ship_hits(const TurnState& ts, const TurnRules& rules, int ship) {
    FleetsShip s;
    s.slot = static_cast<std::uint16_t>(ship);
    s.kind = 0;
    DesignState ds = design_state(ts);
    fill_hits(s, ts, rules, ShipDesign(rules.design, ds));
    return {.max = s.max_hits, .left = s.hits};
}

// Everything the detail box of one ship shows.
ShipDetails ship_details(TurnState& ts, const TurnRules& rules, int ship, std::optional<int> combat_speed) {
    const RecordTable& sh = ts.ships;
    const auto special = [&](int bit) { return mov::bit_test(sh, ship, mov::kShSpecials, bit) != 0; };
    const int owner = sh.i8(ship, mov::kShOwner);
    const bool empire = layout_of(ts.players).empire(owner);
    ShipDetails d;
    d.crew = static_cast<std::uint8_t>(std::min<int>(sh.u8(ship, kShCrew), 4));
    d.experience = static_cast<std::uint16_t>(sh.u16(ship, kShExperience));
    d.shield = static_cast<std::uint8_t>(sh.u8(ship, kShShield));

    const int officer = sh.i16(ship, mov::kShOfficer);
    int level = 0;
    if (officer >= 0 && officer < ts.leaders.count()) {
        level = std::clamp(leader_level(ts, rules, officer), 0, 5);
        d.officer = static_cast<std::int16_t>(officer);
        d.officer_portrait = static_cast<std::uint8_t>(ts.leaders.u8(officer, kLeaderPortrait));
        d.officer_level = static_cast<std::uint8_t>(level);
        d.officer_eta = static_cast<std::int8_t>(ts.leaders.i8(officer, mov::kLdTimer));
        d.officer_name = leader_text(ts.leaders, officer, kLeaderName, kLeaderNameLength);
        d.officer_title = leader_text(ts.leaders, officer, kLeaderTitle, kLeaderTitleLength);
    }

    // Attack, defence and missile evasion from computer, specials, crew, officer and race.
    constexpr int kComputerAttack = 7, kCrewAttack = 1, kCrewDefence = 2;
    d.attack = cell(rules.design.computer, sh.u8(ship, kShComputer), kComputerAttack) +
               (special(kTargetingSpecial) ? 50 : 0) + cell(rules.crew, d.crew, kCrewAttack);
    const int crew_defence = cell(rules.crew, d.crew, kCrewDefence);
    const bool fast = empire && ts.players.u8(owner, kPlayerEvasive) != 0;
    const int speed = sh.u8(ship, kShSpeedByte) + (special(kSpeedSpecial) ? rules.combat.speed_bonus[2] : 0) +
                      (fast ? rules.combat.speed_bonus[3] : 0);
    const int defence_speed = combat_speed.value_or(speed > 0 ? std::max(speed, rules.combat.minimum_speed[0]) : speed);
    d.defence = 5 * defence_speed + (special(kJammerStrong) ? 100 : 0) + (special(kJammerWeak) ? 50 : 0) + crew_defence;
    d.evasion = crew_defence / 2;
    for (const auto& [bit, percent] : kEvasionSpecials) {
        d.evasion += special(bit) ? percent : 0;
    }
    // A battle leaves out who is still on the way; the original's window counts him all the same.
    if (d.officer >= 0 && !(rules.combat.fix_ship_numbers && d.officer_eta != 0)) {
        d.evasion += officer_bonus(ts, officer, 0, level) / 2;
        d.attack += officer_bonus(ts, officer, 1, level);
        d.defence += officer_bonus(ts, officer, 0, level);
    }
    if (empire) {
        d.attack += ts.players.i8(owner, kPlayerAttack);
        // The battle takes the race's trait in full (Combat::defence_bonus), this window of the original half of it.
        d.evasion += ts.players.i8(owner, kPlayerDefence) / (rules.combat.fix_ship_numbers ? 1 : 2);
        d.defence += ts.players.i8(owner, kPlayerDefence);
    }

    // The weapon and special lists.
    for (int k = 0; k < 8; ++k) {
        const int at = kShWeapons + 8 * k;
        if (sh.i16(ship, at) < 0 || sh.u8(ship, at + 2) == 0) {
            break;  // the original's list ends at the first empty slot
        }
        d.weapons.push_back({.id = static_cast<std::uint8_t>(sh.u16(ship, at)),
                             .count = static_cast<std::uint8_t>(sh.u8(ship, at + 2)),
                             .arc = static_cast<std::uint8_t>(sh.u8(ship, at + 4))});
    }
    for (int bit = 0; bit < kSpecials; ++bit) {
        if (special(bit)) {
            d.specials.push_back({.id = static_cast<std::uint8_t>(bit),
                                  .damaged = mov::bit_test(sh, ship, kShDamagedSpecials, bit) != 0});
        }
    }

    // The trip word holds the star plus 500 (under way) or 1000 (ordered).
    const int trip = sh.i16(ship, mov::kShTrip);
    constexpr int kTripBase = 500, kOrderBase = 1000;
    if (trip >= kTripBase && trip <= kOrderBase + ts.num_stars) {
        const int star = trip >= kOrderBase ? trip - kOrderBase : trip - kTripBase;
        d.to_extra_star = star == ts.num_stars;
        d.destination = d.to_extra_star ? std::int16_t{-1} : static_cast<std::int16_t>(star);
    }
    OPENMOO2_LOG_TRACE("sim", "fleet details: ship {}: attack {}, defence {}, evasion {}, officer {}", ship, d.attack,
                       d.defence, d.evasion, d.officer);
    return d;
}

// Speed, range and command points of one ship.
ShipTravel ship_travel(TurnState& ts, const TurnRules& rules, int ship) {
    constexpr int kNewFlag = 0x80;  // built in this turn: not counted yet, as in the command summary
    ShipTravel out;
    const int owner = ts.ships.i8(ship, mov::kShOwner);
    if (owner < 0 || owner >= ts.num_players) {
        return out;
    }
    MovementState& m = ts.movement_shell;
    const auto lend = [&] {
        std::swap(m.players, ts.players);
        std::swap(m.ships, ts.ships);
        std::swap(m.leaders, ts.leaders);
    };
    lend();
    {
        const Movement mv(m, rules.movement, rules.leaders);
        out.navigator = static_cast<std::uint8_t>(mv.officer_bonus(ship));
        out.range = static_cast<std::uint16_t>(mv.ship_range(ship));
    }
    lend();
    out.speed = static_cast<std::uint8_t>(ts.players.u8(owner, mov::kPlSpeed));
    out.command = static_cast<std::uint8_t>(ts.ships.u8(ship, kNewFlag) != 0 ? 0 : ts.ships.u8(ship, kShHull) + 1);
    return out;
}

// The figures of the selected ships, or of all when none is: speed with the best navigator, shortest range.
std::optional<FleetFigures> fleet_figures(const std::vector<FleetsShip>& ships, const std::vector<bool>& selected) {
    const bool all = std::ranges::find(selected, true) == selected.end();
    std::optional<FleetFigures> out;
    int navigator = 0;
    for (std::size_t k = 0; k < ships.size(); ++k) {
        if ((!all && (k >= selected.size() || !selected[k])) || !ships[k].travel) {
            continue;
        }
        const ShipTravel& t = *ships[k].travel;
        if (!out) {
            out = FleetFigures{.speed = t.speed, .range = t.range, .command = 0};
        }
        navigator = std::max<int>(navigator, t.navigator);
        out->range = std::min<std::int32_t>(out->range, t.range);
        out->command += t.command;
    }
    if (out && out->speed > 0) {  // without a drive a navigator does not help
        out->speed += navigator;
    }
    return out;
}

// Hit points of the listed ships.
void fill_ship_hits(std::vector<FleetsShip>& ships, const TurnState& ts, const TurnRules& rules,
                    int unmet_hidden_from) {
    DesignState ds = design_state(ts);
    const ShipDesign designs(rules.design, ds);
    for (FleetsShip& ship : ships) {
        fill_hits(ship, ts, rules, designs, unmet_owner(ts, ship.slot, unmet_hidden_from));
    }
}

// Fills the whole view; details only for the viewer's ships.
void fill_fleet_details(FleetsView& view, TurnState& ts, const TurnRules& rules, bool unmet_hidden) {
    DesignState ds = design_state(ts);
    const ShipDesign designs(rules.design, ds);
    for (std::vector<FleetsShip>& fleet : view.ships) {
        for (FleetsShip& ship : fleet) {
            fill_hits(ship, ts, rules, designs, unmet_hidden && unmet_owner(ts, ship.slot, view.viewer));
            if (ship.owner == view.viewer && ship.slot < ts.num_ships) {
                ship.details = ship_details(ts, rules, ship.slot);
                ship.travel = ship_travel(ts, rules, ship.slot);
            }
        }
    }
    OPENMOO2_LOG_TRACE("sim", "fleet details: view of empire {} filled", view.viewer);
}

}  // namespace openmoo2::sim
