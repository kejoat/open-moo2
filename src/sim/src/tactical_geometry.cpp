// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tactical battle: rules, options, the state, the binding of the combat rules and the geometry (docs/re/tactical-ai.md
// sections 4, 5; the model is original/tools/tactical_model.py).
#include <algorithm>
#include <array>
#include <cstdlib>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "rule_read.hpp"

namespace openmoo2::sim {

using namespace rule_read;

// The values of the tactical battle from the rule tables.
Expected<TacticalRules, std::string> TacticalRules::from_rule_file(const RuleFile& f) {
    TacticalRules r;
    OPENMOO2_TRY(row(f, "combat.range_tail", r.range_tail, -32768, 32767));
    OPENMOO2_TRY(row(f, "combat.hit_radius", r.hit_radius, -32768, 32767));
    OPENMOO2_TRY(matrix(f, "combat.hull_tactical", r.hull_tactical, 0, 30000));
    OPENMOO2_TRY(matrix(f, "combat.explosion_front", r.explosion_front, 0, 1000));
    OPENMOO2_TRY(row(f, "combat.shield_tech", r.shield_tech, 0, 255));
    OPENMOO2_TRY(row(f, "combat.drive_tech", r.drive_tech, 0, 255));
    OPENMOO2_TRY(row(f, "combat.computer_tech", r.computer_tech, 0, 255));
    OPENMOO2_TRY(technologies(f, "combat.shield_tech", r.shield_tech));
    OPENMOO2_TRY(technologies(f, "combat.drive_tech", r.drive_tech));
    OPENMOO2_TRY(technologies(f, "combat.computer_tech", r.computer_tech));
    OPENMOO2_TRY(row(f, "leaders.level_start", r.officer_level, 0, 32767));
    OPENMOO2_TRY(scalar(f, "leaders.no_famous_leader", r.no_famous_leader, 0, 66));
    OPENMOO2_TRY(row(f, "combat.planet_shield", r.planet_shield, 0, 255));
    OPENMOO2_TRY(row(f, "combat.planet_shield_level", r.planet_shield_level, -32768, 32767));
    return r;
}

// The options of a battle from the enabled rule ids.
TacticalOptions tactical_options_from(const std::vector<std::string>& enabled) {
    const auto on = [&](std::string_view id) { return std::find(enabled.begin(), enabled.end(), id) != enabled.end(); };
    TacticalOptions o;
    o.explosion_draws = on("fix.combat.explosion_draws");
    o.screen_independent_rules = on("fix.combat.screen_independent_rules");
    o.immobile_ship_end = on("fix.combat.immobile_ship_end");
    o.fast_without_drive = on("fix.combat.fast_ships_without_drive");
    o.initiative_updates_all_sides = on("opt.tech.cloak_expires_for_all_players");
    o.initiative_vortex_counts = on("opt.combat.special_destroys_with_initiative");
    o.auto_may_retreat = on("opt.combat.auto_may_retreat");
    o.defence_off = on("fix.combat.point_defence_off");
    o.sphere_reach = on("fix.combat.sphere_reach");
    o.planet_range = on("fix.combat.planet_range");
    o.jump_reach = on("fix.combat.jump_reach");
    o.jump_breaks_beam = on("fix.combat.jump_breaks_beam");
    o.true_signs = on("fix.combat.battle_signs");
    o.black_hole_retreat = on("fix.combat.black_hole_retreat");
    o.captured_retreat = on("fix.combat.captured_retreat");
    o.stay_without_shots = on("fix.combat.ship_without_shots");
    o.turn_warning = on("fix.combat.turn_missile_warning");
    o.home_fighters = on("fix.invaders.home_fighters");
    o.captured_ship_rests = on("fix.combat.captured_ship_rests");
    o.board_once = on("fix.combat.board_once");
    o.last_ship_ends_turn = on("fix.combat.last_ship_ends_turn");
    o.modes_hold_fire = on("fix.combat.modes_hold_fire");
    o.fighters_own_target = on("fix.combat.fighters_own_target");
    o.ships_on_the_map = on("fix.combat.ships_on_the_map");
    return o;
}

// An empty state with tables of the original's sizes.
TacticalState::TacticalState() : combat(1, kTacticalStacks, kTacticalPlayers, kTacticalLeaders), planets() {
    combat.ship_tab = RecordTable(kCampaignShipRecord, kTacticalCampaignShips);
    combat.colony_tab = RecordTable(kColonyRecord, kTacticalColonies);
    planets = RecordTable(kPlanetRecord, kTacticalPlanets);
    combat.reset_ordnance();
    grid.fill(kGridEmpty);
}

const std::vector<TacticalValue>& tactical_values() {
    using T = TacticalState;
    using C = CombatState;
    static const std::vector<TacticalValue> values = {
        {"count", nullptr, &C::count},
        {"colony", nullptr, &C::colony_slot},
        {"attacker", nullptr, &C::attacker_player},
        {"defender", nullptr, &C::defender_player},
        {"nebula", nullptr, &C::nebula},
        {"num_stars", nullptr, &C::num_stars},
        {"ship_damage_mode", nullptr, &C::ship_damage_mode},
        {"ground_level", nullptr, &C::ground_level},
        {"round", &T::round, nullptr},
        {"current", &T::current, nullptr},
        {"turn_ptr", &T::turn_ptr, nullptr},
        {"fleet_aim", &T::fleet_aim, nullptr},
        {"view_x", &T::view_x, nullptr},
        {"view_y", &T::view_y, nullptr},
        {"initiative", &T::initiative, nullptr},
        {"effects", &T::effects, nullptr},
        {"fast_forward", &T::fast_forward, nullptr},
        {"network", &T::network, nullptr},
        {"super_fast", &T::super_fast, nullptr},
        {"grid_ships", &T::grid_ships, nullptr},
        {"ai_retreat", &T::ai_retreat, nullptr},
        {"n_players", &T::n_players, nullptr},
        {"auto_attacker", &T::auto_attacker, nullptr},
        {"auto_defender", &T::auto_defender, nullptr},
        {"side_auto", &T::side_auto, nullptr},
        {"computer_off", &T::computer_off, nullptr},
        {"impact_test", &T::impact_test, nullptr},
        {"move_c2", &T::move_c2, nullptr},
        {"step_word", &T::step_word, nullptr},
        {"saved_cc", &T::saved_cc, nullptr},
        {"scan", &T::scan, nullptr},
        {"boarding", &T::boarding, nullptr},
        {"taken", &T::taken, nullptr},
        {"fire_word", &T::fire_word, nullptr},
        {"moving", &T::moving, nullptr},
        {"moved_word", &T::moved_word, nullptr},
        {"refresh", &T::refresh, nullptr},
        {"order_snap", &T::order_snap, nullptr},
        {"fired", &T::fired, nullptr},
        {"stardate", &T::stardate, nullptr},
        {"bio_hit", &T::bio_hit, nullptr},
        {"bio_flag", &T::bio_flag, nullptr},
        {"bio_count", &T::bio_count, nullptr},
        {"bomb_flag", &T::bomb_flag, nullptr},
    };
    return values;
}

// ---- the battle and the binding of the combat rules ----------------------------------------------------------------
// Binds the combat rules to this battle: what they ask about the field and what they tell is wired to it.
TacticalBattle::TacticalBattle(TacticalState& state, const CombatRules& rules, const TacticalRules& tactical,
                               EffectPictures pictures, TacticalOptions options)
    : s_(state), r_(rules), t_(tactical), pictures_(pictures), options_(options), c_(state.combat, rules) {
    s_.true_signs = options_.true_signs;
    s_.combat.fast_without_drive = options_.fast_without_drive;
    CombatHooks& h = c_.hooks;
    h.officer_level = [this](int officer) { return officer_level(officer); };
    h.best_drive = [this](int p) {
        if (!layout_of(s_.combat.players).special(p)) {
            int best = 0;
            for (int k = 1; k <= 6; ++k) {
                if (known(p, t_.drive_tech[static_cast<std::size_t>(k)])) {
                    best = k;
                }
            }
            return best;
        }
        switch (layout_of(s_.combat.players).special_kind(p)) {
            case SpecialOwner::invaders:
            case SpecialOwner::monster_3:
            case SpecialOwner::monster_4:
                return 6;
            case SpecialOwner::guardian:
            case SpecialOwner::monster_2:
                return 4;
            case SpecialOwner::monster_1:
            case SpecialOwner::monster_5:
                return 2;
            default:
                return 0;
        }
    };
    h.best_computer = [this](int p) {
        if (!layout_of(s_.combat.players).special(p)) {
            int best = 0;
            for (int k = 1; k <= 5; ++k) {
                if (known(p, t_.computer_tech[static_cast<std::size_t>(k)])) {
                    best = k;
                }
            }
            return best;
        }
        return 5;
    };
    h.best_armour = [this](int p) { return best_armour(p); };
    h.range_to_ship = [this](int a, int t) { return range_to_ship(a, t); };
    h.range_to_missile = [this](int a, int m) { return range_to_stack(a, m); };
    h.bearing = [this](int a, int t) { return bearing(a, t); };
    h.bearing_xy = [this](int i, int x, int y) { return bearing_xy(i, x, y); };
    h.center_offsets = [this](int i) { return center_offsets(i); };
    h.planet_damage = [this](int dmg, int mods, int wflags) { return planet_damage(dmg, mods, wflags); };
    h.final_fire = [this](int t, int x, int y, int m) { point_defence(t, x, y, m); };
    h.target_alive = [this](int m) { return target_alive(m); };
    h.kill_missile = [this](int m) { kill_missile(m); };
    h.retarget_missile = [this](int m) { retarget_missile(m); };
    h.destroy_ship = [this](int t, int how) {
        destroy_ship(t, ships().u8(t, sf::grid_x) * 20, ships().u8(t, sf::grid_y) * 20, how);
    };
    h.take_ship = [this](int t, int x, int y, int) { take_ship(t, x, y); };
    h.show_ship = [this](int i, bool always) {
        if ((always || effects_on()) && completely_on_screen(i) == 0) {
            snap_view(ships().u8(i, sf::grid_x), ships().u8(i, sf::grid_y));
            tell({.kind = TacticalEvent::Kind::view, .ship = i});
        }
    };
    h.web_damage = [this](int i, const ShipDamageResult& done) {
        if (listener_ && effects_on()) {
            const auto [ox, oy] = center_offsets(i);
            tell({.kind = TacticalEvent::Kind::web_hit,
                  .ship = i,
                  .target = i,
                  .x = ships().u8(i, sf::grid_x) * 20 + ox,
                  .y = ships().u8(i, sf::grid_y) * 20 + oy,
                  .damage = done.damage,
                  .absorbed = done.absorbed});
        }
    };
    h.energy_released = [this](int a, int t, const ShipDamageResult& done) {
        if (listener_ && effects_on()) {
            tell_energy(a, t, done);
        }
    };
    h.device_used = [this](const DeviceUse& use) {
        if (listener_ && effects_on()) {
            tell_device(use);
        }
    };
    h.auto_words = [this]() { return std::array<int, 3>{s_.auto_attacker, s_.auto_defender, s_.side_auto}; };
    // A box that was closed asks for the whole screen again (0xa613f). The original's word for it stays out of the
    // state: a battle that nobody watches has no box and must end in the same one.
    h.boarding_report = [this](const BoardingReport& r) {
        if (listener_) {         // the box does not depend on the effects switch
            box_closed_ = true;  // clicked away or not
            tell({.kind = TacticalEvent::Kind::boarding, .ship = r.ship, .target = r.target, .boarding = r});
        }
    };
    h.raid_begins = [this](int ship, int target) {
        if (listener_) {
            tell({.kind = TacticalEvent::Kind::raid_begin, .ship = ship, .target = target});
        }
    };
    h.raid_report = [this](const RaidReport& r) {
        if (listener_) {
            box_closed_ = true;  // clicked away or not
            tell({.kind = TacticalEvent::Kind::raid, .ship = r.ship, .target = r.target, .raid = r});
        }
    };
    h.screen_rebuild = [this]() { screen_rebuild_shown(); };
    h.retarget_missiles_at = [this](int i) { retarget_missiles_at(i); };
    h.planet_defences = [this]() { return colony_defences(); };
}

// All reads and writes outside a table met so far.
std::uint32_t TacticalBattle::faults() const noexcept {
    const CombatState& c = s_.combat;
    return faults_ + c_.faults() + c.ships.faults() + c.stacks.faults() + c.players.faults() + c.leaders.faults() +
           c.ship_tab.faults() + c.colony_tab.faults() + s_.planets.faults();
}

void TacticalBattle::unsupported(std::string_view what) {
    if (unsupported_.empty()) {
        unsupported_ = std::string(what);
        OPENMOO2_LOG_WARN("sim", "tactical battle stops, not modelled: {}", what);
    }
}

// The grid is one word array (x * 68 + y): a cell past the bottom of a column is the top of the next one, as in the
// original; outside the array nothing is read or written (the original would touch the words after it).
int TacticalBattle::grid(int x, int y) const {
    const int k = x * kTacticalGridH + y;
    if (k < 0 || k >= kTacticalGridW * kTacticalGridH) {
        ++faults_;
        return kGridEmpty;
    }
    return s_.grid[static_cast<std::size_t>(k)];
}

void TacticalBattle::set_grid(int x, int y, int v) {
    const int k = x * kTacticalGridH + y;
    if (k < 0 || k >= kTacticalGridW * kTacticalGridH) {
        ++faults_;
        return;
    }
    s_.grid[static_cast<std::size_t>(k)] = static_cast<std::int16_t>(s16(v));
}

// A weapon's kind, flags and damage limits from the combat rules.
int TacticalBattle::w_kind(int w) const {
    return r_.weapon(s16(w)).kind;
}
int TacticalBattle::w_flags(int w) const {
    return r_.weapon(s16(w)).flags & 0xFFFF;
}
int TacticalBattle::w_dmin(int w) const {
    return s16(r_.weapon(s16(w)).dmin);
}
int TacticalBattle::w_dmax(int w) const {
    return s16(r_.weapon(s16(w)).dmax);
}

// Shield strength reduction of a shield type (or of a planetary shield building).
int TacticalBattle::shield_level(int type) const {
    type = s16(type);
    // the planet slot's shield type is the number of its shield building (Q15)
    constexpr std::array<int, 3> kShieldBuildings{28, 23, 24};
    for (std::size_t b = 0; b < kShieldBuildings.size(); ++b) {
        if (type == kShieldBuildings.at(b)) {
            return t_.planet_shield_level.at(b);
        }
    }
    if (type < 0 || type >= static_cast<int>(r_.shield_level.size())) {
        return 0;
    }
    return r_.shield_level[static_cast<std::size_t>(type)];
}

int TacticalBattle::armour_bonus(int type) const {
    type = s16(type);
    if (type < 0 || type >= static_cast<int>(r_.armour_bonus.size())) {
        return 0;
    }
    return r_.armour_bonus[static_cast<std::size_t>(type)];
}

// Size class of the battle's planet (0..4).
int TacticalBattle::planet_size() const {
    const int col = s_.combat.colony_slot;
    const int planet = s_.combat.colony_tab.i16(col, 2);
    return s_.planets.u8(planet, 5);
}

// 1 = the empire has the technology.
bool TacticalBattle::known(int player, int tech) const {
    return s_.combat.players.u8(player, 0x117 + tech) == 3;
}

int TacticalBattle::other_side(int side) const {
    return (side & 0xFFFF) == (s_.combat.attacker_player & 0xFFFF) ? s_.combat.defender_player
                                                                   : s_.combat.attacker_player;
}

// One bit of the ship's turn flags at +0x48 (0 jumped, 1 boarded, 2 done).
int TacticalBattle::flag48(int i, int bit) const {
    return (ships().u8(i, sf::flag_48 + (bit >> 3)) >> (bit & 7)) & 1;
}

void TacticalBattle::set_flag48(int i, int bit) {
    const int off = sf::flag_48 + (bit >> 3);
    ships().w8(i, off, ships().u8(i, off) | (1 << (bit & 7)));
}

// Whether the battle is drawn now; the rules then see the effects too (or always, with the Q9 fix).
bool TacticalBattle::effects_on() const {
    return s_.effects == 1 && s_.fast_forward == 0;
}

bool TacticalBattle::rules_effects() const {
    return options_.screen_independent_rules || effects_on();
}

int TacticalBattle::arc_mask_effects() const {
    return options_.screen_independent_rules || s16(s_.effects) != 0 ? 1 : 0;
}

// ---- geometry ------------------------------------------------------------------------------------------------------
namespace {
// atan(i / 128) in degrees for i = 0..127 with the original's rounding (radians scaled by 57)
constexpr std::array<std::uint8_t, 128> kAtanDeg = {
    0,  0,  1,  1,  2,  2,  3,  3,  4,  4,  4,  5,  5,  6,  6,  7,  7,  8,  8,  8,  9,  9,  10, 10, 11, 11,
    11, 12, 12, 13, 13, 14, 14, 14, 15, 15, 16, 16, 16, 17, 17, 18, 18, 18, 19, 19, 20, 20, 20, 21, 21, 22,
    22, 22, 23, 23, 24, 24, 24, 25, 25, 25, 26, 26, 26, 27, 27, 27, 28, 28, 29, 29, 29, 30, 30, 30, 31, 31,
    31, 32, 32, 32, 32, 33, 33, 33, 34, 34, 34, 35, 35, 35, 36, 36, 36, 36, 37, 37, 37, 38, 38, 38, 38, 39,
    39, 39, 39, 40, 40, 40, 40, 41, 41, 41, 41, 42, 42, 42, 42, 43, 43, 43, 43, 44, 44, 44, 44, 45};

int atan_deg(std::uint32_t num, std::uint32_t den) noexcept {
    const std::uint32_t k = (num << 7U) / den;
    return k < kAtanDeg.size() ? kAtanDeg[k] : 45;  // the original reads past its table (unreachable on the grid)
}
}  // namespace

// Direction of (dx, dy) in whole degrees, 0..359, with the original's table.
int TacticalBattle::angle(int dx, int dy) noexcept {
    if (dx == 0) {
        return dy < 0 ? 270 : (dy > 0 ? 90 : 0);
    }
    if (dy == 0) {
        return dx < 0 ? 180 : 0;
    }
    int base = 0;
    if (dx < 0) {
        if (dy < 0) {
            dx = -dx;
            dy = -dy;
            base = 180;
        } else {
            const int ox = dx;
            dx = dy;
            dy = -ox;
            base = 90;
        }
    } else if (dy < 0) {
        const int ox = dx;
        dx = -dy;
        dy = ox;
        base = 270;
    }
    int a = 0;
    if (dx == dy) {
        a = 45;
    } else if (dx < dy) {
        a = 90 - atan_deg(static_cast<std::uint32_t>(dx), static_cast<std::uint32_t>(dy));
    } else {
        a = atan_deg(static_cast<std::uint32_t>(dy), static_cast<std::uint32_t>(dx));
    }
    a = s16(a + base);
    return a == 360 ? 0 : a;
}

// Pixels from a record's top left cell to its middle: by hull class, the planet slot by the planet's size.
std::pair<int, int> TacticalBattle::center_offsets(int i) const {
    i = s16(i);
    if (i != 0) {
        const int h = ships().u8(i, sf::hull_class);
        const int v = h == 0 ? 10 : h <= 2 ? 20 : h <= 5 ? 30 : 0;
        return {v, v};
    }
    if (s_.combat.colony_slot == -1) {
        return {60, 60};
    }
    static constexpr std::array<int, 5> kBySize = {30, 40, 60, 70, 80};
    const int size = planet_size();
    const int v = size < 5 ? kBySize[static_cast<std::size_t>(size)] : 0;
    return {v, v};
}

// Angle to the target (or a point) seen from the ship's facing: 0 ahead, 0..359.
int TacticalBattle::bearing(int a, int t) const {
    const int oa = center_offsets(a).first;
    const int ot = center_offsets(t).first;
    const int ax = oa + ships().u8(a, sf::grid_x) * 20;
    const int ay = oa + ships().u8(a, sf::grid_y) * 20;
    const int tx = ot + ships().u8(t, sf::grid_x) * 20;
    const int ty = ot + ships().u8(t, sf::grid_y) * 20;
    const int ang = angle(s16(tx - ax), s16(ay - ty));
    const int f = ships().u8(a, 0x23);
    const int v = s16(ang - (f * 22 + f / 2));
    return v < 0 ? v + 360 : v;
}

int TacticalBattle::bearing_xy(int i, int px, int py) const {
    const int o = center_offsets(i).first;
    const int sx = o + ships().u8(i, sf::grid_x) * 20;
    const int sy = o + ships().u8(i, sf::grid_y) * 20;
    const int ang = angle(s16(px - sx), s16(sy - py));
    const int f = ships().u8(i, 0x23);
    const int v = s16(ang - (f * 22 + f / 2));
    return v < 0 ? v + 360 : v;
}

// The arcs a bearing lies in: bit 0 front, 1 and 2 the front half and sides, 3 rear.
int TacticalBattle::arc_of_bearing(int b) noexcept {
    b = s16(b);
    int v = (b <= 60 || b >= 300) ? 1 : 0;
    if (b <= 120 || b >= 240) {
        v += 2;
    }
    if (b >= 60 && b <= 300) {
        v += 4;
    }
    if (b >= 120 && b <= 240) {
        v += 8;
    }
    return v;
}

// The facing (0..15) from one point towards another.
int TacticalBattle::facing16(int x1, int y1, int x2, int y2) noexcept {
    int a = -angle(s16(x2 - x1), s16(y2 - y1));
    if (s16(a) < 0) {
        a += 360;
    }
    const int t = s16(a << 2) + 45;
    const int q = s16(t / 90);
    return q - 16 * (q / 16);
}

// The cell to measure from and how far a big record reaches around it.
std::array<int, 4> TacticalBattle::near_cell(int i) const {
    const int off = center_offsets(i).first;
    int x = ships().u8(i, sf::grid_x);
    int y = ships().u8(i, sf::grid_y);
    if (options_.planet_range && s16(i) == 0) {
        return {x, y, 0, planet_cells() - 1};  // all its squares
    }
    const int low = off > 20 ? 1 : 0;
    const int high = off > 10 ? 1 : 0;
    if (off > 20) {
        ++x;
        ++y;
    }
    return {x, y, low, high};
}

// Range in squares of 3 cells between the nearest cells of two records, a record and a point, or a stack.
int TacticalBattle::range_to_ship(int a, int t) const {
    const auto [ax, ay, alow, ahigh] = near_cell(a);
    const auto [tx, ty, tlow, thigh] = near_cell(t);
    const int x1 = ax > tx ? std::max(ax - alow, tx) : std::min(ax + ahigh, tx);
    const int y1 = ay > ty ? std::max(ay - alow, ty) : std::min(ay + ahigh, ty);
    const int x2 = tx > x1 ? std::max(tx - tlow, x1) : std::min(tx + thigh, x1);
    const int y2 = ty > y1 ? std::max(ty - tlow, y1) : std::min(ty + thigh, y1);
    return (s16(Combat::grid_distance(x1, y1, x2, y2)) + 2) / 3;
}

int TacticalBattle::range_to_xy(int i, int px, int py) const {
    const int ox = s16(center_offsets(i).first) / 20;
    const int oy = ox;
    const int sx = ships().u8(i, sf::grid_x);
    const int sy = ships().u8(i, sf::grid_y);
    const int tx = s16(px) / 20;
    const int ty = s16(py) / 20;
    if (options_.planet_range && s16(i) == 0) {
        const int far = planet_cells() - 1;
        return (s16(Combat::grid_distance(std::clamp(tx, sx, sx + far), std::clamp(ty, sy, sy + far), tx, ty)) + 2) / 3;
    }
    const int x1 = sx > tx ? std::max(sx - ox, tx) : std::min(sx + ox, tx);
    const int y1 = sy > ty ? std::max(sy - oy, ty) : std::min(sy + oy, ty);
    return (s16(Combat::grid_distance(x1, y1, tx, ty)) + 2) / 3;
}

int TacticalBattle::range_to_stack(int i, int k) const {
    return range_to_xy(i, stacks().i16(k, mf::x), stacks().i16(k, mf::y));
}

// Move points to fly to (x, y): the distance rounded up plus the turning.
int TacticalBattle::move_cost(int i, int x, int y) const {
    const int f = ships().u8(i, 0x23);
    const int sx = ships().u8(i, sf::grid_x);
    const int sy = ships().u8(i, sf::grid_y);
    x = s16(x);
    y = s16(y);
    if (x == sx && y == sy) {
        return 0;
    }
    const int d2 = s16((x - sx) * (x - sx) + (y - sy) * (y - sy));
    int k = d2;
    if (d2 != 0) {
        k = 1;
        while (k < 81 && !(d2 < k * k + 1)) {
            ++k;
        }
    }
    int diff = std::abs(facing16(sx, sy, x, y) - f);
    if (diff > 8) {
        diff = std::abs(diff - 16);
    }
    const int per = c_.has_special(i, 18) != 0 ? 1 : c_.has_special(i, 17) != 0 ? 0 : 2;
    return k + per * diff;
}

// The next point of a straight flight, `step` pixels along the longer axis.
std::pair<int, int> TacticalBattle::interpolate(int cx, int cy, int sx, int sy, int ex, int ey, int step) noexcept {
    if (s16(step) <= 0 || (cx == ex && cy == ey)) {
        return {cx, cy};
    }
    const int dx = std::abs(s16(ex - sx));
    const int dy = std::abs(s16(ey - sy));
    if (s16(dx) > s16(dy)) {
        cx = ex > sx ? s16(cx + step) : s16(cx - step);
        cx = ex > sx ? std::min(cx, ex) : std::max(cx, ex);
        cy = s16(sy + s16((cx - sx) * (ey - sy) / (ex - sx)));
    } else {
        cy = ey > sy ? s16(cy + step) : s16(cy - step);
        cy = ey > sy ? std::min(cy, ey) : std::max(cy, ey);
        cx = s16(sx + s16((cy - sy) * (ex - sx) / (ey - sy)));
    }
    return {cx, cy};
}

// +1 or -1: the shorter way to turn.
int TacticalBattle::turn_direction(int facing, int target) noexcept {
    const int d = s16(facing - target);
    if (d < 0) {
        return std::abs(d) <= 8 ? 1 : -1;
    }
    return d > 8 ? 1 : -1;
}

// ---- ship state ----------------------------------------------------------------------------------------------------
// Which of the four ground defence buildings of the colony still stand (bits).
int TacticalBattle::colony_defences() const {
    const int col = s_.combat.colony_slot;
    if (col == -1) {
        return 0;
    }
    const RecordTable& c = s_.combat.colony_tab;
    return c.u8(col, 0x150) | c.u8(col, 0x151) << 1 | c.u8(col, 0x160) << 2 | c.u8(col, 0x165) << 3;
}

// The empire's best armour level and best ship shield.
int TacticalBattle::best_armour(int owner) const {
    owner = s16(owner);
    if (!layout_of(s_.combat.players).special(owner)) {
        int best = 1;
        for (int k = 2; k < 7; ++k) {
            if (known(owner, r_.ground_armour[static_cast<std::size_t>(k)][0])) {
                best = k;
            }
        }
        return best;
    }
    return !layout_of(s_.combat.players).from_monsters(owner) ? 6 : layout_of(s_.combat.players).monster(owner) ? 0 : 1;
}

int TacticalBattle::best_ship_shield(int owner) const {
    const EmpireLayout& lay = layout_of(s_.combat.players);
    owner = s16(owner);
    if (!lay.special(owner)) {
        int best = 0;
        for (int k = 1; k < 6; ++k) {
            if (known(owner, t_.shield_tech[static_cast<std::size_t>(k)])) {
                best = k;
            }
        }
        return best;
    }
    return lay.is(SpecialOwner::invaders, owner) ? 7 : lay.is(SpecialOwner::guardian, owner) ? 3 : 0;
}

// Hit points left for the computer's estimates: internal systems, armour, structure and shields; the planet slot
// counts its defence buildings.
int TacticalBattle::total_hits(int i) const {
    if (s16(i) != 0) {
        const int v = s16(c_.internal_space(i) + ships().u16(i, sf::armour) + ships().u16(i, sf::structure_max) -
                          ships().u16(i, sf::structure_damage));
        return v + c_.shield_strength(i);
    }
    const int armour = best_armour(ships().u8(0, sf::owner));
    const int each = (armour_bonus(armour) + 100) * 100 / 100;
    const int mask = colony_defences();
    int sum = 0;
    for (int k = 0; k < 4; ++k) {
        if ((mask & (1 << k)) != 0) {
            sum += each;
        }
    }
    return static_cast<int>(within16(c_.stops_sums(), sum));
}

// 1 = the attacker has won, -1 the defender, 666 both are gone, 0 the battle goes on (at most 50 rounds).
int TacticalBattle::winner() const {
    const RecordTable& S = ships();
    int att = 0;
    int dfd = 0;
    if (S.u8(0, sf::removed) != 5 && colony_defences() != 0) {
        dfd = 1;
    }
    for (int i = 1; i < count(); ++i) {
        if (S.u8(i, sf::removed) == 5 || S.u8(i, sf::departed) != 0) {
            continue;
        }
        if (S.u8(i, sf::owner) == (s_.combat.attacker_player & 0xFFFF)) {
            ++att;
        } else {
            ++dfd;
        }
    }
    int res = 0;
    if (s_.round > 50) {
        res = dfd > 0 ? -1 : 666;
    }
    if (att <= 0) {
        res = dfd > 0 ? -1 : 666;
    } else if (dfd <= 0) {
        res = 1;
    }
    return res;
}

}  // namespace openmoo2::sim
