// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Combat rules of 1.31 (docs/re/combat.md, issue #120): beam and missile shots, damage to a ship, shields, speed,
// initiative and the side bonuses, special weapons, the auto-resolve battle, ground fights, boarding and raids,
// fighters. Pure integer code in the original's arithmetic and order (16-bit fields wrap, `/` truncates toward zero),
// no I/O and no clock (ADR 0005). The state is the original's record layout as bytes (record_table.hpp), so every
// field can be compared with the model (original/tools/combat.py) and with the original byte for byte.
//
// Routines outside the combat rules (grid geometry, planets, animation, tech and leader lookups, texts) are `hooks`:
// the game wires its own, the parity tests wire the same small stand-ins as the model.
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <utility>
#include <vector>

#include "openmoo2/sim/combat_rules.hpp"
#include "openmoo2/sim/combat_summary.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/record_table.hpp"
#include "openmoo2/sim/rng.hpp"

namespace openmoo2::sim {

// Record sizes of the combat tables.
inline constexpr int kCombatShipRecord = 0x139, kCombatStackRecord = 0x1A, kCombatPlayerRecord = 0xEA9,
                     kCombatLeaderRecord = 0x3B, kAutoShipRecord = 0x21;
inline constexpr int kRecordBlock = 0x100C2 / kCombatShipRecord;  // ship records the original's cleared block holds

// Offsets in the combat ship record (own names, the original's layout; slot 0 is the planet slot).
namespace sf {
inline constexpr int owner = 0x20, grid_x = 0x21, grid_y = 0x22, removed = 0x24, hull_class = 0x25, shield_type = 0x26,
                     shield_max = 0x27, shield_facing = 0x29 /* s16[4] */, drive = 0x31, computer = 0x32,
                     armour_type = 0x33, beam_attack = 0x34, beam_defence = 0x36, missile_defence = 0x38,
                     base_speed = 0x3A, speed = 0x3B, moves_left = 0x3D, cloak_state = 0x40, tractor_target = 0x42,
                     web_damage = 0x43, absorbed_energy = 0x45, flag_48 = 0x48, flag_49 = 0x49, stasis_by = 0x4A,
                     retreating = 0x4B, specials = 0x4C /* u8[5] */, weapon_base = 0x52 /* 8 x 11 bytes */,
                     structure_max = 0xAA, crew_level = 0xAC, leader = 0xAD, marines = 0xAF, departed = 0xB0,
                     defence_range = 0xB1, damaged_specials = 0xB2 /* u8[5] */, structure_damage = 0xC0, armour = 0xC2,
                     drive_max = 0xCA, computer_max = 0xCC, shield_hp_max = 0xFE, drive_hp = 0x100, computer_hp = 0x102,
                     weapon_hp = 0x104 /* s16[8] */, weapon_unit_hp = 0x114 /* s16[8] */,
                     special_hp = 0x124 /* s16[8] */, shield_hp = 0x134, vortex_turns = 0x136, black_hole_by = 0x137,
                     original_owner = 0x138;
// Weapon slot fields (slot k at weapon_base + 11 k).
inline constexpr int w_id = 0 /* s16 */, w_count = 2, w_arc = 3, w_mods = 4 /* u16 */, w_ammo = 6 /* s16 */,
                     w_state = 8, w_shots = 9, w_fired = 10;
[[nodiscard]] constexpr int weapon(int k, int field) noexcept {
    return weapon_base + 11 * k + field;
}
}  // namespace sf

// Offsets in an auto-resolve record (0x21 bytes; slot 0 is the colony).
namespace qf {
inline constexpr int owner = 0, hull_class = 1, ship = 2 /* s16 */, aux = 4 /* s16 */,
                     state = 6 /* 0 alive, 1 just died, 2 dead */, leader = 7 /* s16 */, shield = 9 /* s16 */,
                     missile_weapon = 0xB, beam_weapon = 0xD, bomb_weapon = 0xF, special_weapon = 0x11,
                     missile_defence = 0x13, beam_defence = 0x15, beam_attack = 0x17, beam_bonus = 0x19,
                     missile_bonus = 0x1B, hit_points = 0x1D, damage = 0x1F;  // all s16
}  // namespace qf

// Offsets in a missile / fighter stack record.
namespace mf {
inline constexpr int weapon = 0 /* s16 */, owner = 2 /* s16 */, ship = 4 /* s16 */, target = 6 /* s16 */,
                     target_is_stack = 8, x = 9 /* s16 */, y = 0xB /* s16 */, partial = 0xD /* s16 */,
                     count = 0xF /* s16 */, mods = 0x11 /* u16 */, flight = 0x13 /* s16 */, facing = 0x15, speed = 0x16,
                     shots = 0x17, state = 0x19;
}  // namespace mf

// Player record fields read by combat.
namespace pf {
inline constexpr int control = 0x28, mode_145 = 0x145, f11b = 0x11B, f8b0 = 0x8B0, f1ca = 0x1CA,
                     race_defence = 0x8A5 /* s8 */, race_attack = 0x8A6 /* s8 */, fast_ships = 0x8BC,
                     scanner_70 = 0x1B7, scanner_40 = 0x18B, scanner_20 = 0x1CC;
}

// Leader record fields read by combat.
namespace lf {
inline constexpr int ship = 0x35 /* s16 */, owner = 0x3A /* s8 */, skills_c = 0x26, skills_a = 0x2A, skills_b = 0x2B,
                     unavailable = 0x37;
}

// Ship special bit numbers (bit n = record n of the specials table; own names by effect).
namespace sp {
inline constexpr int armour_bypass = 1, speed_plus5 = 2, attack_plus50 = 5, damage_quarter = 7, miss_chance = 8,
                     jammer_a = 9, energy_store = 10, shield_hard = 13, pierce_immune = 14, beam_plus50 = 15,
                     defence_a = 17, defence_b = 18, missile_field = 19, shield_x15 = 20, jammer_b = 21,
                     death_blast = 24, range_third = 25, reflect = 26, nonplayer_bonus = 28, security = 29,
                     shield_full_recharge = 30, damage_x2 = 32, no_retreat = 37, jammer_c = 38;
}

// Weapon ids with special handling.
// The switch of a weapon slot (sf::w_state): 1 on, 0 held for one volley, -1 off as the original has it (point defence
// fires all the same). This one is new: off, also against missiles and fighters (fix.combat.point_defence_off). The
// computer players use -1 as a note while they fire, never this.
inline constexpr int kWeaponShut = -2;
inline constexpr int kWeaponFreeze = 0x20, kWeaponMissileKiller = 0x21, kWeaponVortex = 0x25, kWeaponSlowing = 0x27;

// A value cut to a signed 16 or 8 bit field, as the original's arithmetic does.
[[nodiscard]] constexpr int s16(std::int64_t v) noexcept {
    const std::uint16_t u = static_cast<std::uint16_t>(static_cast<std::uint64_t>(v) & 0xFFFFU);
    return static_cast<std::int16_t>(u);
}
[[nodiscard]] constexpr int s8(std::int64_t v) noexcept {
    return static_cast<std::int8_t>(static_cast<std::uint8_t>(static_cast<std::uint64_t>(v) & 0xFFU));
}

// The state of one battle as far as the modelled routines read it (the original's globals and tables).
struct CombatState {
    CombatState(int n_ships, int n_stacks, int n_players, int n_leaders)
        : ships(kCombatShipRecord, n_ships),
          stacks(kCombatStackRecord, n_stacks),
          players(kCombatPlayerRecord, n_players),
          leaders(kCombatLeaderRecord, n_leaders),
          q(kAutoShipRecord, n_ships),
          ship_tab(0x81, 12),
          colony_tab(0x169, 4),
          count(n_ships) {}

