// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The data of the ship window. The original's loader for it (0x4CB1E) is a sibling of the battle's (0x4954A): the
// differences are the shield points of a damaged shield, the speed with a damaged drive and the damage as it is stored.
#include "openmoo2/sim/ship_window.hpp"

#include <algorithm>
#include <optional>
#include <utility>

#include "command_support.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/battles.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/fleet_details.hpp"
#include "openmoo2/sim/ship_design.hpp"
#include "openmoo2/sim/tactical_campaign.hpp"

namespace openmoo2::sim {
namespace {

// Offsets in the combat, player, leader and ship records.
constexpr int kNoColour = 8;    // the ship was not built by an empire
constexpr int kPicture = 0xC4;  // combat record
constexpr int kPlRace = 0x25, kPlColour = 0x26, kPlFast = 0x8BC;
constexpr int kLdPortrait = 0x31;
constexpr int kShKind = 0x11, kShLeader = 0x74, kShStructureDamage = 0x7D;
constexpr int kShPicture = 0x5C;
constexpr int kTripleArmour = 14, kFasterSpecial = 2;
constexpr int kSmallestBase = 6;  // the hull row of a base when the colony has none

// Rule table cell with the row clamped, a special's bit, and whether it works.
template <typename Matrix>
int cell(const Matrix& matrix, int row, int column) {
    const int last = static_cast<int>(matrix.size()) - 1;
    return static_cast<int>(
        matrix[static_cast<std::size_t>(std::clamp(row, 0, last))][static_cast<std::size_t>(column)]);
}

bool bit(const RecordTable& t, int offset, int n) {
    return ((t.u8(0, offset + (n >> 3)) >> (n & 7)) & 1) != 0;
}
bool works(const RecordTable& t, int special) {
    return bit(t, sf::specials, special) && !bit(t, sf::damaged_specials, special);
}

// The hull row with the hit points of the record: a ship's class, or the kind of an orbital base (`station`).
int hull_row(const EmpireLayout& lay, const RecordTable& r, std::optional<int> station) {
    if (!station) {
        return r.u8(0, sf::hull_class);
    }
    return lay.is(SpecialOwner::invaders, r.u8(0, sf::owner)) ? 8 : *station;
}

// The window's values from a combat record; `station` is set for an orbital base, or what counts as one.
void fill(ShipWindowView& v, const RecordTable& players, const RecordTable& leaders, const DesignRules& design,
          const CombatRules& combat, std::optional<int> station) {
    const RecordTable& r = v.record;
    const EmpireLayout& lay = layout_of(players);
    v.layout = lay;
    const int owner = r.u8(0, sf::owner);
    const bool empire = !lay.special(owner) && owner < players.count();
    v.picture = r.i16(0, kPicture);
    const int builder = r.u8(0, sf::original_owner);  // its pictures; the palette has the owner's colours
    v.colour =
        !lay.special(builder) && builder < players.count() ? colour_picture(players.u8(builder, kPlColour)) : kNoColour;
    v.race_picture = players.u8(empire ? owner : 0, kPlRace);
    const int leader = r.i16(0, sf::leader);
    v.officer_portrait = leader >= 0 && leader < leaders.count() ? leaders.u8(leader, kLdPortrait) : -1;
    constexpr int kParsecs = 25, kAttack = 7, kHits = 2, kArmourPercent = 1, kWeaponKind = 1;
    v.drive_parsecs = cell(design.drive, r.u8(0, sf::drive), kParsecs);
    v.computer_attack = cell(design.computer, r.u8(0, sf::computer), kAttack);
    const int hull = cell(design.hull, hull_row(lay, r, station), kHits);
    v.full_armour = static_cast<int>(
        within16(design.stop_sums, hull + cell(design.armour, r.u8(0, sf::armour_type), kArmourPercent) * hull / 100));
    if (bit(r, sf::specials, kTripleArmour)) {
        v.full_armour = static_cast<int>(within16(design.stop_sums, v.full_armour * 3));
    }
    for (int k = 0; k < static_cast<int>(v.weapon_kind.size()); ++k) {
        const int id = r.i16(0, sf::weapon(k, sf::w_id));
        v.weapon_kind[static_cast<std::size_t>(k)] = cell(design.weapon, id, kWeaponKind);
        v.weapon_reload[static_cast<std::size_t>(k)] = combat.weapon(id).reload & 0xFF;
    }
}

// 0x5794B: with Tactical Combat off a ship always has the best equipment its owner knows.
RecordTable refitted_ships(const TurnState& ts, const TurnRules& rules, int ship) {
    DesignState ds;
    ds.players = ts.players;
    ds.ships = ts.ships;
    ds.num_ships = ts.num_ships;
    ds.num_players = ts.num_players;
    ds.tactical_off = 1;
    ShipDesign(rules.design, ds).update_strategic_ship(ship);
    return ds.ships;
}

// The shield points and the combat speed fall with the system's damage (0x4CB1E).
void fill_damaged_values(RecordTable& r, const CombatRules& rules, bool fast_owner) {
    const int shield_max = r.i16(0, sf::shield_hp_max);
    if (r.u8(0, sf::shield_type) != 0 && shield_max > 0) {
        const int shield = (r.i16(0, sf::shield_hp) * r.i16(0, sf::shield_max) + shield_max - 1) / shield_max;
        r.w16(0, sf::shield_max, shield);
    }
    const int drive = r.i16(0, sf::drive_max);
    const int stop = drive * 2 / 3;  // at a third of damage the drive gives out
    int speed = r.u8(0, sf::base_speed) + (works(r, kFasterSpecial) ? rules.speed_bonus[2] : 0);
    if (drive > stop) {
        speed = std::max(speed * (r.i16(0, sf::drive_hp) - stop) / (drive - stop), 0);
    }
    speed += fast_owner ? rules.speed_bonus[3] : 0;
    r.w16(0, sf::speed, speed > 0 ? std::max(speed, rules.minimum_speed[0]) : speed);
}

}  // namespace

// A ship of the galaxy: its battle record is built as for a fight; the ship table is put back afterwards.
ShipWindowView campaign_ship_window(TurnState& ts, const TurnRules& rules, int ship) {
    OPENMOO2_LOG_TRACE("sim", "ship window of ship {}", ship);
    ShipWindowView v;
    if (ship < 0 || ship >= ts.num_ships || ship >= ts.ships.count()) {
        return v;
    }
    v.campaign_ship = ship;
    const RecordTable kept = ts.ships;
    if (ts.options.tactical_combat_off != 0) {
        ts.ships = refitted_ships(ts, rules, ship);
    }
    TacticalCampaign campaign;
    campaign.combat = &rules.combat;
    campaign.tactical = &rules.tactical;
    campaign.design = &rules.design;
    campaign.setup = &rules.tactical_setup;
    campaign.num_stars = ts.num_stars;
    campaign.num_players = ts.num_players;
    campaign.tactical_off = ts.options.tactical_combat_off;
    {
        const cmd::EconomyLoan loan(ts);
        v.record = campaign_ship_record(ts.economy_shell, ship, campaign);
    }
    RecordTable& r = v.record;
    if (ts.ships.u8(ship, kShKind) != 0) {
        for (int k = 0; k < 8; ++k) {
            r.w16(0, sf::weapon(k, sf::w_id), 0);
        }
    }
    r.w16(0, sf::structure_damage, ts.ships.i16(ship, kShStructureDamage));
    r.w16(0, sf::leader, ts.ships.i16(ship, kShLeader));
    constexpr int kLargestHull = 5, kLargestPicture = 0x2B;
    r.w16(0, kPicture, r.u8(0, sf::hull_class) == kLargestHull ? kLargestPicture : ts.ships.i8(ship, kShPicture));
    const int owner = r.u8(0, sf::owner);
    fill_damaged_values(r, rules.combat, !layout_of(ts.players).special(owner) && ts.players.u8(owner, kPlFast) != 0);
    // The original uses the fleet panel's undamaged defence. With modded ship speed, use the displayed speed.
    const bool own_speed = rules.combat.speed_bonus[2] != battle_rule_defaults::speed_bonus.values[2] ||
                           rules.combat.speed_bonus[3] != battle_rule_defaults::speed_bonus.values[3] ||
                           rules.combat.minimum_speed != battle_rule_defaults::minimum_speed.values;
    const ShipDetails d =
        ship_details(ts, rules, ship, own_speed ? std::optional<int>{r.i16(0, sf::speed)} : std::nullopt);
    r.w16(0, sf::beam_attack, d.attack);
    r.w16(0, sf::beam_defence, d.defence);
    r.w16(0, sf::missile_defence, d.evasion);
    // A ship without a drive has no window in the original: a division by its drive points ends the program there
    // (0x4CF97). Its armour is the one of its own hull; only what no empire has built stays as it was.
    const bool built_by_nobody = r.u8(0, sf::drive) == 0 && layout_of(ts.players).special(r.u8(0, sf::original_owner));
    fill(v, ts.players, ts.leaders, rules.design, rules.combat, built_by_nobody ? std::optional{6} : std::nullopt);
    // The original prints the drive's number alone (seen 2026-12-26), a trip has the trait's parsecs, too (#1081).
    if (rules.combat.fix_ship_numbers && !layout_of(ts.players).special(owner) && ts.players.u8(owner, kPlFast) != 0) {
        v.drive_parsecs += rules.movement.fast_ships_bonus;
    }
    if (rules.combat.fix_ship_numbers && ts.options.tactical_combat_off != 0) {
        // A battle without Tactical Combat keeps all damage in one word and counts it against points of its own table:
        // hull classes 1 and 5 with better armour have more of them there than here, so a living ship could stand below
        // zero. The original takes the damage off the structure alone. The window shows the share that is left of the
        // ship's own points, the armour first, and at least one point while the ship is there.
        const ShipHits hits = ship_hits(ts, rules, ship);
        const int armour = r.i16(0, sf::armour);
        const int own = armour + r.i16(0, sf::structure_max);
        if (hits.max > 0 && hits.left < hits.max) {
            const std::int64_t share = std::int64_t{own} * std::max(hits.left, 0);
            const int left = std::max(static_cast<int>((share + hits.max - 1) / hits.max), 1);
            r.w16(0, sf::armour, std::max(armour - (own - left), 0));
            r.w16(0, sf::structure_damage, std::max(own - left - armour, 0));
        } else {
            r.w16(0, sf::structure_damage, 0);
        }
    }
    ts.ships = kept;
    return v;
}

// The fighting colony's people, troops and defences.
PlanetGarrison planet_garrison(const TacticalState& state) {
    constexpr int kPopulation = 0x0A, kInfantry = 0x130, kTanks = 0x132, kBuildings = 0x136;
    constexpr std::array kDefences{0x1A, 0x1B, 0x2F, 0x2A};  // in the order of the lines
    PlanetGarrison g;
    const CombatState& c = state.combat;
    if (c.colony_slot < 0 || c.colony_slot >= c.colony_tab.count()) {
        return g;
    }
    const auto& colonies = c.colony_tab;
    g.colony = true;
    g.population = colonies.u8(c.colony_slot, kPopulation);
    g.infantry = colonies.i16(c.colony_slot, kInfantry);
    g.tanks = colonies.i16(c.colony_slot, kTanks);
    for (const int building : kDefences) {
        if (colonies.u8(c.colony_slot, kBuildings + building) != 0) {
            g.defences.push_back(building);
        }
    }
    return g;
}

// The planet's structure in percent with the owner's best armour.
int planet_structure(const TacticalState& state, const CombatRules& combat, const DesignRules& design) {
    constexpr int kArmourPercent = 1;
    const TechLookups best(state.combat.players, design, combat);
    return 100 + cell(design.armour, best.armour(state.combat.ships.u8(0, sf::owner)), kArmourPercent);
}

// A ship of a running battle; index 0 is the planet, which adds the garrison and its best armour and shield.
ShipWindowView combat_ship_window(const TacticalState& state, const CombatRules& combat, const DesignRules& design,
                                  int index, int fast_ships_bonus) {
    ShipWindowView v;
    v.battle = true;
    const CombatState& c = state.combat;
    if (index < 0 || index >= c.count || index >= c.ships.count()) {
        return v;
    }
    for (int k = 0; k < kCombatShipRecord; ++k) {
        v.record.w8(0, k, c.ships.u8(index, k));
    }
    v.planet = index == 0;
    // The original takes every record without a drive for a base here too; the battle's switch says which one is.
    fill(v, c.players, c.leaders, design, combat,
         counts_as_base(c, index) ? std::optional{std::max(base_row(c), kSmallestBase)} : std::nullopt);
    const int ship_owner = v.record.u8(0, sf::owner);
    // The same parsecs as on the map (#1081): the trait's are flown, too.
    if (!v.planet && !counts_as_base(c, index) && combat.fix_ship_numbers &&
        !layout_of(c.players).special(ship_owner) && c.players.u8(ship_owner, kPlFast) != 0) {
        v.drive_parsecs += fast_ships_bonus;
    }
    if (v.planet) {
        v.garrison = planet_garrison(state);
        const int owner = v.record.u8(0, sf::owner);
        const TechLookups best(c.players, design, combat);
        v.best_armour_structure = planet_structure(state, combat, design);
        const int shield = best.shield(owner);
        // The owner's ship shield protects only the defences: without one the colony has the planet's shield alone.
        const bool useless = combat.fix_ship_numbers && v.garrison.defences.empty();
        v.best_shield = useless || layout_of(c.players).is(SpecialOwner::invaders, owner) ||
                                shield >= static_cast<int>(combat.shield_level.size())
                            ? 0
                            : static_cast<int>(combat.shield_level[static_cast<std::size_t>(shield)]);
    }
    // Loaded bays that are not full: the fighters aboard.
    constexpr int kFighters = 4;  // a weapon's kind
    for (std::size_t k = 0; k < v.bays.size(); ++k) {
        const int slot = static_cast<int>(k);
        const HangarLoad bays = hangar_load(c, index, slot);
        if (v.weapon_kind[k] == kFighters && c.ships.i16(index, sf::weapon(slot, sf::w_ammo)) > 0 && !bays.full()) {
            v.bays[k] = bays;
        }
    }
    return v;
}

}  // namespace openmoo2::sim
