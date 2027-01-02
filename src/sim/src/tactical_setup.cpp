// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The set-up of a tactical battle from the campaign tables (docs/re/tactical-ai.md section 13): the combat routine
// 0x47939 up to its round loop with the ship loader 0x4954A, the internal space 0x36470, the special devices 0x4C9F6,
// the colony 0x4A9E9 / 0x4AA36 with the orbital bases 0x4BBD5, the defender's net 0x3868F, the ordnance 0x35F0A and
// the deployment 0x49043 / 0x48F49. Checked against the original routine run in the routine oracle
// (original/tools/oracle/tactical_setup_ref.py, tests/sim/tactical_setup_played_test.cpp).
#include <algorithm>
#include <cstring>
#include <string>

#include "leader_service.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/invaders.hpp"
#include "openmoo2/sim/minefield.hpp"
#include "openmoo2/sim/ship_design.hpp"
#include "openmoo2/sim/tactical_campaign.hpp"
#include "openmoo2/sim/watcom_qsort.hpp"
#include "rule_read.hpp"

namespace openmoo2::sim {

using namespace rule_read;

// The values of the set-up from the rule tables.
Expected<TacticalSetupRules, std::string> TacticalSetupRules::from_rule_file(const RuleFile& f) {
    TacticalSetupRules r;
    OPENMOO2_TRY(matrix(f, "combat.hull_internal", r.hull_internal, 0, 30000));
    OPENMOO2_TRY(matrix(f, "combat.home_ship", r.home_ship, 0, 30000));
    OPENMOO2_TRY(matrix(f, "combat.home_special", r.home_special, 0, 39));
    OPENMOO2_TRY(matrix(f, "combat.home_jammer", r.home_jammer, 0, 39));
    OPENMOO2_TRY(matrix(f, "combat.home_weapon", r.home_weapon, -1, 255));
    return r;
}

namespace {

// campaign ship record (0x81 bytes)
constexpr int kShHull = 0x10, kShKind = 0x11, kShShield = 0x12, kShDrive = 0x13, kShComputer = 0x15, kShArmour = 0x16,
              kShSpecials = 0x17, kShWeapons = 0x1C, kShPicture = 0x5C, kShFirstOwner = 0x5D, kShBaseSpeed = 0x60,
              kShOwner = 0x63, kShShieldDamage = 0x6E, kShDriveDamage = 0x6F, kShComputerDamage = 0x70, kShCrew = 0x71,
              kShLeader = 0x74, kShDamagedSpecials = 0x76, kShArmourDamage = 0x7B, kShStructureDamage = 0x7D;
// colony, star and player fields
constexpr int kCoOwner = 0, kCoPlanet = 2, kCoPopulation = 0xA, kCoBuildings = 0x136;
constexpr int kStX = 0xF, kStY = 0x11, kStNet = 0x3F, kStNebula = 0x6F;
constexpr int kPlTech = 0x117;
// combat record fields the set-up writes besides combat.hpp's
constexpr int kCampaignShip = 0x1E, kFacing = 0x23, kPicture = 0xC4, kSlotWorking = 0xB8, kWeaponHp = 0xCE,
              kWeaponUnitHp = 0xDE, kSpecialHp = 0xEE;
constexpr int kHomeLeader = 66;                           // the officer of the extra star's fortress
constexpr int kMaxRecords = 0x100C2 / kCombatShipRecord;  // the block the original allocates for the records

// colony buildings (+0x136 + id) the set-up reads
constexpr int kBStation6 = 40, kBStation7 = 8, kBStation8 = 41, kBBeams = 27, kBMissiles = 26, kBFighters = 47,
              kBExtraWeapon = 42, kBShieldA = 28, kBShieldB = 23, kBShieldC = 24;

// Bit n of the bit field at byte `off` of record i.
bool bit_of(const RecordTable& t, int i, int off, int n) {
    return ((t.u8(i, off + (n >> 3)) >> (n & 7)) & 1) != 0;
}
// The first `count` records of `t` (the records of a battle).
RecordTable first_records(const RecordTable& t, int count) {
    RecordTable out(t.record_size(), count);
    const auto n = static_cast<std::size_t>(count) * static_cast<std::size_t>(t.record_size());
    std::copy_n(t.bytes().begin(), std::min(n, t.bytes().size()), out.bytes().begin());
    return out;
}
void set_bit(RecordTable& t, int i, int off, int n) {
    t.w8(i, off + (n >> 3), t.u8(i, off + (n >> 3)) | (1 << (n & 7)));
}
int slot_field(int k, int field) {
    return sf::weapon(k, field);
}

// One battle's set-up: reads the campaign tables, fills `out` with the records, the grid positions and the state.
class Setup {
public:
    Setup(const EconomyState& tables, const BattleFight& fight, const TacticalCampaign& c,
          const TacticalCampaignEnv& env, TacticalSetup& out)
        : t_(tables),
          f_(fight),
          c_(c),
          env_(env),
          out_(out),
          s_(out.state),
          cs_(out.state.combat),
          tech_(tables.players, *c.design, *c.combat) {
        design_.players = tables.players;
        design_.ships = tables.ships;
        design_.num_ships = tables.num_ships;
        design_.num_players = c.num_players;
        design_.tactical_off = c.tactical_off;
    }

    void run();
    void bombard(EconomyState& tables, BombRecord& rec);
    [[nodiscard]] RecordTable one_ship(int ship);

private:
    [[nodiscard]] RecordTable& R() { return cs_.ships; }
    [[nodiscard]] const DesignRules& dr() const { return *c_.design; }
    [[nodiscard]] int wkind(int w) const {
        return w >= 0 && w < kDesignWeapons ? dr().weapon[static_cast<std::size_t>(w)][1] : 0;
    }
    [[nodiscard]] int wtech(int w) const {
        return w >= 0 && w < kDesignWeapons ? dr().weapon[static_cast<std::size_t>(w)][0] : 0;
    }
    [[nodiscard]] int wmask(int w) const {
        return w >= 0 && w < kDesignWeapons ? dr().weapon_flags[static_cast<std::size_t>(w)][2] : 0;
    }
    [[nodiscard]] int mod_level(int k) const { return dr().weapon_mod[static_cast<std::size_t>(k)][0]; }
    [[nodiscard]] bool knows(int p, int col) const {
        return layout_of(t_.players).empire(p) && t_.players.u8(p, col) == 3;
    }
    [[nodiscard]] int has_special(int i, int sp) const {
        return bit_of(cs_.ships, i, sf::specials, sp) && !bit_of(cs_.ships, i, sf::damaged_specials, sp) ? 1 : 0;
    }
    [[nodiscard]] int best_missile_nt(int o) const;
    [[nodiscard]] int ship_structure(int ship) const;
    [[nodiscard]] int best_point_defence(int p) const;
    void load_ship(int ship, int slot);
    void internal_space(int slot);
    void special_devices(int slot);
    void load_colony(int colony, bool with_base);
    void load_base(int kind);
    void load_home_ship(int row);
    void add_home_fighters(int i, int row, int slot);
    void load_home();
    void take_tables();
    // The battle's star lies in a nebula: by the pictures as 1.31 asks (its star marks say the same), or by the mark.
    [[nodiscard]] bool star_in_nebula() const {
        return env_.nebula_by_star_mark ? t_.stars.u8(f_.star, kStNebula) != 0
                                        : env_.in_nebula(t_.stars.i16(f_.star, kStX), t_.stars.i16(f_.star, kStY));
    }
    [[nodiscard]] int hull_order(int a, int b) const;
    void ordnance_values();
    [[nodiscard]] int apply_net();
    void deploy();
    void sort_records();
    void place_ships(bool own_row);
    [[nodiscard]] bool can_deploy(int x, int y, int fixed) const;
    [[nodiscard]] static int size_in_cells(int hull) { return hull == 0 ? 1 : hull < 3 ? 2 : hull < 6 ? 3 : 0; }