    RecordTable ships;       // combat ship records, slot 0 = the planet slot
    RecordTable stacks;      // missile / fighter stacks
    RecordTable players;     // player records (0xEA9 bytes)
    RecordTable leaders;     // leader records (0x3B bytes)
    RecordTable q;           // auto-resolve records (0x21 bytes), slot 0 = the colony
    RecordTable ship_tab;    // campaign ship records (0x81 bytes) read by the auto-resolve loader
    RecordTable colony_tab;  // colony records (0x169 bytes)
    int count;               // combat ship count (s16 global)
    // fix.combat.fast_ships_without_drive (Combat::drifts, Combat::is_base): no word of the original, in no file.
    bool fast_without_drive = false;
    // fix.combat.fighters_reload: fighters in the bays of {ship, weapon slot} that are not full (hangar_load). No word
    // of the original either.
    std::map<std::pair<int, int>, int> fighters_aboard{};
    // Damage percent of the best ordnance technology per side (EmpireLayout::side_slot); read it with `ordnance_of`.
    std::array<std::int32_t, kMostSideSlots> ordnance{};
    int nebula = 0;
    int attacker_player = 0;  // the two sides (values above 8 are non-player sides)
    int defender_player = 1;
    int colony_slot = -1;      // colony in the planet slot, -1 = none
    int num_stars = 0;         // the star count (the Antaran home has this number)
    int ship_damage_mode = 0;  // byte 0x191cb4: 1 = the campaign ship takes the record's damage as it is
    int ground_level = 0;      // the game difficulty byte read by the ground troop block
    int turn = 0;              // auto-resolve round counter
    int attacker_count = 0;
    int defender_count = 0;
    int colony_flags = 0;  // colony defence bits still standing
    FighterWeapons fighter_bomb_weapon{};
    FighterWeapons fighter_beam_weapon{};
    std::map<std::uint32_t, std::pair<int, std::int32_t>> extra{};  // linear address -> (size, value): globals touched
    Rng rng{};