    const EconomyState& t_;
    const BattleFight& f_;
    const TacticalCampaign& c_;
    const TacticalCampaignEnv& env_;
    TacticalSetup& out_;
    TacticalState& s_;
    CombatState& cs_;
    TechLookups tech_;
    mutable DesignState design_{};  // the design routines' view of the tables (read only here)
};

// The best non-torpedo missile of side o (monsters and the invaders have a fixed one).
int Setup::best_missile_nt(int o) const {
    if (layout_of(t_.players).special(o)) {
        switch (layout_of(t_.players).special_kind(o)) {
            case SpecialOwner::invaders:
            case SpecialOwner::monster_1:
            case SpecialOwner::monster_2:
            case SpecialOwner::monster_4:
            case SpecialOwner::monster_5:
                return 0x11;
            case SpecialOwner::guardian:
                return 0x14;
            case SpecialOwner::monster_3:
                return 0x28;
            default:
                return 0xE;
        }
    }
    int best = 0xE;
    int top = 0;
    for (int k = 0; k < 40; ++k) {
        const auto& w = dr().weapon[static_cast<std::size_t>(k)];
        if (knows(o, kPlTech + w[0]) && w[1] == 1 && top < s16(w[5])) {
            best = k;
            top = s16(w[5]);
        }
    }
    return best;
}

// 0x58387: the structure of an empire's ship is that of its design; the monsters have fixed values (guard / roaming).
int Setup::ship_structure(int ship) const {
    const EmpireLayout& lay = layout_of(t_.players);
    const RecordTable& sh = cs_.ship_tab;
    const int owner = sh.i8(ship, kShOwner);
    if (!layout_of(t_.players).from_monsters(owner)) {
        RecordTable d(kDesignRecord, 1);
        for (int k = 0; k < kDesignRecord; ++k) {
            d.w8(0, k, sh.u8(ship, k));
        }
        const ShipDesign sd(dr(), design_);
        return static_cast<int>(sd.design_structure(d, c_.tactical_off) & 0xFFFF);
    }
    static constexpr std::array<std::array<int, 2>, 5> kMonster = {
        {{400, 750}, {500, 2500}, {500, 2500}, {300, 1000}, {500, 1500}}};
    if (lay.monster(owner)) {
        return kMonster[static_cast<std::size_t>(lay.monster_kind(owner))][sh.u8(ship, kShDrive) != 0 ? 1 : 0];
    }
    return ship * kShipRecord;  // the caller's register (no such side in a battle)
}

// The point defence weapon of the side: the strongest beam it knows with the bit for it (the fighters' weapon).
int Setup::best_point_defence(int p) const {
    if (layout_of(t_.players).special(p)) {
        return 4;
    }
    const ShipDesign sd(dr(), design_);
    int best = 3;
    int top = 0;
    for (int k = 0; k < 40; ++k) {
        const auto& w = dr().weapon[static_cast<std::size_t>(k)];
        if (knows(p, kPlTech + w[0]) && (dr().weapon_flags[static_cast<std::size_t>(k)][2] & 4) != 0 && w[1] == 0 &&
            mod_level(2) <= s16(sd.mini_level(p, w[0])) && top < s16(w[5])) {
            best = k;
            top = s16(w[5]);
        }
    }
    return best;
}

// 0x36470: the hit points of the internal systems by hull class, the weapons (one space unit per 10) and specials.
void Setup::internal_space(int i) {
    RecordTable& S = R();
    const int hull = S.u8(i, sf::hull_class);
    const auto& hi = c_.setup->hull_internal[static_cast<std::size_t>(std::min(hull, 8))];
    S.w16(i, sf::drive_max, S.u8(i, sf::drive) == 0 ? 0 : hi[1]);
    if (bit_of(S, i, sf::specials, 0x1B) && !bit_of(S, i, sf::damaged_specials, 0x1B)) {
        S.w16(i, sf::drive_max, kept16(dr().stop_sums, S.i16(i, sf::drive_max) * 3));
    }
    S.w16(i, sf::computer_max, hi[0]);
    for (int k = 0; k < 8; ++k) {
        const int w = S.i16(i, slot_field(k, sf::w_id));
        if (w < 1) {
            S.w16(i, kWeaponUnitHp + 2 * k, 0);
            S.w16(i, kWeaponHp + 2 * k, 0);
            continue;
        }
        const ShipDesign sd(dr(), design_);
        const int rack = S.i16(i, slot_field(k, sf::w_ammo));
        const int space = s16(
            sd.weapon_space_no_mini(w, S.u8(i, slot_field(k, sf::w_arc)), rack, S.i16(i, slot_field(k, sf::w_mods))));
        const int per = space / 10 < 2 ? 1 : s16(space / 10);
        S.w16(i, kWeaponUnitHp + 2 * k, per);
        S.w16(i, kWeaponHp + 2 * k, kept16(dr().stop_sums, S.u8(i, slot_field(k, sf::w_count)) * per));
        if (wkind(w) == 1) {
            // The rack identifier determined the internal space. The battle now keeps the loaded shot count.
            S.w16(i, slot_field(k, sf::w_ammo), dr().shots_for_rack(rack));
        }
    }
    for (int k = 0; k < 8; ++k) {
        S.w16(i, kSpecialHp + 2 * k, 0);
    }
    int n = 0;
    for (int sp = 0; sp < 0x27 && n < 8; ++sp) {
        if (!bit_of(S, i, sf::specials, sp) || bit_of(S, i, sf::damaged_specials, sp)) {
            continue;
        }
        if (sp == 0x1B || sp == 0xB || sp == 4 || sp == 0xE || sp == 0x18) {
            S.w16(i, kSpecialHp + 2 * n, 0);
        } else {
            // the special's space by hull class: classes 6..8 read on into the cost columns (the original's table)
            const auto& row = dr().special[static_cast<std::size_t>(sp)];
            const int col = 1 + std::min(hull, 11);
            const int v = row[static_cast<std::size_t>(col)] / 10;
            S.w16(i, kSpecialHp + 2 * n, v < 2 ? 1 : v);
        }
        ++n;
    }
    S.w16(i, sf::shield_hp_max, S.u8(i, sf::shield_type) == 0 ? 0 : hi[2]);
    for (int k = 0; k < 0x36; ++k) {
        S.w8(i, sf::drive_hp + k, S.u8(i, sf::drive_max + k));
    }
}

// 0x4C9F6
void Setup::special_devices(int i) {
    RecordTable& S = R();
    S.w8(i, sf::stasis_by, 0xFF);
    S.w8(i, sf::black_hole_by, 0xFF);
    S.w16(i, sf::absorbed_energy, 0);
    S.w8(i, sf::vortex_turns, 0);
    S.w8(i, sf::flag_48, 0);
    S.w8(i, sf::flag_49, 0);
    S.w16(i, sf::web_damage, 0);
    S.w8(i, sf::tractor_target, 0xFF);
    S.w8(i, sf::cloak_state + 1, 0);
    if (has_special(i, 6) != 0) {
        S.w8(i, sf::cloak_state, 1);
    } else if (has_special(i, 0x17) != 0) {
        S.w8(i, sf::cloak_state, 4);
        S.w8(i, sf::cloak_state + 1, 10);
    } else {
        S.w8(i, sf::cloak_state, 0);
    }
    if (has_special(i, 0x10) != 0) {
        for (int k = 0; k < 8; ++k) {
            if (wkind(S.i16(i, slot_field(k, sf::w_id))) == 0) {
                S.w8(i, slot_field(k, 10), 1);
            }
        }
    }
    if (has_special(i, 0xC) != 0) {
        for (int k = 0; k < 8; ++k) {
            if (wkind(S.i16(i, slot_field(k, sf::w_id))) == 1) {
                S.w8(i, slot_field(k, 10), 1);
            }
        }
    }
}

// 0x4954A
void Setup::load_ship(int ship, int i) {
    const EmpireLayout& lay = layout_of(t_.players);
    RecordTable& S = R();
    const RecordTable& sh = cs_.ship_tab;
    for (int k = 0; k < 0x1E; ++k) {  // the name, up to its end
        const int ch = sh.u8(ship, k);
        S.w8(i, k, ch);
        if (ch == 0) {
            break;
        }
    }
    const int owner = sh.u8(ship, kShOwner);
    S.w8(i, sf::owner, owner);
    S.w8(i, sf::original_owner, sh.u8(ship, kShFirstOwner));
    S.w16(i, kCampaignShip, ship);
    S.w8(i, sf::shield_type, sh.u8(ship, kShShield));
    S.w8(i, sf::computer, sh.u8(ship, kShComputer));
    S.w8(i, sf::drive, !lay.special(owner) ? sh.u8(ship, kShDrive) : tech_.drive(owner));
    S.w8(i, sf::base_speed, sh.u8(ship, kShBaseSpeed));
    S.w8(i, sf::removed, 0);
    S.w8(i, sf::hull_class, sh.u8(ship, kShHull));
    for (int k = 0; k < 5; ++k) {
        S.w8(i, sf::specials + k, sh.u8(ship, kShSpecials + k));
        S.w8(i, sf::damaged_specials + k, sh.u8(ship, kShDamagedSpecials + k));
    }
    for (int k = 0; k < 8; ++k) {
        const int src = kShWeapons + 8 * k;
        S.w16(i, slot_field(k, sf::w_id), sh.i16(ship, src));
        S.w8(i, slot_field(k, sf::w_count), sh.u8(ship, src + 3));
        S.w8(i, slot_field(k, sf::w_arc), sh.u8(ship, src + 4));
        S.w16(i, slot_field(k, sf::w_mods), sh.u16(ship, src + 5));
        S.w16(i, slot_field(k, sf::w_ammo), sh.u8(ship, src + 7));
        if (S.u8(i, slot_field(k, sf::w_arc)) == 0x10) {
            S.w8(i, slot_field(k, sf::w_arc), 0xF);
        }
        const int w = S.i16(i, slot_field(k, sf::w_id));
        S.w8(i, slot_field(k, sf::w_state), 1);
        S.w8(i, slot_field(k, sf::w_shots), S.u8(i, slot_field(k, sf::w_count)));
        const int kind = wkind(w);
        if (kind == 2) {
            S.w16(i, slot_field(k, sf::w_ammo), 0);
        } else if (kind != 1) {
            S.w16(i, slot_field(k, sf::w_ammo), c_.combat->weapon(w).reload & 0xFF);
        }
        if (w == kWeaponMissileKiller) {
            S.w16(i, slot_field(k, sf::w_ammo),
                  S.u16(i, slot_field(k, sf::w_ammo)) * S.u8(i, slot_field(k, sf::w_count)));
        }
        S.w8(i, slot_field(k, 10), 0);
    }
    for (int k = 0; k < 8; ++k) {
        S.w8(i, kSlotWorking + k, 1);
    }
    S.w8(i, sf::crew_level, sh.u8(ship, kShCrew));
    const int leader = sh.i16(ship, kShLeader);
    S.w16(i, sf::leader, leader < 0 || cs_.leaders.u8(leader, lf::unavailable) != 0 ? -1 : leader);
    if (sh.u8(ship, kShKind) == 0 && !lay.from_guardian(sh.i8(ship, kShOwner))) {
        const int hull = S.u8(i, sf::hull_class);
        S.w8(i, sf::marines, dr().hull[static_cast<std::size_t>(std::min(hull, 8))][3]);
        if (bit_of(S, i, sf::specials, 0x24) && !bit_of(S, i, sf::damaged_specials, 0x24)) {
            S.w8(i, sf::marines, S.u8(i, sf::marines) << 1);
        }
    } else {
        S.w8(i, sf::marines, 0xFF);
    }
    const int structure = s16(ship_structure(ship));
    S.w16(i, sf::structure_max, structure);
    const ShipDesign sd(dr(), design_);
    S.w16(i, sf::armour, s16(sd.ship_armour_hits(ship) - sh.i16(ship, kShArmourDamage)));
    S.w8(i, sf::armour_type, sh.u8(ship, kShArmour));
    S.w16(i, sf::structure_damage, sh.i16(ship, kShStructureDamage));
    if (structure < sh.i16(ship, kShStructureDamage)) {
        S.w16(i, sf::structure_damage, structure - 1);
    }
    if (S.u8(i, sf::hull_class) == 5 && !lay.special(owner)) {
        S.w16(i, kPicture, 0x2B);
    } else {
        S.w16(i, kPicture, sh.i8(ship, kShPicture));
    }
    S.w8(i, sf::retreating, 0);
    internal_space(i);
    S.w16(i, sf::shield_hp, s16((100 - sh.u8(ship, kShShieldDamage)) * S.i16(i, sf::shield_hp_max) / 100));
    S.w16(i, sf::drive_hp, s16((100 - sh.u8(ship, kShDriveDamage)) * S.i16(i, sf::drive_max) / 100));
    S.w16(i, sf::computer_hp, s16(S.i16(i, sf::computer_max) - sh.u8(ship, kShComputerDamage)));
    Combat cmb(cs_, *c_.combat);
    const int shield = cmb.shield_strength(i);
    S.w16(i, sf::shield_max, shield);
    for (int k = 0; k < 4; ++k) {
        S.w16(i, sf::shield_facing + 2 * k, S.i16(i, sf::shield_max));
    }
    if (lay.from_guardian(S.u8(i, sf::owner)) && S.u8(i, sf::drive) == 0) {
        switch (lay.special_kind(S.u8(i, sf::owner))) {
            case SpecialOwner::guardian:
            case SpecialOwner::monster_2:
                S.w8(i, sf::drive, 4);
                break;
            case SpecialOwner::monster_1:
            case SpecialOwner::monster_5:
                S.w8(i, sf::drive, 2);
                break;
            case SpecialOwner::monster_3:
            case SpecialOwner::monster_4:
                S.w8(i, sf::drive, 6);
                break;
            default:
                break;
        }
    }
    special_devices(i);
    OPENMOO2_LOG_DEBUG("sim", "setup: record {} = ship {} of empire {}, hull {}, structure {}, marines {}", i, ship,
                       owner, S.u8(i, sf::hull_class), structure, S.u8(i, sf::marines));
}

// 0x4AA36 (the planet slot alone) and 0x4A9E9 (with the orbital base 0x4BBD5)
void Setup::load_colony(int colony, bool with_base) {
    RecordTable& S = R();
    if (colony < 0) {
        const int nobody = layout_of(t_.players).code(SpecialOwner::invaders);
        S.w8(0, sf::owner, nobody);
        S.w8(0, sf::original_owner, nobody);
        // No colony: the planet slot is out of the battle.
        S.w16(0, kCampaignShip, -1);
        S.w8(0, sf::removed, 5);
        return;
    }
    const RecordTable& co = t_.colonies;
    const std::string name = env_.planet_name(co.i16(colony, kCoPlanet));
    for (std::size_t k = 0; k <= name.size() && k < 0x1E; ++k) {
        S.w8(0, static_cast<int>(k), k < name.size() ? static_cast<unsigned char>(name[k]) : 0);
    }
    const int owner = co.i8(colony, kCoOwner);
    const int def = cs_.defender_player;
    const auto building = [&co, colony](int id) { return co.u8(colony, kCoBuildings + id) != 0; };
    S.w16(0, kCampaignShip, -1);
    S.w8(0, sf::drive, 0);
    S.w16(0, sf::leader, -1);
    S.w8(0, sf::retreating, 0);
    S.w8(0, sf::owner, owner);
    S.w8(0, sf::original_owner, owner);
    int shield = 0;
    // The strongest planetary shield the colony has.
    if (building(kBShieldA)) {
        shield = c_.tactical->planet_shield[0];
        S.w8(0, sf::shield_type, kBShieldA);
    } else if (building(kBShieldB)) {
        shield = c_.tactical->planet_shield[1];
        S.w8(0, sf::shield_type, kBShieldB);
    } else if (building(kBShieldC)) {
        shield = c_.tactical->planet_shield[2];
        S.w8(0, sf::shield_type, kBShieldC);
    } else {
        S.w8(0, sf::shield_type, 0);
    }
    S.w16(0, sf::shield_max, shield);
    for (int k = 0; k < 4; ++k) {
        S.w16(0, sf::shield_facing + 2 * k, shield);
    }
    const int best_shield = tech_.shield(def);
    S.w16(0, sf::shield_facing,
          kept16(dr().stop_sums, S.i16(0, sf::shield_facing) +
                                     dr().shield[static_cast<std::size_t>(std::clamp(best_shield, 0, 5))][13]));
    S.w8(0, sf::computer, tech_.computer(owner));
    const int armour = tech_.armour(owner);
    S.w8(0, sf::hull_class, 5);
    S.w8(0, sf::removed, 0);
    S.w8(0, sf::armour_type, armour);
    for (int k = 0; k < 5; ++k) {
        S.w8(0, sf::specials + k, 0);
        S.w8(0, sf::damaged_specials + k, 0);
    }
    for (int k = 0; k < 8; ++k) {
        S.w16(0, slot_field(k, sf::w_id), 0);
    }
    // The planet slot's weapons from the defence buildings: beams with point defence, the extra
    // weapon, fighters, missiles.
    const ShipDesign sd(dr(), design_);
    int k = 0;
    const auto put = [&S](int slot, int w, int count, int mods, int ammo) {
        S.w8(0, slot_field(slot, sf::w_arc), 0xF);
        S.w16(0, slot_field(slot, sf::w_ammo), ammo);
        S.w8(0, slot_field(slot, sf::w_state), 1);
        S.w8(0, slot_field(slot, 10), 0);
        S.w16(0, slot_field(slot, sf::w_id), w);
        S.w8(0, slot_field(slot, sf::w_count), count);
        S.w8(0, slot_field(slot, sf::w_shots), count);
        S.w16(0, slot_field(slot, sf::w_mods), mods);
    };
    if (building(kBBeams)) {
        const int beam = tech_.beam(owner);
        const int lvl = s16(sd.mini_level(def, wtech(beam)));
        int mods = lvl >= mod_level(3) ? 10 : 2;
        if (lvl >= mod_level(4)) {
            mods |= 0x10;
        }
        if (lvl >= mod_level(6)) {
            mods |= 0x40;
        }
        if (lvl >= mod_level(5)) {
            mods |= 0x20;
        }
        mods = s16(mods & wmask(beam));
        const auto space = sd.weapon_space(def, beam, 1, 1, 1, mods);
        put(0, beam, static_cast<int>(0xE1 / space) & 0xFF, mods, -1);
        const int pd = sd.beam_favourite(owner);
        const int lvl2 = s16(sd.mini_level(def, wtech(pd)));
        int mods2 = lvl2 >= mod_level(4) ? 0x14 : 4;
        if (lvl2 >= mod_level(6)) {
            mods2 |= 0x40;
        }
        mods2 = s16(mods2 & wmask(pd));
        const auto space2 = sd.weapon_space(def, pd, 1, 1, 1, mods2);
        put(1, pd, static_cast<int>(0x4B / space2) & 0xFF, mods2, -1);
        k = 2;
    }
    if (building(kBExtraWeapon)) {
        put(k, 0x26, 1, 0, -1);
        ++k;
    }
    if (building(kBFighters)) {
        int w = 0x1F;
        int n = 5;
        if (knows(owner, 0x16A)) {
            w = 0x1D;
            n = 2;
        } else if (knows(owner, 0x136)) {
            w = 0x1E;
            n = 3;
        }
        for (int j = 0; j < 2; ++j) {
            put(k, w, n, 0, 1);
            ++k;
        }
    }
    if (building(kBMissiles)) {
        const int m = best_missile_nt(owner);
        const int lvl = s16(sd.mini_level(def, wtech(m)));
        int mods = lvl >= mod_level(12) ? 0x1000 : 0;
        if (lvl >= mod_level(11)) {
            mods |= 0x800;
        }
        const int n = s16(300 / sd.weapon_space(def, m, 1, 0x10, 5, mods));
        int count = n;
        int slots = 1;
        if (n >= 0xB) {
            count = n / 2;
            slots = 2;
        }
        mods |= 0x400;
        for (int j = 0; j < slots; ++j) {
            put(k, m, count & 0xFF, mods, wkind(m) == 1 ? 0x7D : 0);
            ++k;
        }
    }
    if (k > 0 && knows(def, 0x131)) {
        set_bit(S, 0, sf::specials, 5);
    }
    S.w16(0, sf::structure_max, 0);
    S.w8(0, sf::crew_level, 1);
    S.w16(0, sf::leader, -1);
    S.w8(0, sf::marines, 0);
    S.w16(0, sf::structure_damage, 0);
    S.w16(0, sf::speed, 0);
    internal_space(0);
    S.w16(0, sf::shield_hp_max, 0);
    S.w16(0, sf::shield_hp, 0);
    // The orbital base that orbits the colony, if any.
    int kind = -1;
    if (building(kBStation6)) {
        kind = 6;
    } else if (building(kBStation7)) {
        kind = 7;
    } else if (building(kBStation8)) {
        kind = 8;
    }
    OPENMOO2_LOG_DEBUG("sim", "setup: planet slot of colony {} (empire {}): shield {}, {} weapon slots, base kind {}",
                       colony, owner, shield, k, kind);
    if (kind != -1 && with_base) {
        load_base(kind);
        cs_.count = s16(cs_.count + 1);
    }
}

// 0x4BBD5: an orbital base of kind 6..8 at the next record
void Setup::load_base(int kind) {
    RecordTable& S = R();
    const int i = cs_.count;
    const int def = cs_.defender_player;
    S.w8(i, sf::computer, tech_.computer(def));
    const int armour = tech_.armour(def);
    S.w8(i, sf::armour_type, armour);
    const int bonus = dr().armour[static_cast<std::size_t>(std::clamp(armour, 0, 6))][1];
    const auto& hull = dr().hull[static_cast<std::size_t>(kind)];
    const std::string name = env_.base_name(kind);
    for (std::size_t k = 0; k <= name.size() && k < 0x1E; ++k) {
        S.w8(i, static_cast<int>(k), k < name.size() ? static_cast<unsigned char>(name[k]) : 0);
    }
    S.w16(i, sf::structure_max, c_.tactical->hull_tactical[static_cast<std::size_t>(kind)][0]);
    S.w16(i, sf::armour, kept16(dr().stop_sums, bonus * hull[2] / 100 + hull[2]));
    int space = s16(hull[1]);
    if (knows(def, 0x170)) {
        space = kept16(dr().stop_sums, space * 5 / 4);
    }
    const int half = s16(space / 2);
    const int rest = s16(space - half);
    S.w8(i, sf::hull_class, kind - 4);
    S.w16(i, kPicture, 0x22 + kind);
    S.w16(i, kCampaignShip, -1);
    S.w8(i, sf::drive, 0);
    S.w8(i, sf::owner, def);
    S.w8(i, sf::original_owner, def);
    S.w8(i, sf::shield_type, tech_.shield(def));
    S.w8(i, sf::removed, 0);
    for (int k = 0; k < 5; ++k) {
        S.w8(i, sf::specials + k, 0);
        S.w8(i, sf::damaged_specials + k, 0);
    }
    int n = 0;
    if (knows(def, 0x169)) {
        set_bit(S, i, sf::specials, 0xE);
        S.w16(i, sf::armour, kept16(dr().stop_sums, S.i16(i, sf::armour) * 3));
        n = 1;
    }
    // A device the base gets when the empire knows one of the technologies: up to 8, by special id.
    struct Device {
        int tech_a, tech_b, tech_c, bit;
    };
    static constexpr std::array<Device, 13> kDevices = {{{0x14F, 0, 0, 0x1B},
                                                         {0x1B8, 0, 0, 0x1E},
                                                         {0x168, 0, 0, 0xD},
                                                         {0x187, 0, 0, 0x14},
                                                         {0x1DE, 0x186, 0x150, 9},
                                                         {0x1DB, 0, 0, 0x25},
                                                         {0x1B6, 0, 0, 0x1D},
                                                         {0x131, 0, 0, 5},
                                                         {0x16C, 0, 0, 0xF},
                                                         {0x1C6, 0, 0, 0x20},
                                                         {0x118, 0, 0, 1},
                                                         {0x1AE, 0, 0, 0x19},
                                                         {0x1D5, 0, 0, 0x23}}};
    for (const Device& d : kDevices) {
        const bool known =
            knows(def, d.tech_a) || (d.tech_b != 0 && knows(def, d.tech_b)) || (d.tech_c != 0 && knows(def, d.tech_c));
        if (known && n < 8) {
            ++n;
            set_bit(S, i, sf::specials, d.bit);
        }
    }
    S.w16(i, sf::structure_max,
          kept16(dr().stop_sums,
                 S.i16(i, sf::structure_max) + kept16(dr().stop_sums, bonus * S.i16(i, sf::structure_max) / 100)));
    if (has_special(i, 0x1B) != 0) {
        S.w16(i, sf::structure_max, kept16(dr().stop_sums, S.i16(i, sf::structure_max) * 3));
    }
    for (int k = 0; k < 8 * 11; ++k) {
        S.w8(i, sf::weapon_base + k, 0);
    }
    const ShipDesign sd(dr(), design_);
    const auto put = [&S, i](int slot, int w, int mods, int ammo) {
        S.w16(i, slot_field(slot, sf::w_id), w);
        S.w8(i, slot_field(slot, sf::w_state), 1);
        S.w16(i, slot_field(slot, sf::w_ammo), ammo);
        S.w8(i, slot_field(slot, sf::w_arc), 0xF);
        S.w16(i, slot_field(slot, sf::w_mods), mods);
    };
    const auto count = [&S, i](int slot, int units) {
        S.w8(i, slot_field(slot, sf::w_count), units);
        S.w8(i, slot_field(slot, sf::w_shots), units);
    };
    // heavy beams
    const int beam = tech_.beam(def);
    put(0, beam, 2, -1);
    int c = s16((half >> 1) / sd.weapon_space(def, beam, 1, 0xF, 0, 2));
    count(0, std::clamp(c, 1, 99));
    // beams
    put(1, tech_.beam(def), 0, -1);
    c = s16((half / 4) / sd.weapon_space(def, beam, 1, 0xF, 0, 0));
    c = std::clamp(c, 1, 0xC6);
    int slot = 1;
    while (c >= 100) {
        count(slot, 99);
        put(slot + 1, tech_.beam(def), 0, -1);
        c -= 99;
        ++slot;
    }
    count(slot, c);
    ++slot;
    // point defence
    const int pd = sd.beam_favourite(def);
    put(slot, pd, 4, -1);
    c = s16((half / 4) / sd.weapon_space(def, pd, 1, 0xF, 0, 4));
    c = std::clamp(c, 1, 0xC6);
    while (c > 99) {
        count(slot, 99);
        put(slot + 1, sd.beam_favourite(def), 4, -1);
        c -= 99;
        ++slot;
    }
    count(slot, c);
    ++slot;
    // missiles
    const int m = best_missile_nt(def);
    const int lvl = s16(sd.mini_level(def, wtech(m)));
    int mods = lvl >= mod_level(12) ? 0x1000 : 0;
    if (lvl >= mod_level(11)) {
        mods |= 0x800;
    }
    mods |= 0x400;
    const int ammo = wkind(m) == 1 ? 0x14 : 0;
    put(slot, m, mods, ammo);
    c = s16(rest / sd.weapon_space(def, m, 1, 0xF, 0x14, 0));
    c = std::clamp(c, 1, 0x5A);
    while (c > 0x1E && slot < 8) {
        count(slot, 0x1E);
        ++slot;
        put(slot, m, mods, ammo);
        c -= 0x1E;
    }
    count(slot, std::min(c, 0x1E));
    for (int k = 0; k < 8; ++k) {
        S.w8(i, kSlotWorking + k, 1);
    }
    S.w8(i, sf::crew_level, 1);
    S.w16(i, sf::leader, -1);
    S.w16(i, sf::speed, 0);
    S.w16(i, sf::structure_damage, 0);
    S.w8(i, sf::retreating, 0);
    S.w8(i, sf::marines, dr().hull[static_cast<std::size_t>(kind)][3]);
    internal_space(i);
    if (S.u8(i, sf::shield_type) == 0) {
        S.w16(i, sf::shield_max, 0);
    } else {
        Combat cmb(cs_, *c_.combat);
        S.w16(i, sf::shield_max, cmb.shield_strength(i));
    }
    for (int k = 0; k < 4; ++k) {
        S.w16(i, sf::shield_facing + 2 * k, S.i16(i, sf::shield_max));
    }
    OPENMOO2_LOG_DEBUG("sim", "setup: orbital base of kind {} at record {}", kind, i);
}

// 0x4D10E (a ship of hull class 0..4) and 0x4D18E (row 5, the fortress): a record of the extra star's defence. The
// fixed equipment is in the rule tables; the harder the game, the better the jammer.
void Setup::load_home_ship(int row) {
    RecordTable& S = R();
    const int i = cs_.count;
    const auto r = static_cast<std::size_t>(row);
    const bool fortress = row == 5;
    const auto& values = c_.setup->home_ship[r];
    S.w8(i, sf::owner, cs_.defender_player);  // the invaders
    S.w8(i, sf::original_owner, cs_.defender_player);
    S.w16(i, kCampaignShip, -1);
    S.w8(i, sf::hull_class, fortress ? 4 : row);
    S.w16(i, kPicture, row);
    S.w8(i, sf::drive, fortress ? 0 : 5);
    S.w8(i, sf::computer, 5);
    S.w8(i, sf::armour_type, 6);
    S.w8(i, sf::crew_level, 3);
    const bool held =
        leader_reserved(t_.players, kHomeLeader) || (c_.story_map && leader_serves(t_.leaders, kHomeLeader));
    S.w16(i, sf::leader, fortress && !held ? kHomeLeader : -1);
    S.w8(i, sf::marines, values[0]);
    S.w16(i, sf::armour, values[1]);
    S.w16(i, sf::structure_max, values[2]);
    S.w8(i, sf::base_speed, values[3]);
    for (const std::int32_t special : c_.setup->home_special[r]) {
        if (special != 0) {
            set_bit(S, i, sf::specials, special);
        }
    }
    if (!fortress) {
        const int jammer = c_.setup->home_jammer[r][static_cast<std::size_t>(std::clamp(t_.difficulty, 0, 4))];
        if (jammer != 0) {
            set_bit(S, i, sf::specials, jammer);
        }
    }
    int slot = 0;
    for (const auto& w : c_.setup->home_weapon) {
        if (w[0] != row || slot >= 8) {
            continue;
        }
        S.w16(i, slot_field(slot, sf::w_id), w[1]);
        S.w8(i, slot_field(slot, sf::w_count), w[2]);
        S.w8(i, slot_field(slot, sf::w_shots), w[2]);
        S.w8(i, slot_field(slot, sf::w_arc), w[3]);
        S.w16(i, slot_field(slot, sf::w_mods), w[4]);
        S.w16(i, slot_field(slot, sf::w_ammo), w[5]);
        S.w8(i, slot_field(slot, sf::w_state), 1);
        ++slot;
    }
    if (c_.options.home_fighters && !fortress) {
        add_home_fighters(i, row, slot);
    }
    if (fortress) {
        for (int k = 0; k < 8; ++k) {
            S.w8(i, kSlotWorking + k, 1);
        }
    }
    internal_space(i);
    cs_.count = s16(cs_.count + 1);
}

// fix.invaders.home_fighters: the fighters the same class has when it attacks (invader_design), behind the weapons of
// the table, loaded as those of every other ship (load_ship). In 1.31 only the middle class has any. They come in
// addition to the bombs: the attack ship carries both in the same hull.
void Setup::add_home_fighters(int i, int row, int slot) {
    constexpr int kWeapons = 0x1C, kFighterKind = 4;
    RecordTable& S = R();
    const auto design = invader_design(layout_of(t_.players), row, t_.difficulty, {}, nullptr);
    for (std::size_t at = kWeapons; at < kWeapons + 64 && slot < 8; at += 8) {
        const int weapon = design.at(at);
        if (weapon == 0 || wkind(weapon) != kFighterKind) {
            continue;
        }
        S.w16(i, slot_field(slot, sf::w_id), weapon);
        S.w8(i, slot_field(slot, sf::w_count), design.at(at + 3));
        S.w8(i, slot_field(slot, sf::w_shots), design.at(at + 3));
        S.w8(i, slot_field(slot, sf::w_arc), design.at(at + 4));
        S.w16(i, slot_field(slot, sf::w_mods), design.at(at + 5));
        S.w16(i, slot_field(slot, sf::w_ammo), c_.combat->weapon(weapon).reload & 0xFF);
        S.w8(i, slot_field(slot, sf::w_state), 1);
        OPENMOO2_LOG_DEBUG("sim", "setup: home ship {} of class {} carries {} units of weapon {}", i, row,
                           design.at(at + 3), weapon);
        ++slot;
    }
}

// 0x4D141 and 0x4A8D3: the ships at the extra star (at least one of the largest class), the fortress and a planet slot
// without weapons or defences.
void Setup::load_home() {
    for (int hull = 0; hull < 5; ++hull) {
        const int n = c_.home_ships[static_cast<std::size_t>(hull)];
        for (int k = 0; k < (hull == 4 ? std::max(n, 1) : n) && cs_.count < kMaxRecords - 1; ++k) {
            load_home_ship(hull);
        }
    }
    load_home_ship(5);
    RecordTable& S = R();
    S.w16(0, kCampaignShip, -1);
    S.w16(0, sf::leader, -1);
    S.w8(0, sf::hull_class, 5);
    S.w8(0, sf::owner, cs_.defender_player);
    S.w8(0, sf::original_owner, cs_.defender_player);
    S.w8(0, sf::computer, 5);
    S.w8(0, sf::armour_type, 6);
    internal_space(0);
    OPENMOO2_LOG_TRACE("sim", "setup: {} records for the extra star's defence", cs_.count);
}

// 0x3868F with flag 0 (the tactical battle): every loaded record is hit with the chance of its hull class; a hit
// ship loses its shields and takes 20-point hits until rnd(401) + 149 points are spent or it is dead. 1 = every ship
// was destroyed.
int Setup::apply_net() {
    RecordTable& S = R();
    Combat cmb(cs_, *c_.combat);
    int all = 1;
    for (int i = 1; i < cs_.count; ++i) {
        const int chance = c_.combat->net_chance[static_cast<std::size_t>(std::min<int>(S.u8(i, sf::hull_class), 8))];
        if (static_cast<int>(cs_.rng.rnd(100)) > s16(chance)) {
            all = 0;
            continue;
        }
        for (int k = 0; k < 4; ++k) {
            S.w16(i, sf::shield_facing + 2 * k, 0);
        }
        int left = s16(static_cast<int>(cs_.rng.rnd(static_cast<std::uint32_t>(kMinefieldPlayed.range()))) +
                       kMinefieldPlayed.base());
        while (left > 0 && cmb.is_dead(i) == 0) {
            left = s16(left - kMinefieldBlow);
            (void)cmb.ship_damage(i, kMinefieldBlow, 0, 0, 0, 0, 0, 0);
        }
        if (cmb.is_dead(i) == 0) {
            all = 0;
            const int shield = cmb.shield_strength(i);
            for (int k = 0; k < 4; ++k) {
                S.w16(i, sf::shield_facing + 2 * k, shield);
            }
        } else {
            S.w8(i, sf::removed, 5);
        }
    }
    OPENMOO2_LOG_DEBUG("sim", "setup: defence net, all loaded ships destroyed: {}", all);
    return all;
}

// 0x48F49
bool Setup::can_deploy(int x, int y, int fixed) const {
    if (s_.combat.colony_slot < 0) {
        return true;
    }
    const RecordTable& S = cs_.ships;
    const int planet = t_.colonies.i16(s_.combat.colony_slot, kCoPlanet);
    static constexpr std::array<int, 5> kSize = {3, 4, 6, 7, 8};
    const int ps = t_.planets.u8(planet, 5);
    const int size = ps < 5 ? kSize[static_cast<std::size_t>(ps)] : 0;  // other sizes keep the caller's register
    bool ok = true;
    const int px = S.u8(0, sf::grid_x);
    const int py = S.u8(0, sf::grid_y);
    if (px <= x + 2 && x <= px + size && y <= size + py && py <= y + 2) {
        ok = false;
    }
    if (fixed >= 0) {
        const int fx = S.u8(fixed, sf::grid_x);
        const int fy = S.u8(fixed, sf::grid_y);
        if (fx <= x + 2 && x <= fx + 3 && y <= fy + 3 && fy <= y + 2) {
            ok = false;
        }
    }
    return ok;
}

// The records by hull class, the largest first; bases before them and the planet at the head.
void Setup::sort_records() {
    RecordTable& S = R();
    S.w8(0, sf::hull_class, 100);
    int kept = 0;
    bool any_fixed = false;
    const Combat combat(cs_, *c_.combat);
    for (int i = 1; i < cs_.count; ++i) {
        if (combat.is_base(i)) {
            kept = S.u8(i, sf::hull_class);
            any_fixed = true;
            S.w8(i, sf::hull_class, 99);
        }
    }
    // the records sorted by hull class, largest first (Watcom qsort over the whole block)
    std::vector<std::vector<std::uint8_t>> recs;
    for (int i = 0; i < cs_.count; ++i) {
        const auto* p = S.bytes().data() + static_cast<std::size_t>(i) * kCombatShipRecord;
        recs.emplace_back(p, p + kCombatShipRecord);
    }
    watcom_qsort(recs, [](const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
        const int x = a[sf::hull_class];
        const int y = b[sf::hull_class];
        return x == y ? 0 : (x < y ? 1 : -1);
    });
    for (int i = 0; i < cs_.count; ++i) {
        for (int k = 0; k < kCombatShipRecord; ++k) {
            S.w8(i, k, recs[static_cast<std::size_t>(i)][static_cast<std::size_t>(k)]);
        }
    }
    S.w8(0, sf::hull_class, 3);
    if (any_fixed) {
        for (int i = 1; i < cs_.count; ++i) {
            if (combat.is_base(i)) {
                S.w8(i, sf::hull_class, kept);
            }
        }
    }
}

// 0x49043
// Places the records: the attacker's and the defender's columns, largest hulls in the middle; bases by the planet.
void Setup::deploy() {
    sort_records();
    place_ships(false);
    const RecordTable& S = R();
    bool outside = false;
    for (int i = 1; i < cs_.count; ++i) {
        const int cells = size_in_cells(S.u8(i, sf::hull_class));
        outside =
            outside || S.u8(i, sf::grid_x) + cells > kTacticalGridW || S.u8(i, sf::grid_y) + cells > kTacticalGridH;
    }
    if (outside && c_.options.ships_on_the_map) {
        OPENMOO2_LOG_DEBUG("sim", "deploy: {} records, some outside the map, placed again", cs_.count);
        place_ships(true);
    }
}

// The places. `own_row`: a ship above the middle asks for its own row, so it also stands above the base and the planet,
// and the row below the middle is looked for again in a new column (fix.combat.ships_on_the_map).
void Setup::place_ships(bool own_row) {
    RecordTable& S = R();
    const int att = cs_.attacker_player;
    const bool near_side = att == c_.viewer || s_.network == 1;
    int a_col = near_side ? 0x19 : 0x37;
    int d_col = near_side ? 0x37 : 0x19;
    const int a_facing = near_side ? 0 : 8;
    const int d_facing = near_side ? 8 : 0;
    S.w8(0, sf::grid_x, near_side ? d_col + 10 : d_col - 0xF);
    int a_up = 0x22;  // the attacker's column fills downwards from row 0x22 and upwards
    int a_down = 0x22;
    int d_down = 0x22;
    int d_up = 0x22;
    S.w8(0, sf::grid_y, 0x22);
    const Combat combat(cs_, *c_.combat);
    // Ships alternate below and above the middle row; a full column moves one step away from the enemy.
    int fixed = -1;
    unsigned a_n = 0;
    unsigned d_n = 0;
    for (int i = 1; i < cs_.count; ++i) {
        if (combat.is_base(i)) {
            S.w8(i, sf::grid_x, d_col < 0x28 ? S.u8(0, sf::grid_x) + 0xB : S.u8(0, sf::grid_x) - 4);
            S.w8(i, sf::grid_y, S.u8(0, sf::grid_y) + 1);
            fixed = i;
            continue;
        }
        const int cells = size_in_cells(S.u8(i, sf::hull_class));
        int facing = 0;
        if (S.u8(i, sf::owner) == att) {
            if ((a_n & 1) != 0) {
                if (a_up < 4) {
                    a_col += (S.u8(i, sf::owner) == c_.viewer || s_.network != 0) ? -3 : 3;
                    a_up = 0x22;
                    a_down = 0x22;
                }
                a_up = s16(a_up - (cells + 1));
                S.w8(i, sf::grid_x, a_col);
                S.w8(i, sf::grid_y, a_up);
            } else {
                S.w8(i, sf::grid_x, a_col);
                S.w8(i, sf::grid_y, a_down);
                a_down = s16(a_down + cells + 1);
                if (a_down > 0x40) {
                    a_col += (att == c_.viewer || s_.network != 0) ? -3 : 3;
                    a_up = 0x22;
                    a_down = 0x22;
                }
            }
            ++a_n;
            facing = a_facing;
        } else {
            if ((d_n & 1) != 0) {
                do {
                    if (d_up < 4) {
                        d_col += (att == c_.viewer || s_.network != 0) ? 3 : -3;
                        d_up = 0x22;
                        d_down = 0x22;
                    }
                    d_up = s16(d_up - (cells + 1));
                    // Asked with the row of the next ship below, as the original does: a new column that begins with
                    // a ship above the middle then leaves no place inside the base for the one below.
                } while (!can_deploy(d_col, own_row ? d_up : d_down, fixed));
                while (own_row && !can_deploy(d_col, d_down, fixed)) {
                    ++d_down;
                }
                S.w8(i, sf::grid_x, d_col);
                S.w8(i, sf::grid_y, d_up);
            } else {
                S.w8(i, sf::grid_x, d_col);
                S.w8(i, sf::grid_y, d_down);
                do {
                    d_down = s16(d_down + cells + 1);
                    if (d_down > 0x40) {
                        d_col += (att == c_.viewer || s_.network != 0) ? 3 : -3;
                        d_up = 0x22;
                        d_down = 0x22;
                    }
                } while (!can_deploy(d_col, d_down, fixed));
            }
            ++d_n;
            facing = d_facing;
        }
        S.w8(i, kFacing, facing);
        OPENMOO2_LOG_TRACE("sim", "deploy: record {} at {},{} facing {}", i, S.u8(i, sf::grid_x), S.u8(i, sf::grid_y),
                           facing);
    }
}

// The campaign tables the battle works on (copies; the records start empty).
void Setup::take_tables() {
    cs_.fast_without_drive = c_.options.fast_without_drive;
    cs_.players = t_.players;
    cs_.leaders = t_.leaders;
    cs_.ship_tab = t_.ships;
    cs_.colony_tab = t_.colonies;
    s_.planets = t_.planets;
    cs_.rng = t_.rng;
    cs_.ships = RecordTable(kCombatShipRecord, kMaxRecords);
    cs_.num_stars = c_.num_stars;
    cs_.ship_damage_mode = c_.tactical_off;
    cs_.ground_level = t_.difficulty;
    s_.n_players = c_.num_players;
    s_.stardate = c_.stardate;
}

// One campaign ship as a battle record (for who wants to see a ship's battle values).
RecordTable Setup::one_ship(int ship) {
    take_tables();
    load_ship(ship, 0);
    return first_records(cs_.ships, 1);
}

// Larger hulls first.
int Setup::hull_order(int a, int b) const {
    const int x = t_.ships.u8(a, kShHull);
    const int y = t_.ships.u8(b, kShHull);
    return x == y ? 0 : (x < y ? 1 : -1);
}

// 0x35f0a: the ordnance percentages of both sides (100 + the best officer skill among their ships)
void Setup::ordnance_values() {
    TacticalBattle tb(s_, *c_.combat, *c_.tactical, c_.pictures, c_.options);
    Combat& cmb = tb.combat();
    const auto ordnance = [this, &cmb](int side) {
        int best = 0;
        for (int i = 0; i < cs_.count; ++i) {
            if (R().u8(i, sf::owner) == (side & 0xFFFF) && R().u8(i, sf::departed) == 0 &&
                R().u8(i, sf::removed) == 0 && R().i16(i, sf::leader) > -1) {
                best = std::max(best, s16(cmb.leader_skill_b(R().i16(i, sf::leader))));
            }
        }
        return best;
    };
    const int att = cs_.attacker_player;
    const int def = cs_.defender_player;
    cs_.set_ordnance(att, s16(ordnance(att) + 100));
    cs_.set_ordnance(def, s16(ordnance(def) + 100));
    OPENMOO2_LOG_TRACE("sim", "setup: ordnance side {}: {} percent, side {}: {} percent", att, cs_.ordnance_of(att),
                       def, cs_.ordnance_of(def));
}

// 0x42781: the fleet's records and the planet slot at cell (0, 0), ten volleys at the planet, the hits into the record.
// Defences the colony still has fall for good, also in the trial bombardment that only estimates the hits.
void Setup::bombard(EconomyState& tables, BombRecord& rec) {
    take_tables();
    s_.effects = 0;
    cs_.colony_slot = bombed_colony(rec);
    cs_.count = 1;
    cs_.attacker_player = t_.ships.i8(f_.fa.front(), kShOwner);
    cs_.defender_player = t_.colonies.i8(bombed_colony(rec), kCoOwner);
    // The original keeps the nebula word and the fighters' weapons of the last tactical battle here; this is the same
    // when that battle was fought at this star.
    cs_.nebula = star_in_nebula() ? 1 : 0;
    for (const int side : {cs_.attacker_player, cs_.defender_player}) {
        if (side >= 0 && !layout_of(t_.players).from_guardian(side)) {
            const int place = layout_of(t_.players).side_place(side);
            empire_entry(cs_.fighter_beam_weapon, place) = best_point_defence(side);
            empire_entry(cs_.fighter_bomb_weapon, place) = tech_.bomb(side);
        }
    }
    out_.attackers = f_.fa;
    watcom_qsort(out_.attackers, [this](int a, int b) { return hull_order(a, b); });
    for (const int ship : out_.attackers) {
        if (t_.ships.u8(ship, kShKind) != 0) {
            continue;
        }
        if (cs_.count >= kMaxRecords) {
            break;
        }
        load_ship(ship, cs_.count);
        R().w8(cs_.count, sf::grid_x, 0);
        R().w8(cs_.count, sf::grid_y, 0);
        cs_.count = s16(cs_.count + 1);
    }
    load_colony(bombed_colony(rec), false);  // an orbital base does not fight back
    ordnance_values();
    R().w8(0, sf::grid_x, 0);
    R().w8(0, sf::grid_y, 0);
    {
        TacticalBattle tb(s_, *c_.combat, *c_.tactical, c_.pictures, c_.options);
        for (int i = 0; i < cs_.count; ++i) {
            R().w16(i, sf::beam_attack, tb.combat().attack_bonus(i));
            R().w16(i, sf::beam_defence, tb.combat().defence_bonus(i, 0));
            R().w16(i, sf::missile_defence, tb.combat().defence_bonus(i, 1));
            special_devices(i);
        }
    }
    cs_.ships = first_records(cs_.ships, cs_.count);
    TacticalBattle tb(s_, *c_.combat, *c_.tactical, c_.pictures, c_.options);
    tb.bombard_planet();
    out_.unsupported = tb.unsupported();
    if (!out_.unsupported.empty()) {
        OPENMOO2_LOG_WARN("sim", "bombardment of colony {} stops: {}", bombed_colony(rec), out_.unsupported);
        return;
    }
    const int hits = cs_.ships.i16(0, sf::structure_max) / 100;
    rec[2] = static_cast<std::uint8_t>(s_.bomb_flag & 0xFF);
    rec[3] = static_cast<std::uint8_t>(hits & 0xFF);
    rec[4] = static_cast<std::uint8_t>((hits >> 8) & 0xFF);
    rec[5] = static_cast<std::uint8_t>(s_.bio_flag & 0xFF);
    rec[6] = static_cast<std::uint8_t>(s_.bio_count & 0xFF);
    rec[7] = static_cast<std::uint8_t>((s_.bio_count >> 8) & 0xFF);
    OPENMOO2_LOG_DEBUG("sim", "bombardment of colony {}: {} ships, {} bomb hits, {} biological hits",
                       bombed_colony(rec), cs_.count - 1, hits, s_.bio_count);
    tables.colonies = cs_.colony_tab;
    tables.rng = cs_.rng;
}

// The whole set-up of a battle between the fleets of `f_` (and the colony or the extra star).
void Setup::run() {
    const EmpireLayout& lay = layout_of(t_.players);
    const RecordTable& ships = t_.ships;
    take_tables();
    const bool home = f_.star == c_.num_stars;  // the extra star, defended by side 8
    if (f_.fa.empty()) {
        out_.unsupported = "a battle without attacking ships";
        OPENMOO2_LOG_WARN("sim", "battle at star {} not set up: {}", f_.star, out_.unsupported);
        return;
    }
    // The battle's words as the original leaves them at the start; the player's settings.
    s_.round = 0;
    s_.bio_hit = 0;
    s_.fire_word = -2;
    s_.view_x = 0;
    s_.view_y = 0;
    s_.moving = -1;
    s_.moved_word = 1;
    s_.grid_ships = 1;
    s_.fast_forward = 0;
    s_.fired = 0;
    s_.computer_off = 0;
    s_.effects = 1;
    s_.step_word = 0;
    s_.layer.fill(0);
    s_.ai_retreat = s16(f_.ai_retreat);
    s_.refuge = f_.refuge;
    s_.saved_cc = c_.settings.shields;
    s_.super_fast = c_.settings.speed;
    s_.impact_test = c_.settings.impact_warning;
    s_.network = 0;
    s_.initiative = c_.settings.initiative;
    cs_.colony_slot = s16(f_.colony);
    cs_.count = 1;
    cs_.attacker_player = ships.i8(f_.fa.front(), kShOwner);
    if (home) {
        cs_.defender_player = layout_of(t_.players).code(SpecialOwner::invaders);
    } else if (f_.colony == -1) {
        cs_.defender_player = f_.fd.empty() ? 0 : ships.i8(f_.fd.front(), kShOwner);
        if (f_.fd.empty()) {
            out_.unsupported = "a battle without a defender";
            OPENMOO2_LOG_WARN("sim", "battle at star {} not set up: {}", f_.star, out_.unsupported);
            return;
        }
    } else {
        out_.population = t_.colonies.u8(f_.colony, kCoPopulation);
        cs_.defender_player = t_.colonies.i8(f_.colony, kCoOwner);
    }
    OPENMOO2_LOG_DEBUG("sim", "battle set-up: star {}, colony {}, attacker {}, defender {}", f_.star, cs_.colony_slot,
                       cs_.attacker_player, cs_.defender_player);
    cs_.nebula = !home && star_in_nebula() ? 1 : 0;
    const auto by_hull = [this](int a, int b) { return hull_order(a, b); };
    std::vector<int>& fa = out_.attackers;
    fa = f_.fa;
    watcom_qsort(fa, by_hull);
    out_.defenders = f_.fd;
    // At most 99 warships a side take part.
    int n = 0;
    for (const int ship : fa) {
        if (ships.u8(ship, kShKind) != 0) {
            continue;
        }
        if (++n >= 100) {
            continue;
        }
        load_ship(ship, cs_.count);
        if (has_special(cs_.count, 0x17) == 0) {
            s_.fired = 1;
        }
        cs_.count = s16(cs_.count + 1);
    }
    // The defender's net hits the attackers; a side without warships and defences has lost without a fight.
    bool decided = false;
    const int def = cs_.defender_player;
    if (!layout_of(t_.players).special(def) && f_.star < c_.num_stars && t_.stars.mask_has(f_.star, kStNet, def)) {
        decided = apply_net() != 0;
        out_.result = -1;
    }
    bool no_warship = true;
    for (const int ship : f_.fd) {
        if (ships.u8(ship, kShKind) == 0) {
            no_warship = false;
            break;
        }
    }
    const auto has_defences = [this](int c) {
        for (const int id : {kBStation6, kBFighters, kBStation7, kBStation8, kBMissiles, kBBeams, kBExtraWeapon}) {
            if (t_.colonies.u8(c, kCoBuildings + id) != 0) {
                return true;
            }
        }
        return false;
    };
    if (no_warship && !decided && !home && (f_.colony == -1 || !has_defences(f_.colony))) {
        decided = true;
        out_.result = 1;
    }
    if (decided) {
        OPENMOO2_LOG_DEBUG("sim", "battle at star {} decided without a fight: result {}", f_.star, out_.result);
        out_.screen = false;
        cs_.ships = first_records(cs_.ships, cs_.count);
        return;
    }
    const int att = cs_.attacker_player;
    if (!lay.from_guardian(att)) {
        empire_entry(cs_.fighter_beam_weapon, lay.side_place(att)) = best_point_defence(att);
        empire_entry(cs_.fighter_bomb_weapon, lay.side_place(att)) = tech_.bomb(att);
    }
    if (!lay.from_guardian(def)) {
        empire_entry(cs_.fighter_beam_weapon, lay.side_place(def)) = best_point_defence(def);
        empire_entry(cs_.fighter_bomb_weapon, lay.side_place(def)) = tech_.bomb(def);
    }
    if (home) {
        load_home();
    } else {
        std::vector<int>& fd = out_.defenders;
        watcom_qsort(fd, by_hull);
        n = 0;
        for (const int ship : fd) {
            if (ships.u8(ship, kShKind) != 0) {
                continue;
            }
            if (++n >= 100) {
                continue;
            }
            load_ship(ship, cs_.count);
            cs_.count = s16(cs_.count + 1);
        }
        load_colony(f_.colony, true);
    }
    ordnance_values();
    for (int i = 0; i < cs_.count; ++i) {
        special_devices(i);
    }
    deploy();
    s_.auto_attacker = 0;
    s_.auto_defender = 0;
    s_.scan = 0;
    cs_.ships = first_records(cs_.ships, cs_.count);
    TacticalBattle tb(s_, *c_.combat, *c_.tactical, c_.pictures, c_.options);
    out_.result = tb.winner();
    OPENMOO2_LOG_DEBUG("sim", "battle set-up: {} records, {} attacking and {} defending ships, winner already: {}",
                       cs_.count, out_.attackers.size(), out_.defenders.size(), out_.result);
}

}  // namespace

void set_screen_texts(TacticalCampaignEnv& hooks, const std::vector<std::string>& planets,
                      const std::vector<std::string>& bases) {
    hooks.planet_name = [&planets](int planet) {
        const auto k = static_cast<std::size_t>(planet);
        return planet >= 0 && k < planets.size() ? planets[k] : std::string{};
    };
    hooks.base_name = [&bases](int kind) {
        const auto k = static_cast<std::size_t>(kind - 6);
        return kind >= 6 && k < bases.size() ? bases[k] : std::string{};
    };
}

TacticalSetup tactical_setup(const EconomyState& tables, const BattleFight& fight, const TacticalCampaign& campaign,
                             const TacticalCampaignEnv& env) {
    TacticalSetup out;
    Setup(tables, fight, campaign, env, out).run();
    return out;
}

std::string tactical_bombardment(EconomyState& tables, const std::vector<int>& fleet, BombRecord& rec,
                                 const TacticalCampaign& campaign, const TacticalCampaignEnv& env) {
    if (fleet.empty()) {
        return {};  // nobody is in orbit: the original would read a stale fleet entry
    }
    BattleFight fight;
    fight.fa = fleet;
    fight.colony = bombed_colony(rec);
    fight.star = tables.planets.u8(tables.colonies.i16(bombed_colony(rec), kCoPlanet), 2);
    TacticalSetup out;
    Setup(tables, fight, campaign, env, out).bombard(tables, rec);
    return out.unsupported;
}

RecordTable campaign_ship_record(const EconomyState& tables, int ship, const TacticalCampaign& campaign) {
    const TacticalCampaignEnv env;
    const BattleFight fight;
    TacticalSetup out;
    return Setup(tables, fight, campaign, env, out).one_ship(ship);
}

}  // namespace openmoo2::sim