    CombatState() : CombatState(1, 1, 1, 1) {}
    void reset_ordnance() { ordnance.fill(100); }
    [[nodiscard]] std::int32_t ordnance_of(int side) const {
        return ordnance[static_cast<std::size_t>(layout_of(players).side_slot(side))];
    }
    void set_ordnance(int side, std::int32_t percent) {
        ordnance[static_cast<std::size_t>(layout_of(players).side_slot(side))] = percent;
    }
};

// Record i counts as an orbital base (or the planet). The original takes every record without a drive for one; with
// fix.combat.fast_ships_without_drive a ship that an empire has built never is.
[[nodiscard]] bool counts_as_base(const CombatState& state, int i);
// The row of design.hull of the orbital base at the colony of the battle (0x4a884): 6, 7 or 8, -1 without a base.
[[nodiscard]] int base_row(const CombatState& state);

// The fighters in the bays of a weapon slot and how many they hold: all, or those that came home.
struct HangarLoad {
    int aboard = 0;
    int room = 0;
    [[nodiscard]] bool full() const noexcept { return aboard >= room; }
};
[[nodiscard]] HangarLoad hangar_load(const CombatState& state, int i, int slot);

// Result of one beam weapon firing.
struct BeamResult {
    int flags = 0;   // 1 shield hit, 2 damage done
    int total = 0;   // damage done
    int shield = 0;  // damage taken by the shield facings
    int reflected = 0;
    friend bool operator==(const BeamResult&, const BeamResult&) = default;
};
// What one hit on a ship came to.
struct ShipDamageResult {
    int flags = 0;     // 1 shield hit, 2 damage done
    int damage = 0;    // damage done
    int absorbed = 0;  // damage taken by the shield facing
    friend bool operator==(const ShipDamageResult&, const ShipDamageResult&) = default;
};

// A special weapon that is used at a ship.
struct DeviceUse {
    int weapon = 0;
    int ship = -1;
    int target = -1;
    int spin = 0;       // weapon 0x22: how many facings the target spins
    bool done = false;  // it has done its work: the damage it did
    int damage = 0;
    int absorbed = 0;
};

// What the box after a boarding by a capture stack shows (docs/re/tactical-boarding.md): both sides' numbers.
struct BoardingReport {
    int ship = 0;                  // the capturing ship
    int target = 0;                // the ship that was boarded
    int bonus_a = 0, bonus_b = 0;  // as shown: the class 1 strengths, less the offset of a side the computer plays
    int start_a = 0, start_b = 0;  // marines sent, marines defending
    int left_a = 0, left_b = 0;    // after the fight
    int side = 0;                  // the boarded ship's owner before the fight
    int result = 0;                // 0 all attackers lost, 1 the ship was captured, 2 it destroyed itself
    bool wait = true;              // the box waits for a click (a human takes part); else it times out
    friend bool operator==(const BoardingReport&, const BoardingReport&) = default;
};

// What the box after a raid shows: the parts the raiders hit, in the order of the box's lines.
struct RaidReport {
    int ship = 0;     // the ship that sent the raiders
    int target = 0;   // the ship they raided
    int bonus_b = 0;  // the defence's strength
    // The attackers' strength, only with fix.ui.troop_numbers: the original writes its line and then the defence's over
    // it.
    std::optional<int> bonus_a{};
    int drive = 0, shield = 0, computer = 0;  // hits; the box tells only whether there were any
    bool shield_gone = false, computer_gone = false;
    struct Part {
        int hits = 0;
        int id = 0;  // weapon id or special device id of the slot
        friend bool operator==(const Part&, const Part&) = default;
    };
    std::array<Part, 8> weapons{};
    std::array<Part, 8> specials{};
    int lost_a = 0, lost_b = 0;  // raiders and marines killed
    bool wait = true;            // as in BoardingReport
    [[nodiscard]] int hits() const noexcept;
    friend bool operator==(const RaidReport&, const RaidReport&) = default;
};

// A default that gives an object back is a named function, not a lambda: in a debug build of MSVC the lambda of such a
// default gave nothing back (seen 2026-12-25 with base_name; taken for a mix-up with a lambda of another file).
[[nodiscard]] inline std::pair<int, int> no_offset(int /*picture*/) {
    return {0, 0};
}
// The whole damage reaches the planet, and nothing is said about it.
[[nodiscard]] inline std::pair<int, int> whole_damage(int dmg, int /*mods*/, int /*wflags*/) {
    return {dmg, 0};
}

// Routines outside the combat rules.
struct CombatHooks {
    std::function<int(int)> officer_level = [](int) { return 0; };  // leader level, at most 5
    std::function<int(int)> best_drive = [](int) { return 1; };     // best known drive of a player (1..6)
    std::function<int(int)> best_computer = [](int) { return 0; };  // best known computer (0..5)
    std::function<int(int)> best_armour = [](int) { return 1; };    // best known armour (1..6)
    std::function<int(int, int)> range_to_ship = [](int, int) { return 0; };
    std::function<int(int, int)> range_to_missile = [](int, int) { return 0; };
    std::function<int(int, int)> bearing = [](int, int) { return 0; };               // (target, attacker) in degrees
    std::function<std::pair<int, int>(int, int, int)> planet_damage = whole_damage;  // -> (damage, result flags)
    std::function<int(int, int, int)> missile_defence;      // (weapon, owner, mods), default: the rule (see Combat)
    std::function<int(int, int, int, int)> missile_damage;  // (stack, dmg, mods, wflags), default rule
    std::function<int(int)> target_alive = [](int) { return 1; };
    std::function<void(int, int, int, int)> final_fire = [](int, int, int, int) {};  // (target, x, y, stack)
    std::function<int(int, int, int)> bearing_xy = [](int, int, int) { return 0; };
    std::function<void(int)> kill_missile = [](int) {};
    std::function<void(int)> retarget_missile = [](int) {};
    std::function<void(int, int)> destroy_ship = [](int, int) {};                   // (ship, how)
    std::function<void(int, int, int, int)> take_ship = [](int, int, int, int) {};  // (ship, x, y, text flag)
    std::function<void(int, int, int, int, int)> capture;  // (ship, target, boarders, x, y); default: resolve_capture
    // AUTO of the attacker, of the defender and of the current ship's side; default: the globals in `extra`
    std::function<std::array<int, 3>()> auto_words;
    std::function<void(const BoardingReport&)> boarding_report = [](const BoardingReport&) {};  // the box after it
    std::function<void(int, int)> raid_begins = [](int, int) {};                                // (ship, target)
    std::function<void(const RaidReport&)> raid_report = [](const RaidReport&) {};              // the box after a raid
    std::function<std::pair<int, int>(int)> center_offsets = no_offset;
    // the view snaps to a ship not fully on screen, with the effects on or (true) always (view = game state, Q9)
    std::function<void(int, bool)> show_ship = [](int, bool) {};
    // A web has done its lasting damage to a ship: what the four facings took together.
    std::function<void(int, const ShipDamageResult&)> web_damage = [](int, const ShipDamageResult&) {};
    // The stored energy has been released at a ship (attacker, target, what it did); the target is still there.
    std::function<void(int, int, const ShipDamageResult&)> energy_released = [](int, int, const ShipDamageResult&) {};
    // A special weapon is used at a ship and shown, before and after it did its work.
    std::function<void(const DeviceUse&)> device_used = [](const DeviceUse&) {};
    std::function<void(int)> retarget_missiles_at = [](int) {};  // stacks aimed at a ship pick new targets
    std::function<void()> screen_rebuild = []() {};              // the full redraw, which fills the move grid again
    std::function<int()> planet_defences = []() { return 0; };
    // auto-resolve loader (0x416cf): best known components of a player, outside combat
    std::function<int(int)> best_missile = [](int) { return 0; };
    std::function<int(int)> best_beam = [](int) { return 0; };
    std::function<int(int)> best_bomb = [](int) { return 0; };
    std::function<int(int)> best_shield = [](int) { return 0; };
    std::function<int(int)> best_beam_attack = [](int) { return 0; };
    std::function<int(int, int)> hull_special = [](int, int) { return 0; };  // special weapon of a player for a hull
    std::function<void(int)> ship_prepare = [](int) {};                      // campaign ship about to be loaded
    std::function<int(int, int)> remove_building = [](int, int) { return 40; };  // (colony, kind) -> its strength
};

// Which side a record loader is asked to load.
enum class SideKind : std::uint8_t { attacker, defender, antaran_home };

// Routines that the auto-resolve battle as a whole (0x40148) calls outside the rounds: leader bonuses, the two record
// loaders, the net tests, the ship helper, officers, relations, monsters, the end-of-combat message, colony
// destruction and the removal of Antaran fleets. The campaign layer wires them; the defaults do nothing.
struct StrategicHooks {
    std::function<void(int)> kill_ship = [](int) {};  // remove a campaign ship
    // (fleet, count, owner) -> the four bonus values and the owner counter
    std::function<std::array<int, 5>(const std::vector<int>&, int, int)> bonuses =
        [](const std::vector<int>&, int, int) { return std::array<int, 5>{}; };
    // Appends the records of one side (fleet, count, the bonus result of `bonuses`); sets the record count.
    std::function<void(SideKind, const std::vector<int>&, int, const std::array<int, 5>&)> load =
        [](SideKind, const std::vector<int>&, int, const std::array<int, 5>&) {};
    std::function<int(int, int)> has_artemis = [](int, int) { return 0; };  // (player, star)
    std::function<int(int)> apply_artemis = [](int) { return 0; };
    std::function<int(int, int)> ship_structure = [](int, int) { return 0; };  // (campaign ship, damage percent)
    std::function<void(int)> officer_pool = [](int) {};
    std::function<void(int)> officer_kill = [](int) {};
    std::function<void(int, int, int, int, int, int)> relations = [](int, int, int, int, int, int) {};
    std::function<void(int, int, int)> monster = [](int, int, int) {};
    std::function<void(int, int, int, int, int)> message = [](int, int, int, int, int) {};
    // The counts the end-of-combat report shows (the same moment as `message`); no effect on the battle.
    std::function<void(const CombatSummary&)> summary = [](const CombatSummary&) {};
    std::function<void(int)> destroy_colony = [](int) {};
    std::function<void(int)> kill_antaran_defence = [](int) {};
    std::function<void(int)> kill_antaran_offence = [](int) {};
};

// A beam mount aimed at a target: everything that is fixed before the first roll.
struct BeamAim {
    int mods = 0;         // with the weapon's own bits that act like modifications
    int flags = 0;        // of the weapon
    int facing = 0;       // the target's shield side that is hit
    int shots = 1;        // rolls per mount (three with auto fire)
    int diff = 0;         // added to every roll
    int threshold = 0;    // the smallest roll that hits
    int least_throw = 1;  // a smaller throw misses whatever the roll (DistanceWeight::strong and very_strong)
    int low = 0;          // damage of a shot before reflection and shields
    int high = 0;
};

// The speed of ship i now, from the state alone (0: it cannot move); `faults` counts divisions by zero.
[[nodiscard]] int combat_speed(const CombatState& state, const CombatRules& rules, int i,
                               std::uint32_t* faults = nullptr);

// The combat rules working on one battle's state.
class Combat {
public:
    Combat(CombatState& state, const CombatRules& rules);
    Combat(const Combat&) = delete;  // the default hooks refer to this object
    Combat& operator=(const Combat&) = delete;

    CombatHooks hooks;
    StrategicHooks strategic;

    // Out-of-range table accesses and divisions by zero met (the original would fault or read other memory); a
    // valid state never raises it.
    [[nodiscard]] std::uint32_t faults() const noexcept;

    // ---- geometry and small helpers ----
    // The original's distance estimate, range band (squares of 3), shield facing of a bearing (0 front, 1 right, 2
    // rear, 3 left).
    [[nodiscard]] static int grid_distance(int x1, int y1, int x2, int y2) noexcept;
    [[nodiscard]] static int range_band(int distance) noexcept;
    [[nodiscard]] static int facing_shield(int bearing) noexcept;
    // The ship's special is there and undamaged; in stasis; in a black hole; still takes part (1).
    [[nodiscard]] int has_special(int i, int special) const;
    [[nodiscard]] bool in_stasis(int i) const;
    [[nodiscard]] bool in_black_hole(int i) const;
    [[nodiscard]] int functional(int i) const;

    // ---- beam shots (docs/re/combat.md sections 3, 4) ----
    // To-hit of a range band; {to-hit, damage percent} with modifications; one mount fires.
    [[nodiscard]] int range_to_hit(int i, int band) const;
    [[nodiscard]] std::pair<int, int> beam_modifiers(int i, int band, int mods, int weapon) const;
    // The smallest roll that hits after this to-hit change of the distance; the weaker steps of the rule for the
    // distance (#1699) take only a part of the way from the threshold near by.
    [[nodiscard]] int beam_threshold(int to_hit) const noexcept;
    // The smallest throw of 1..100 that can hit with this advantage over the defence and this to-hit change of the
    // distance: 1, or with the stronger steps of that rule what they leave. `flags`: the weapon's.
    [[nodiscard]] int least_throw(int diff, int to_hit, int flags) const noexcept;
    // The aim of a mount of ship a at ship t (or missile stack t); without a target (t < 0) at distance 0.
    [[nodiscard]] BeamAim beam_aim(int a, int t, int weapon, int mods, int at_missile) const;
    // The roll that counts after a throw of 1..100, and the damage of a roll that hits.
    [[nodiscard]] static int beam_roll(const BeamAim& aim, int thrown) noexcept;
    [[nodiscard]] static int beam_damage(const BeamAim& aim, int roll) noexcept;
    // A special of the target makes three of ten shots miss.
    [[nodiscard]] bool dodges_beams(int t, int at_missile) const;
    BeamResult beam_fire(int a, int t, int weapon, int mods, int at_missile);

    // ---- damage to a ship (section 5) ----
    // Strength of one shield facing; one hit on ship t from one side.
    [[nodiscard]] int shield_strength(int i) const;
    [[nodiscard]] bool stops_sums() const noexcept { return r_.stop_sums; }  // CombatRules::stop_sums
    ShipDamageResult ship_damage(int t, int dmg, int facing, int mods, int wflags, int doubler, int bypass,
                                 int drive_first);
    // Marines lost, internal points, how a ship is dead (0 alive), weighted index, the system hit, damage to it, stasis
    // release and combat speed.
    void kill_crew(int i, int n);
    [[nodiscard]] int internal_space(int i) const;
    [[nodiscard]] int is_dead(int i) const;
    [[nodiscard]] int weighted_choice(const std::array<int, 19>& weights);
    [[nodiscard]] std::pair<int, int> select_internal(int i, int bypass, int ion, int ap_pass, int drive_first);
    int internal_damage(int i, int dmg, int kind, int slot, int crew_loss);
    void release_stasis(int i);
    [[nodiscard]] int speed_now(int i) const;
    // counts_as_base(state, i)
    [[nodiscard]] bool is_base(int i) const;
    // A ship without a drive that its race's bonus moves all the same (fix.combat.fast_ships_without_drive).
    [[nodiscard]] bool drifts(int i) const;
    int current_speed(int i);  // speed_now; a ship without speed also gives up its retreat

    // ---- side bonuses, beam attack and defence, initiative (section 3) ----
    [[nodiscard]] int leader_skill(int officer, int skill) const;  // skill: 0 helm, 1 weapons, 2 lore, 3 pilot
    // Side bonuses and a ship's computer, beam attack and defence.
    [[nodiscard]] int fleet_attack_bonus(int owner) const;
    [[nodiscard]] std::pair<int, int> fleet_defence_bonus(int owner, int missile) const;
    [[nodiscard]] std::pair<int, int> specials_defence_bonus(int i, int missile) const;
    [[nodiscard]] int computer_bonus(int i) const;
    [[nodiscard]] int attack_bonus(int i) const;
    [[nodiscard]] int defence_bonus(int i, int missile) const;
    // Writes attack and defence of all ships; the turn order value.
    void set_attack_defence_all();
    [[nodiscard]] int initiative(int i) const;

    // ---- missiles and fighters (section 7) ----
    // Stacks: speed, pilot skill, defence value and beam attack.
    [[nodiscard]] int missile_speed(int weapon, int mods, int owner, bool standard = false) const;
    [[nodiscard]] int fleet_pilot_bonus(int owner) const;
    [[nodiscard]] int missile_dcv(int weapon, int owner, int mods) const;
    [[nodiscard]] int fighter_attack(int owner) const;
    // Hit points of one unit; nothing for an id the original leaves to the caller's register (not modelled).
    [[nodiscard]] std::optional<int> missile_hits(int weapon, int owner, int mods) const;
    // The same for the units of stack m as `side` builds them, but never 0: a monster's side builds them without
    // armour, then they keep that of the side that launched them (the original divides by zero there).
    [[nodiscard]] std::optional<int> stack_hits(int m, int side) const;
    // Damage against a stack, evasion, damage per unit and the arrival at the target.
    int missile_hit(int m, int dmg);
    [[nodiscard]] int missile_evasion(int t, int owner, int mods, int weapon) const;
    int missile_damage_per_hit(int m);
    [[nodiscard]] int torpedo_flight_budget(int weapon, int mods, int owner) const;
    [[nodiscard]] int torpedo_loss_cells(int weapon, int mods, int owner, int pixels) const;
    [[nodiscard]] int torpedo_damage_left(int m) const;  // before the reduction against a planet
    [[nodiscard]] int missile_start_damage(int weapon, int mods, int owner) const;  // before any loss on the way
    [[nodiscard]] int weakest_shield(int t) const;
    void resolve_missile(int m, int x, int y);

    // ---- auto-resolve: Tactical Combat off (section 9) ----
    // Targets, damage and the weapon kinds of one record of the auto-resolve.
    [[nodiscard]] int q_target(int a);
    [[nodiscard]] int q_target_strongest(int a) const;
    void q_damage(int t, int dmg);
    // The defender's minefield at the attacker's loaded records, before the battle; true = every one is destroyed.
    bool q_minefield();
    std::optional<int> q_beams(int a, int t);
    int q_missiles(int a, int t);
    int q_specials(int a, int t);
    void q_bombs(int a);
    void q_special38(int i);
    void q_colony_damage();
    // The round loop 0x40410..0x40648; `strongest_damage` = the maximum damage of weapon 38. Result = attacker count
    // minus defender count (after 50 rounds: 0 if no defender is left, else -1).
    int q_rounds(int strongest_damage);
    // The hit points of the colony's planet record.
    [[nodiscard]] int colony_hit_points();
    // The loader of one side (0x416cf); `ships` = campaign ship indices (`n` of them), empty for a colony-only side.
    void q_load_side(const std::vector<int>& ships, int n, int bonus_a, int bonus_b, int stack1);
    // 0x3FEF2: the ships that defend the extra star (how many by hull class) and its fortress.
    void q_load_home(const std::array<int, 9>& ships);
    // The auto-resolve battle as a whole (0x40148): fleets are campaign ship numbers (`fd` empty: the colony in slot
    // `colony` defends), `star` = the star count is the Antaran home. Returns the 16-bit result (attacker count minus
    // defender count); see section 7f.
    int strategic_combat(const std::vector<int>& fa, int na, const std::vector<int>& fd, int nd, int star, int colony,
                         int arg3, int arg4);
    // Leader fleet bonuses (0x40034): keeps the largest of the five skill bonuses in `best` (helm, ordnance,
    // engineering, weapons, lore).
    void leader_combat_bonuses(const std::vector<int>& fleet, int n, std::array<int, 5>& best) const;
    [[nodiscard]] int leader_skill_b(int officer) const;
    [[nodiscard]] int leader_engineer(int officer) const;

    // ---- fighters, special weapons, energy store (section 7b) ----
    // The weapon a side's bombers and interceptors use. The original reads its two tables with any side number: a
    // monster (10..14) gets the words behind the table, which are the table of the interceptors or never written.
    [[nodiscard]] int fighter_bomb_weapon(int owner) const;
    [[nodiscard]] int fighter_beam_weapon(int owner) const;
    // Damage percent of a side's fighters: 100, with opt.combat.officers_help_fighters more by the best officer whose
    // ship is still in the battle (as their aim); the damage {least, most} of their weapon with it.
    [[nodiscard]] int fighter_percent(int owner) const;
    [[nodiscard]] std::pair<int, int> fighter_damage(int weapon, int owner) const;
    // The bombs and beams of a fighter stack; the special weapons and the energy store.
    std::pair<int, int> fighter_bomb(int m, int facing);
    std::pair<int, int> fighter_beam(int m, int facing, int at_missile);
    [[nodiscard]] int gyro_spin();
    [[nodiscard]] int special_gyro(int a, int t, int shots);
    void special_web(int a, int t, int slot);
    [[nodiscard]] ShipDamageResult special_all_facings(int a, int t, int shots);
    void special_hold(int a, int t);
    void special_weapon(int a, int x, int y, int t, int slot, int at_missile, int draw_effects = 0);
    void energy_discharge(int a, int t);

    // ---- ground fights: boarding and raids (section 7c) ----
    // Boarding bonuses, the owner test and the system a raid hits.
    [[nodiscard]] int fleet_leader_bonus(int owner, bool commando) const;  // else the security bonus
    [[nodiscard]] int crew_boarding_bonus(int i) const;
    [[nodiscard]] bool human_slot(int owner) const;
    [[nodiscard]] std::pair<int, int> select_raid_internal(int i);
    // `side` attacks; -1 = the owner of ship a.
    void resolve_capture(int a, int t, int n, int x, int y, int side = -1);
    // Does the box after a fight wait for a click? Only a human player's own fights do.
    [[nodiscard]] bool boarding_box_waits(int owner_a, int owner_t) const;
    // Returns the raiders left (the original writes it back through a pointer).
    int resolve_raid(int a, int t, int n);

    // ---- turn effects ----
    // Shields recharge, black holes and webs act at turn ends; point defence shoots at stacks.
    void recharge_shields();
    void vortex_hit(int a, int t);
    void vortex_turn(int side);
    // Two ships that hold each other and are both lost at the third count in this round: {of `side`, of `other`}.
    // Asked before `side` is counted, so both still stand at 2.
    [[nodiscard]] std::vector<std::pair<int, int>> vortex_pairs(int side, int other) const;
    void web_turn(int side);
    int missile_killer(int i, int slot, int m, int range_units);

    // ---- repairs of faults (combat_damage_fixes.cpp, docs/re/original-bugs.md 2.6): without its switch each does what
    // the original does ----
    using WeaponPoints = std::array<int, 8>;  // not an empire
    [[nodiscard]] WeaponPoints weapon_points(int i) const;
    void parts_repaired(int i, const WeaponPoints& before);  // after a repair; the weapon points from before it
    void device_broken(int i, int special);
    void note_devices();                                          // at the start: which devices have no points
    [[nodiscard]] bool without_points(int i, int special) const;  // broken before the battle
    [[nodiscard]] bool devices_rest(int i) const;                 // the ship is frozen and its devices do nothing
    [[nodiscard]] int holders_left(int i, int slot) const;  // units of the holding weapon in `slot` that still work
    void thin_out_stack(int m);                             // the target's field takes units of the stack
    void fighters_home(int m);                              // a fighter stack is back at its launcher
    void stack_boards(int m, int t, int x, int y);          // boarding fighters reach ship t
    [[nodiscard]] int fighters_aboard(int i, int slot) const { return hangar_load(s_, i, slot).aboard; }
    void bays_full(int i, int slot);
    [[nodiscard]] int stack_side(int m) const;  // the side whose weapons, officers and enemies a stack has

    // The rules and state worked on.
    [[nodiscard]] const CombatRules& rules() const noexcept { return r_; }
    [[nodiscard]] CombatState& state() noexcept { return s_; }

private:
    friend class CombatTestAccess;
    // The battle's next random number, 1..n.
    [[nodiscard]] int rnd(int n) { return static_cast<int>(s_.rng.rnd(static_cast<std::uint32_t>(n))); }
    void fault() const { ++faults_; }
    // Division as IDIV does it, a rule table value, bit fields, side test, fighters' arrival, damage to one system.
    [[nodiscard]] std::int64_t tdiv(std::int64_t a, std::int64_t b) const;
    [[nodiscard]] std::int64_t tmod(std::int64_t a, std::int64_t b);
    [[nodiscard]] int rule_at(const std::int32_t* table, std::size_t n, int index);
    [[nodiscard]] bool bit(const RecordTable& t, int rec, int off, int n) const;
    void set_bit(RecordTable& t, int rec, int off, int n);
    [[nodiscard]] bool on_side(int j, int owner) const;
    void fighter_attack_stack(int m, int t, int x, int y, int facing);
    int internal_part(int i, int dmg, int kind, int slot);

    // By ship record: the devices that were broken before the battle. The set-up gives points only to those that work
    // (fix.combat.repaired_parts_work).
    std::vector<std::array<std::uint8_t, 5>> broken_before_{};
    CombatState& s_;
    const CombatRules& r_;
    mutable std::uint32_t faults_ = 0;
};

}  // namespace openmoo2::sim
