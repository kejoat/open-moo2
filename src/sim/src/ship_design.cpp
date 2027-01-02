// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The rules of ship design: miniaturization, component costs and space, the design template, the best component of a
// player, the strategic designs, structure points and the equipment refresh (ship_design.hpp). The AI's own design
// routine is in ship_design_ai.cpp.
#include "openmoo2/sim/ship_design.hpp"

#include <algorithm>
#include <array>

#include "log_support.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/loop_guard.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/research_view.hpp"
#include "ship_design_internal.hpp"

namespace openmoo2::sim {

using namespace dsg;

namespace {

// Weapons and specials that miniaturization does not shrink, special ids, their bit numbers in the special masks.
constexpr std::array<int, 4> kNoMiniWeapons{28, 29, 30, 31};
constexpr std::array<int, 5> kNoMiniSpecials{2, 11, 14, 27, 36};
constexpr int kSpecialDamper = 7;
constexpr int kSpecialFixed = 4;
constexpr int kSpecialSpeed = 2;
constexpr int kStructDesignTripleBit = 27;
constexpr int kStructShipTripleBit = 14;
constexpr int kShieldSpecialBit = 13;
constexpr int kLookupWeapons = 40;

}  // namespace

// The type byte the original gives every technology at the start of a game (which kind of component it gives): later
// tables overwrite earlier ones.
ShipDesign::ShipDesign(const DesignRules& rules, DesignState& state) : r_(rules), s_(state) {
    const auto put = [this](const auto& m, int first, int last, int code) {
        for (int i = first; i < last; ++i) {
            const int tech = m[static_cast<std::size_t>(i)][0];
            if (tech >= 0 && tech < 212) {
                types_[static_cast<std::size_t>(tech)] = code;
            }
        }
    };
    put(r_.special, 1, 40, 9);
    put(r_.armour, 1, 7, 7);
    put(r_.shield, 1, 6, 2);
    put(r_.weapon, 1, 46, 3);
    put(r_.computer, 1, 6, 8);
    put(r_.drive, 1, 7, 5);
    put(r_.fuel, 1, 6, 4);
}

std::int64_t ShipDesign::cdiv(std::int64_t a, std::int64_t b) const {
    if (b == 0) {
        ++faults_;
        return 0;
    }
    return a / b;
}

// ---- miniaturization ---------------------------------------------------------------------------------------------
std::int64_t ShipDesign::mini_level(int p, int tech) const {
    if (tech < 0 || tech >= kResearchApps) {
        ++faults_;
        return 0;
    }
    int x = s16(r_.app_field[static_cast<std::size_t>(tech)]);
    std::int64_t n = 0;
    // fix.design.miniaturization_loop: a chain that comes back to a field it has been through ends there (each field
    // counts once) instead of running until the guard gives up. Without it the walk is the original's.
    std::array<bool, kResearchFields> seen{};
    for (core::LoopGuard guard{"ship_design.mini_chain", 1000}; guard.step();) {
        if (r_.fix_miniaturization_loop && x >= 0 && x < kResearchFields) {
            if (seen[static_cast<std::size_t>(x)]) {
                return n;
            }
            seen[static_cast<std::size_t>(x)] = true;
        }
        int nxt = 0;
        if (x < 0) {
            nxt = s16(r_.unmapped_next);
        } else if (x >= kResearchFields) {
            ++faults_;
            return n;
        } else {
            nxt = s16(r_.field_next[static_cast<std::size_t>(x)]);
        }
        if (nxt == 0) {
            return n;
        }
        if (nxt < 0x4B) {
            if (!field_counts(s_.players, p, nxt, r_.field_apps[static_cast<std::size_t>(nxt)], r_.one_by_one)) {
                return n;
            }
            ++n;
            x = nxt;
        } else {
            const std::int64_t i = static_cast<std::int64_t>(p) * s_.players.record_size() + kPlRepeat + nxt - 0x4B;
            const auto size = static_cast<std::int64_t>(s_.players.bytes().size());
            return n + (i >= 0 && i < size ? s_.players.bytes()[static_cast<std::size_t>(i)] : 0);
        }
    }
    ++faults_;  // the chain loops (a damaged table)
    OPENMOO2_LOG_DEBUG("sim", "miniaturization of technology {} of empire {}: the field chain loops, level {}", tech, p,
                       n);
    return n;
}

std::int64_t ShipDesign::tech_level(int p, int tech) const {
    if (!(p > -1 && p < s_.num_players)) {
        return 0;
    }
    if (tech < 0 || tech > 0xD3) {
        ++faults_;
        return 0;
    }
    if (tech == 0 || state_of(p, tech) == 1) {
        return 0;
    }
    return mini_level(p, tech);
}

int ShipDesign::mini_category(int tech) const {
    if (tech < 0 || tech >= 212) {
        ++faults_;
        return 1;
    }
    const int typ = types_[static_cast<std::size_t>(tech)];
    if (typ == 3) {
        for (const int i : kNoMiniWeapons) {
            if (at(r_.weapon, i, 0) == tech) {
                return 2;
            }
        }
        int idx = 0;
        for (int i = 0; i < 40; ++i) {
            if (at(r_.weapon, i, 0) == tech) {
                idx = i;
                break;
            }
        }
        const auto kind = at(r_.weapon, idx, 1);
        return kind == 0 || kind == 1 || kind == 3 ? 0 : 1;
    }
    if (typ == 9) {
        for (const int i : kNoMiniSpecials) {
            if (at(r_.special, i, 0) == tech) {
                return 2;
            }
        }
    }
    return 1;
}

std::int64_t ShipDesign::cost_given_m(std::int64_t v, std::int64_t level) noexcept {
    constexpr std::array<int, 5> pct{100, 75, 55, 40, 30};
    const int percent = level >= 0 && level < 5 ? pct[static_cast<std::size_t>(level)] : 25;
    std::int64_t q = (percent * static_cast<std::int64_t>(s16(v))) / 100;
    if (s16(q) == 0 && 0 < s16(v)) {
        q = 1;
    }
    return q;
}

std::int64_t ShipDesign::space_given_m(std::int64_t v, std::int64_t level, int cat) noexcept {
    constexpr std::array<std::array<int, 6>, 2> table{
        {{1000, 800, 650, 500, 350, 250}, {1000, 800, 700, 600, 500, 400}}};
    const auto lv = static_cast<std::size_t>(level & 0xFFFF);
    int pct = 1000;
    if (cat == 0 || cat == 1) {
        pct = table[static_cast<std::size_t>(cat)][lv <= 4 ? lv : 5];
    }
    std::int64_t q = (pct * static_cast<std::int64_t>(s16(v)) + 500) / 1000;
    if (q == 0 && s16(v) > 0) {
        q = 1;
    }
    return q;
}

// ---- weapons ------------------------------------------------------------------------------------------------------
int ShipDesign::lowest_bit(int mask, int limit) noexcept {
    for (int i = 0; i < limit; ++i) {
        if (((mask >> i) & 1) != 0) {
            return i;
        }
    }
    return 0;
}

std::pair<int, int> ShipDesign::special_mods(int mods) const {
    int a = 100;
    int b = 100;
    for (const int m : {2, 4}) {
        if ((mods & m) != 0) {
            const int i = lowest_bit(m);
            a += static_cast<int>(at(r_.weapon_mod, i, 1));
            b += static_cast<int>(at(r_.weapon_mod, i, 2));
            break;
        }
    }
    return {kept16(r_.stop_sums, a), kept16(r_.stop_sums, b)};
}

std::pair<int, int> ShipDesign::regular_mods(int mods) const {
    constexpr std::array<int, 12> bits{0x4000, 8, 0x10, 0x20, 0x40, 0x80, 0x100, 0x200, 0x400, 0x800, 0x1000, 0x2000};
    int a = 0;
    int b = 0;
    for (const int m : bits) {
        if ((mods & m) != 0) {
            const int i = lowest_bit(m);
            a += static_cast<int>(at(r_.weapon_mod, i, 1));
            b += static_cast<int>(at(r_.weapon_mod, i, 2));
        }
    }
    return {kept16(r_.stop_sums, a), kept16(r_.stop_sums, b)};
}

// Percentage surcharge for a beam's firing arc, using the cost or space column.
static int arc_bonus(const std::array<std::int32_t, 2>& bonus, int kind, int arc) noexcept {
    if (kind != 0) {
        return 0;
    }
    if ((arc & 6) != 0) {
        return bonus[0];
    }
    return (arc & 0x10) != 0 ? bonus[1] : 0;
}

std::int64_t ShipDesign::weapon_cost(int wid, int count, int arc, int ammo, int mods) const {
    const int kind = static_cast<int>(at(r_.weapon, wid, 1));
    const std::int64_t base = at(r_.weapon, wid, 3) + (kind == 1 ? r_.cost_for_rack(ammo & 0xFFFF) : 0);
    std::int64_t v = cdiv(static_cast<std::int64_t>(special_mods(mods).first) * base, 100);
    v = cdiv((arc_bonus(r_.arc_cost, kind, arc) + 100 + regular_mods(mods).first) * v, 100);
    v = within16(r_.stop_sums, v * s16(count));
    return s16(cost_given_m(s16(v), tech_level(s_.current, static_cast<int>(at(r_.weapon, wid, 0)))));
}

std::int64_t ShipDesign::weapon_space(int p, int wid, int count, int arc, int ammo, int mods) const {
    const int kind = static_cast<int>(at(r_.weapon, wid, 1));
    const std::int64_t base = at(r_.weapon, wid, 2) + (kind == 1 ? r_.space_for_rack(ammo & 0xFFFF) : 0);
    std::int64_t v = cdiv(static_cast<std::int64_t>(special_mods(mods).second) * base, 100);
    v = within16(r_.stop_sums, cdiv((arc_bonus(r_.arc_space, kind, arc) + 100 + regular_mods(mods).second) * v, 100));
    const int tech = static_cast<int>(at(r_.weapon, wid, 0));
    const std::int64_t sp = s16(space_given_m(s16(v), tech_level(p, tech), mini_category(tech)));
    const std::int64_t n = sp * s16(count);
    return n > 1 ? n : 1;
}

std::int64_t ShipDesign::weapon_space_no_mini(int wid, int arc, int ammo, int mods) const {
    // unlike the design screen's space, the ammunition adds for every kind and both steps truncate
    const int kind = static_cast<int>(at(r_.weapon, wid, 1));
    const int word = ammo & 0xFFFF;
    int ammo_space = 0;
    if (kind == 1) {
        ammo_space = r_.space_for_rack(word);
    } else if (const auto rack = std::ranges::find(kDesignRacks, word); rack != kDesignRacks.end()) {
        ammo_space = battle_rule_defaults::rack_space.values[static_cast<std::size_t>(rack - kDesignRacks.begin())];
    }
    const std::int64_t base = at(r_.weapon, wid, 2) + ammo_space;
    const std::int64_t v = static_cast<std::int64_t>(special_mods(mods).second) * base / 100;
    return within16(r_.stop_sums, (arc_bonus(r_.arc_space, kind, arc) + 100 + regular_mods(mods).second) * v / 100);
}

// ---- the template -------------------------------------------------------------------------------------------------
int ShipDesign::best_fuel(int p) const {
    if (layout_of(s_.players).special(p)) {
        return 5;
    }
    int best = 0;
    std::int64_t top = at(r_.fuel, 0, 1);
    for (int k = 0; k < 6; ++k) {
        if (state_of(p, static_cast<int>(at(r_.fuel, k, 0))) == 3 && top < at(r_.fuel, k, 1)) {
            best = k;
            top = at(r_.fuel, k, 1);
        }
    }
    return best;
}

std::int64_t ShipDesign::hull_space(int hull) const {
    const int sp = s16(at(r_.hull, hull, 1));
    if (s_.players.u8(s_.current, kPlHullSpaceTech) == 3) {
        return cdiv(static_cast<std::int64_t>(sp) * 125, 100);
    }
    return sp;
}

std::int64_t ShipDesign::govt_discount(int p, std::int64_t v) const {
    const int g = s_.players.u8(p, kPlGovernment);
    if (g == 0) {
        return cdiv(2 * v + 2, 3);
    }
    if (g == 1) {
        return cdiv(v + 2, 3);
    }
    return v;
}

void ShipDesign::template_costs(int p, RecordTable& t) const {
    const int hull = g16(t, kTHull);
    const int sh = g16(t, kTShield);
    int c = s16(at(r_.shield, sh, 7 + hull));
    if (sh > 0 && c == 0) {
        c = 1;
    }
    p16(t, kTShieldCost, cost_given_m(c, tech_level(p, static_cast<int>(at(r_.shield, sh, 0)))));
    const int dr = g16(t, kTDrive);
    p16(t, kTDriveCost, cost_given_m(at(r_.drive, dr, 7 + hull), tech_level(p, static_cast<int>(at(r_.drive, dr, 0)))));
    const int ar = g16(t, kTArmour);
    p16(t, kTArmourCost, within16(r_.stop_sums, cdiv(at(r_.armour, ar, 2) * s16(at(r_.hull, hull, 0)), 100)));
    for (int j = 0; j < kSlots; ++j) {
        const int wid = g16(t, kTWId + 2 * j);
        if (wid > 0) {
            p32(t, kTWCost + 4 * j,
                weapon_cost(wid, g16(t, kTWCount + 2 * j), t.u8(0, kTWArc + j), t.u8(0, kTWAmmo + j),
                            g16(t, kTWMods + 2 * j)));
        }
    }
    for (int k = 0; k < kSlots; ++k) {
        const int sid = g16(t, kTSId + 2 * k);
        const int cc = s16(at(r_.special, sid, 7 + hull));
        if (sid > 0) {
            if (sid == kSpecialFixed) {
                p16(t, kTSCost + 2 * k, cc);
            } else {
                p16(t, kTSCost + 2 * k, cost_given_m(cc, tech_level(p, static_cast<int>(at(r_.special, sid, 0)))));
            }
        }
    }
    const int co = g16(t, kTComputer);
    int cc = s16(at(r_.computer, co, 1 + hull));
    if (cc == 0 && co > 0) {
        cc = 1;
    }
    p16(t, kTComputerCost, cost_given_m(cc, tech_level(p, static_cast<int>(at(r_.computer, co, 0)))));
}

void ShipDesign::template_space(int p, RecordTable& t) const {
    const int hull = g16(t, kTHull);
    const int dr = g16(t, kTDrive);
    const int dt = static_cast<int>(at(r_.drive, dr, 0));
    p16(t, kTDriveSpace, space_given_m(at(r_.drive, dr, 1 + hull), tech_level(p, dt), mini_category(dt)));
    p16(t, kTArmourSpace, 0);
    for (int j = 0; j < kSlots; ++j) {
        const int wid = g16(t, kTWId + 2 * j);
        if (wid > 0) {
            p32(t, kTWSpace + 4 * j,
                weapon_space(s_.current, wid, g16(t, kTWCount + 2 * j), t.u8(0, kTWArc + j), t.u8(0, kTWAmmo + j),
                             g16(t, kTWMods + 2 * j)));
        }
    }
    const int sh = g16(t, kTShield);
    int sp = s16(at(r_.shield, sh, 1 + hull));
    if (sh > 0 && sp == 0) {
        sp = 1;
    }
    p16(t, kTShieldSpace, space_given_m(sp, tech_level(s_.current, static_cast<int>(at(r_.shield, sh, 0))), 0));
    for (int k = 0; k < kSlots; ++k) {
        const int sid = g16(t, kTSId + 2 * k);
        if (sid > 0) {
            const int spc = s16(at(r_.special, sid, 1 + hull));
            if (sid == kSpecialFixed) {
                p16(t, kTSSpace + 2 * k, spc);
            } else {
                const int st = static_cast<int>(at(r_.special, sid, 0));
                p16(t, kTSSpace + 2 * k, space_given_m(spc, tech_level(p, st), mini_category(st)));
            }
        }
    }
}

std::int64_t ShipDesign::total_cost(const RecordTable& t) const {
    const int hull = g16(t, kTHull);
    std::int64_t v = s16(at(r_.hull, hull, 0)) + g16(t, kTShieldCost) + g16(t, kTDriveCost) + g16(t, kTArmourCost) +
                     g16(t, kTComputerCost);
    for (int j = 0; j < kSlots; ++j) {
        if (g16(t, kTWId + 2 * j) > 0) {
            v += g32(t, kTWCost + 4 * j);
        }
    }
    for (int k = 0; k < kSlots; ++k) {
        if (g16(t, kTSId + 2 * k) > 0) {
            v += g16(t, kTSCost + 2 * k);
        }
    }
    return stopped(s32(govt_discount(s_.current, s32(v))));
}

std::int64_t ShipDesign::total_space_used(const RecordTable& t) {
    std::int64_t v = g16(t, kTShieldSpace) + g16(t, kTDriveSpace);
    for (int j = 0; j < kSlots; ++j) {
        if (g16(t, kTWId + 2 * j) > 0) {
            v += g32(t, kTWSpace + 4 * j);
        }
    }
    for (int k = 0; k < kSlots; ++k) {
        if (g16(t, kTSId + 2 * k) > 0) {
            v += g16(t, kTSSpace + 2 * k);
        }
    }
    return s32(v);
}

std::int64_t ShipDesign::base_speed(const RecordTable& t) const {
    const int dr = g16(t, kTDrive);
    const int hull = g16(t, kTHull);
    const std::int64_t full = at(r_.drive, dr, 13 + hull);
    const std::int64_t empty = at(r_.drive, dr, 19 + hull);
    const std::int64_t q = cdiv(g32(t, kTSpaceUsed) * 100, g32(t, kTHullSpace));
    const std::int64_t v = empty - cdiv(q * s16(empty - full), 100);
    return full < kept16(r_.stop_sums, v) ? v : full;
}

bool ShipDesign::has_special(const RecordTable& t, int sid) {
    for (int k = 0; k < kSlots; ++k) {
        if (g16(t, kTSId + 2 * k) == sid) {
            return true;
        }
    }
    return false;
}

// Recomputes all costs, spaces and totals of a template after a change.
void ShipDesign::update_calculated(int p, RecordTable& t) {
    if (has_special(t, kSpecialDamper)) {
        p16(t, kTShield, 0);
    }
    template_costs(p, t);
    template_space(p, t);
    p32(t, kTCost, total_cost(t));
    p32(t, kTSpaceUsed, total_space_used(t));
    p32(t, kTHullSpace, hull_space(g16(t, kTHull)));
    int n_w = 0;
    int n_s = 0;
    for (int j = 0; j < kSlots; ++j) {
        n_w += g16(t, kTWId + 2 * j) > 0 ? 1 : 0;
        n_s += g16(t, kTSId + 2 * j) > 0 ? 1 : 0;
    }
    s_.weapons_flag = n_w & 0xFF;
    s_.specials_flag = n_s & 0xFF;
    s_.space_left = static_cast<std::uint32_t>(s32(g32(t, kTHullSpace) - g32(t, kTSpaceUsed)));
    s_.cost_shown = static_cast<std::uint32_t>(g32(t, kTCost));
    p16(t, kTNSpecials, n_s < 8 ? n_s : 8);
    p16(t, kTNWeapons, n_w);
}

std::int64_t ShipDesign::ftl_speed(int p, int drive) const {
    if (!layout_of(s_.players).special(p)) {
        const std::int64_t v = at(r_.drive, drive, 25);
        // The all-ones speed byte denotes a jump in the movement records.
        return s_.players.u8(p, kPlOfficerFtl) != 0 ? std::min<std::int64_t>(v + r_.fast_ships_parsecs, 254) : v;
    }
    return drive > 0 ? 1 : 0;
}

std::int64_t ShipDesign::design_speed(const RecordTable& t) const {
    std::int64_t sp = base_speed(t) & 0xFF;
    if (has_special(t, kSpecialSpeed) && s_.speed_flag != 0) {
        sp += r_.speed_bonus[2];
    }
    return sp & 0xFF;
}

RecordTable ShipDesign::design_template(int p, const RecordTable& design) {
    RecordTable t(kDesignTemplate, 1);
    const int limit = design.record_size();
    int i = 0;
    for (;;) {
        if (i >= limit || i >= kDesignTemplate) {
            ++faults_;  // a name without its end
            break;
        }
        t.w8(0, i, design.u8(0, i));
        ++i;
        if (design.u8(0, i - 1) == 0) {
            break;
        }
    }
    const int drive = design.u8(0, kDDrive);
    t.w8(0, kTDrive, drive);
    t.w8(0, kTDrive + 1, 0);
    p16(t, kTParsecs, at(r_.drive, drive, 25));
    const int hull = design.u8(0, kDHull);
    p16(t, kTHull, hull);
    p32(t, kTHullSpace, hull_space(hull));
    p16(t, kTComputer, design.u8(0, kDComputer));
    p16(t, kTPicture, s8(design.u8(0, kDPicture)));
    p16(t, kTArmour, design.u8(0, kDArmour));
    p16(t, kTFuel, best_fuel(p));
    for (int j = 0; j < kSlots; ++j) {
        const int b = kDWeapons + 8 * j;
        p16(t, kTWId + 2 * j, design.u8(0, b) | design.u8(0, b + 1) << 8);
        p16(t, kTWCount + 2 * j, design.u8(0, b + 2));
        p16(t, kTWMods + 2 * j, design.u8(0, b + 5) | design.u8(0, b + 6) << 8);
        t.w8(0, kTWArc + j, design.u8(0, b + 4));
        t.w8(0, kTWAmmo + j, design.u8(0, b + 7));
    }
    int n = 0;
    for (int sid = 0; sid < 0x27; ++sid) {
        if (n >= kSlots) {
            break;
        }
        if (((design.u8(0, kDSpecials + (sid >> 3)) >> (sid & 7)) & 1) != 0) {
            p16(t, kTSId + 2 * n, sid);
            ++n;
        }
    }
    // Speed after the weight of the components, then the template's totals.
    p16(t, kTSpeed, design_speed(t));
    update_calculated(p, t);
    return t;
}

std::int64_t ShipDesign::cost_of_design(int p, const RecordTable& design, RecordTable* tmpl) {
    RecordTable t = design_template(p, design);
    const std::int64_t cost = g32(t, kTCost);
    if (tmpl != nullptr) {
        *tmpl = std::move(t);
    }
    return cost;
}

RecordTable ShipDesign::slot_copy(int p, int slot) const {
    RecordTable d(kDesignRecord, 1);
    const int o = slot_off(p, slot);
    for (int i = 0; i < kDesignRecord; ++i) {
        d.w8(0, i, s_.players.u8(0, o + i));
    }
    return d;
}

void ShipDesign::slot_store(int p, int slot, const RecordTable& d) {
    OPENMOO2_LOG_TRACE("sim", "empire {}: design slot {} stored (hull {})", p, slot, d.u8(0, kDHull));
    const int o = slot_off(p, slot);
    for (int i = 0; i < kDesignRecord; ++i) {
        s_.players.w8(0, o + i, d.u8(0, i));
    }
}

RecordTable ShipDesign::initial_template(int p, int slot) {
    // The working copy the design screen starts with: the slot's hull and weapons, the best components otherwise.
    OPENMOO2_LOG_TRACE("sim", "empire {}: template of design slot {}", p, slot);
    RecordTable t(kDesignTemplate, 1);
    const RecordTable d = slot_copy(p, slot);
    int i = 0;
    for (;;) {
        if (i >= kDesignRecord) {
            ++faults_;
            break;
        }
        t.w8(0, i, d.u8(0, i));
        ++i;
        if (d.u8(0, i - 1) == 0) {
            break;
        }
    }
    const int drive = look_drive(p);
    p16(t, kTDrive, drive);
    p16(t, kTParsecs, at(r_.drive, drive, 25));
    const int hull = d.u8(0, kDHull);
    p16(t, kTHull, hull);
    p32(t, kTHullSpace, hull_space(hull));
    p16(t, kTComputer, look_computer(p));
    p16(t, kTPicture, d.u8(0, kDPicture));
    p16(t, kTArmour, look_armour(p));
    p16(t, kTFuel, best_fuel(p));
    p16(t, kTShield, look_shield(s_.current));
    int n = 0;
    for (int j = 0; j < kSlots; ++j) {
        const int b = kDWeapons + 8 * j;
        const int wid = s16(d.u8(0, b) | d.u8(0, b + 1) << 8);
        p16(t, kTWId + 2 * j, wid);
        p16(t, kTWCount + 2 * j, d.u8(0, b + 2));
        p16(t, kTWMods + 2 * j, d.u8(0, b + 5) | d.u8(0, b + 6) << 8);
        t.w8(0, kTWArc + j, d.u8(0, b + 4));
        t.w8(0, kTWAmmo + j, d.u8(0, b + 7));
        const auto kind = at(r_.weapon, wid, 1);
        // Torpedoes, and missiles without an arc, get the all-round arc.
        if (kind == 2 || (kind == 1 && (d.u8(0, b + 4) & 0xF) == 0)) {
            t.w8(0, kTWArc + j, 0x10);
        }
        if (wid > 0) {
            ++n;
        }
    }
    p16(t, kTNWeapons, n);
    int k = 0;
    for (int sid = 0; sid < 0x27; ++sid) {
        if (k >= kSlots) {
            break;
        }
        if (((d.u8(0, kDSpecials + (sid >> 3)) >> (sid & 7)) & 1) != 0) {
            p16(t, kTSId + 2 * k, sid);
            ++k;
        }
    }
    p16(t, kTNSpecials, k);
    p16(t, kTSpeed, design_speed(t));
    p16(t, 0x123, 0x8C);
    update_calculated(p, t);
    return t;
}

void ShipDesign::update_player_design(int p, int slot, RecordTable& t) {
    // Name: leading and trailing blanks go; an empty name is replaced by the slot's old name.
    std::vector<std::uint8_t> nm;
    for (int i = 0; i < kDesignTemplate && t.u8(0, i) != 0; ++i) {
        nm.push_back(static_cast<std::uint8_t>(t.u8(0, i)));
    }
    while (!nm.empty() && nm.front() == ' ') {
        nm.erase(nm.begin());
    }
    while (!nm.empty() && nm.back() == ' ') {
        nm.pop_back();
    }
    const auto put_name = [&t](const std::vector<std::uint8_t>& name) {
        for (std::size_t i = 0; i < name.size(); ++i) {
            t.w8(0, static_cast<int>(i), name[i]);
        }
        t.w8(0, static_cast<int>(name.size()), 0);
    };
    put_name(nm);
    if (t.u8(0, 0) == 0) {
        const int oo = slot_off(s_.current, slot);
        std::vector<std::uint8_t> old;
        for (int i = 0; i < 16 && s_.players.u8(0, oo + i) != 0; ++i) {
            old.push_back(static_cast<std::uint8_t>(s_.players.u8(0, oo + i)));
        }
        put_name(old);
    }
    // The template goes back into the player's design slot, in the record layout.
    OPENMOO2_LOG_DEBUG("sim", "empire {}: design slot {} saved (hull {}, cost {})", p, slot, t.u8(0, kTHull),
                       g32(t, kTCost));
    const int o = slot_off(p, slot);
    auto& d = s_.players;
    int len = 0;
    while (len < kDesignTemplate && t.u8(0, len) != 0) {
        d.w8(0, o + len, t.u8(0, len));
        ++len;
    }
    d.w8(0, o + len, 0);
    d.w8(0, o + kDHull, t.u8(0, kTHull));
    d.w8(0, o + kDShield, t.u8(0, kTShield));
    d.w8(0, o + kDDrive, t.u8(0, kTDrive));
    d.w8(0, o + kDComputer, t.u8(0, kTComputer));
    d.w8(0, o + kDArmour, t.u8(0, kTArmour));
    for (int k = 0; k < 5; ++k) {
        d.w8(0, o + kDSpecials + k, 0);
    }
    for (int k = 0; k < kSlots; ++k) {
        const int sid = g16(t, kTSId + 2 * k);
        if (sid > 0) {
            const int b = o + kDSpecials + (sid >> 3);
            d.w8(0, b, d.u8(0, b) | (1 << (sid & 7)));
        }
    }
    for (int j = 0; j < kSlots; ++j) {
        const int b = o + kDWeapons + 8 * j;
        d.w8(0, b, t.u8(0, kTWId + 2 * j));
        d.w8(0, b + 1, t.u8(0, kTWId + 2 * j + 1));
        d.w8(0, b + 2, t.u8(0, kTWCount + 2 * j));
        d.w8(0, b + 3, t.u8(0, kTWCount + 2 * j));
        d.w8(0, b + 4, t.u8(0, kTWArc + j));
        d.w8(0, b + 5, t.u8(0, kTWMods + 2 * j));
        d.w8(0, b + 6, t.u8(0, kTWMods + 2 * j + 1));
        d.w8(0, b + 7, t.u8(0, kTWAmmo + j));
    }
    d.w8(0, o + kDPicture, t.u8(0, kTPicture));
    d.w8(0, o + kDCost, t.u8(0, kTCost));
    d.w8(0, o + kDCost + 1, t.u8(0, kTCost + 1));
    d.w16(0, o + kDStardate, s_.stardate & 0xFFFF);
    s_.speed_flag = 0;
    d.w8(0, o + kDSpeed, design_speed(t));
    d.w8(0, o + kDFtl, ftl_speed(p, g16(t, kTDrive)) & 0xFF);
}

// ---- the tech lookups ---------------------------------------------------------------------------------------------
// Empires (p < 8) get the best they have researched, the monster owners (8 and up) fixed equipment.
int ShipDesign::look_missile(int p) const {
    if (!layout_of(s_.players).special(p)) {
        int best = 14;
        std::int64_t top = 0;
        for (int k = 0; k < kLookupWeapons; ++k) {
            const auto kind = at(r_.weapon, k, 1);
            if (known(p, static_cast<int>(at(r_.weapon, k, 0))) && (kind == 1 || kind == 2) &&
                top < s16(at(r_.weapon, k, 5))) {
                best = k;
                top = s16(at(r_.weapon, k, 5));
            }
        }
        return best;
    }
    switch (layout_of(s_.players).special_kind(p)) {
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
            return 14;
    }
}

int ShipDesign::look_beam(int p) const {
    if (!layout_of(s_.players).special(p)) {
        int best = 3;
        std::int64_t top = 0;
        for (int k = 0; k < kLookupWeapons; ++k) {
            if (known(p, static_cast<int>(at(r_.weapon, k, 0))) && at(r_.weapon, k, 1) == 0 &&
                top < s16(at(r_.weapon, k, 5))) {
                best = k;
                top = s16(at(r_.weapon, k, 5));
            }
        }
        return best;
    }
    switch (layout_of(s_.players).special_kind(p)) {
        case SpecialOwner::invaders:
            return 0xB;
        case SpecialOwner::guardian:
            return 4;
        case SpecialOwner::monster_1:
        case SpecialOwner::monster_4:
            return 1;
        case SpecialOwner::monster_2:
            return 0x2A;
        case SpecialOwner::monster_3:
            return 9;
        case SpecialOwner::monster_5:
            return 0x2B;
        default:
            return 3;
    }
}

int ShipDesign::look_bomb(int p) const {
    if (layout_of(s_.players).special(p)) {
        return 0x18;
    }
    int best = 0x15;
    std::int64_t top = 0;
    for (int k = 0; k < kLookupWeapons; ++k) {
        if (known(p, static_cast<int>(at(r_.weapon, k, 0))) && at(r_.weapon, k, 1) == 3 &&
            top < s16(at(r_.weapon, k, 5))) {
            best = k;
            top = s16(at(r_.weapon, k, 5));
        }
    }
    return best;
}

int ShipDesign::look_shield(int p) const {
    const EmpireLayout& lay = layout_of(s_.players);
    if (!lay.special(p)) {
        int best = 0;
        for (int k = 1; k < 6; ++k) {
            if (known(p, static_cast<int>(at(r_.shield, k, 0)))) {
                best = k;
            }
        }
        return best;
    }
    return lay.is(SpecialOwner::invaders, p) ? 7 : lay.is(SpecialOwner::guardian, p) ? 3 : 0;
}

int ShipDesign::look_drive(int p) const {
    if (!layout_of(s_.players).special(p)) {
        int best = 0;
        for (int k = 1; k < 7; ++k) {
            if (known(p, static_cast<int>(at(r_.drive, k, 0)))) {
                best = k;
            }
        }
        return best;
    }
    switch (layout_of(s_.players).special_kind(p)) {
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
}

int ShipDesign::look_computer(int p) const {
    if (!layout_of(s_.players).special(p)) {
        int best = 0;
        for (int k = 1; k < 6; ++k) {
            if (known(p, static_cast<int>(at(r_.computer, k, 0)))) {
                best = k;
            }
        }
        return best;
    }
    return 5;
}

int ShipDesign::look_armour(int p) const {
    const EmpireLayout& lay = layout_of(s_.players);
    if (!lay.special(p)) {
        int best = 1;
        for (int k = 2; k < 7; ++k) {
            if (known(p, static_cast<int>(at(r_.armour, k, 0)))) {
                best = k;
            }
        }
        return best;
    }
    if (!lay.from_monsters(p)) {
        return 6;
    }
    return lay.monster(p) ? 0 : 1;
}

int ShipDesign::look_hull_special(int p, int hull) const {
    const EmpireLayout& lay = layout_of(s_.players);
    if (lay.special(p)) {
        return lay.is(SpecialOwner::invaders, p)    ? 0x25
               : lay.is(SpecialOwner::monster_1, p) ? 0x2D
               : lay.is(SpecialOwner::monster_4, p) ? 0x2C
                                                    : 0;
    }
    int best = 0;
    std::int64_t rank = 0;
    for (int k = 0; k < kLookupWeapons; ++k) {
        if ((k == 0x25 && hull <= 3) || (k == 0x26 && hull <= 4)) {
            continue;
        }
        const auto kind = at(r_.weapon, k, 1);
        if (known(p, static_cast<int>(at(r_.weapon, k, 0))) && (kind == 4 || kind == 5) && rank < at(r_.weapon, k, 4)) {
            best = k;
            rank = at(r_.weapon, k, 4);
        }
    }
    return best;
}

// ---- strategic designs --------------------------------------------------------------------------------------------
int ShipDesign::best_special(int p, int kinds, bool skip22) const {
    // kinds: 0 hit {1}, 1 damage {2,7}, 2 beam defence {3,6}, 3 missile defence {4,6}, 4 missile damage {5,7}
    constexpr std::array<std::array<int, 2>, 5> sets{{{1, 1}, {2, 7}, {3, 6}, {4, 6}, {5, 7}}};
    const auto& set = sets[static_cast<std::size_t>(kinds)];
    int best = 0;
    std::int64_t top = 0;
    if (!layout_of(s_.players).special(p)) {
        for (int k = 0; k < 0x27; ++k) {
            const auto kind = at(r_.special, k, 19);
            if (state_of(p, static_cast<int>(at(r_.special, k, 0))) == 3 && (kind == set[0] || kind == set[1]) &&
                top < at(r_.special, k, 20)) {
                best = k;
                top = at(r_.special, k, 20);
            }
        }
    }
    if (skip22 && best == 0x22) {
        best = 0;
    }
    return best;
}

int ShipDesign::best_shield_special(int p) const {
    return !layout_of(s_.players).special(p) && s_.players.u8(p, kPlShieldSpecialTech) == 3 ? kShieldSpecialBit : 0;
}

std::int64_t ShipDesign::strat_count(int p, int hull, int col) const {
    std::int64_t n = s16(at(r_.hull, hull, col));
    if (col == 4 && !layout_of(s_.players).special(p) && s_.players.u8(p, kPlHullSpaceTech) == 3) {
        n = cdiv(n * 3, 2);
    }
    return n;
}

// Fills the weapon groups (beam, missile, hull special, bomb) and the specials of a design without a design screen.
void ShipDesign::strategic_weapons(RecordTable& d, int p, int hull) const {
    int n = 0;
    const std::array<std::array<std::int64_t, 3>, 4> list{{{look_beam(p), strat_count(p, hull, 4), 5},
                                                           {look_missile(p), strat_count(p, hull, 5), 5},
                                                           {look_hull_special(p, hull), strat_count(p, hull, 6), 5},
                                                           {look_bomb(p), strat_count(p, hull, 7), 10}}};
    for (const auto& e : list) {
        if (e[0] > 0 && e[1] > 0) {
            const int b = kDWeapons + 8 * n;
            d.w8(0, b + 4, 0x10);
            d.w8(0, b + 7, e[2]);
            d.w8(0, b + 5, 0);
            d.w8(0, b + 6, 0);
            d.w16(0, b, e[0] & 0xFFFF);
            d.w8(0, b + 2, e[1] & 0xFF);
            d.w8(0, b + 3, e[1] & 0xFF);
            ++n;
        }
    }
    for (const int bit : {best_special(p, 0), best_special(p, 1), best_special(p, 4, true), best_shield_special(p),
                          best_special(p, 2), best_special(p, 3)}) {
        if (bit > 0) {
            const int o = kDSpecials + (bit >> 3);
            d.w8(0, o, d.u8(0, o) | (1 << (bit & 7)));
        }
    }
}

std::int64_t ShipDesign::strategic_design_cost(int p, int hull) const {
    return govt_discount(p, cdiv(static_cast<std::int64_t>(s16(at(r_.hull, hull, 0))) * 3, 2));
}

// The design of hull class `slot` with Tactical Combat off: named after the class, always the best components.
void ShipDesign::auto_strategic_design(int p, int slot, const std::vector<std::string>& hull_names) {
    RecordTable d = slot_copy(p, slot);
    strategic_design(d, p, slot, hull_names);
    slot_store(p, slot, d);
}

void ShipDesign::strategic_design(RecordTable& d, int p, int slot, const std::vector<std::string>& hull_names) const {
    const std::string nm =
        static_cast<std::size_t>(slot) < hull_names.size() ? hull_names[static_cast<std::size_t>(slot)] : "";
    for (std::size_t i = 0; i < nm.size(); ++i) {
        d.w8(0, static_cast<int>(i), static_cast<unsigned char>(nm[i]));
    }
    d.w8(0, static_cast<int>(nm.size()), 0);
    d.w8(0, kDHull, slot);
    d.w8(0, kDDrive, look_drive(p) & 0xFF);
    d.w8(0, kDShield, look_shield(p) & 0xFF);
    d.w8(0, kDComputer, look_computer(p) & 0xFF);
    d.w8(0, kDArmour, look_armour(p) & 0xFF);
    d.w16(0, kDCost, strategic_design_cost(p, slot) & 0xFFFF);
    strategic_weapons(d, p, slot);
    d.w8(0, kDPicture, slot == 5 ? 0x2B : (slot << 3) & 0xFF);
    d.w8(0, kDOwner, p);
    d.w8(0, kDFtl, ftl_speed(p, d.u8(0, kDDrive)) & 0xFF);
    d.w16(0, kDStardate, s_.stardate & 0xFFFF);
    OPENMOO2_LOG_DEBUG("sim", "empire {}: strategic design {} (drive {}, shield {}, computer {}, armour {}, cost {})",
                       p, slot, d.u8(0, kDDrive), d.u8(0, kDShield), d.u8(0, kDComputer), d.u8(0, kDArmour),
                       d.u16(0, kDCost));
}

// All six rebuilt; the picture moves to the next of the class's eight.
void ShipDesign::update_strategic_designs(int p, const std::vector<std::string>& hull_names) {
    for (int slot = 0; slot < 6; ++slot) {
        const int old = s8(s_.players.u8(0, slot_off(p, slot) + kDPicture));
        for (int i = 0; i < kDesignRecord; ++i) {
            s_.players.w8(0, slot_off(p, slot) + i, 0);
        }
        auto_strategic_design(p, slot, hull_names);
        int pic = 0x2B;
        if (slot != 5) {
            pic = s16(old + 1);
            if (pic == slot * 8 + 8) {
                pic = slot << 3;
            }
        }
        s_.players.w8(0, slot_off(p, slot) + kDPicture, pic & 0xFF);
    }
}

void ShipDesign::update_strategic_ship(int ship) {
    const int o = ship * kDesignShipRecord;
    const int p = s8(s_.ships.u8(0, o + kShOwner));
    if (layout_of(s_.players).special(p) || s_.tactical_off == 0) {
        return;
    }
    // An existing ship of an empire takes the newest equipment.
    OPENMOO2_LOG_TRACE("sim", "ship {} of empire {}: strategic equipment renewed", ship, p);
    auto& sh = s_.ships;
    sh.w8(0, o + kDDrive, look_drive(p) & 0xFF);
    sh.w8(0, o + kDFtl, ftl_speed(p, sh.u8(0, o + kDDrive)) & 0xFF);
    sh.w8(0, o + kDShield, look_shield(p) & 0xFF);
    sh.w8(0, o + kDComputer, look_computer(p) & 0xFF);
    sh.w8(0, o + kDArmour, look_armour(p) & 0xFF);
    RecordTable d(kDesignRecord, 1);
    for (int i = 0; i < kDesignRecord; ++i) {
        d.w8(0, i, sh.u8(0, o + i));
    }
    strategic_weapons(d, p, sh.u8(0, o + kDHull));
    for (int i = 0; i < kDesignRecord; ++i) {
        sh.w8(0, o + i, d.u8(0, i));
    }
}

// ---- structure points ---------------------------------------------------------------------------------------------
std::int64_t ShipDesign::hp_of(int hull, int armour) const {
    const std::int64_t hp = s16(at(r_.hull, hull, 2));
    return stopped(cdiv(static_cast<std::int64_t>(s16(at(r_.armour, armour, 1))) * hp, 100) + hp);
}

std::int64_t ShipDesign::design_structure(const RecordTable& design, int tactical_off) const {
    const int hull = design.u8(0, kDHull);
    if (tactical_off != 0) {
        return at(r_.hull, hull, 8) & 0xFFFF;
    }
    std::int64_t v = hp_of(hull, design.u8(0, kDArmour));
    if (((design.u8(0, kDSpecials + (kStructDesignTripleBit >> 3)) >> (kStructDesignTripleBit & 7)) & 1) != 0) {
        v = stopped(v * 3);
    }
    return v;
}

std::int64_t ShipDesign::hull_structure(int hull, int flag, int p) const {
    const std::int64_t v = hp_of(hull, look_armour(p));
    return (flag & 0xFF) != 0 ? stopped(v * 3) : v;
}

std::int64_t ShipDesign::ship_armour_hits(int ship) const {
    const int o = ship * kDesignShipRecord;
    std::int64_t v = hp_of(s_.ships.u8(0, o + kDHull), s_.ships.u8(0, o + kDArmour));
    if (((s_.ships.u8(0, o + kDSpecials + (kStructShipTripleBit >> 3)) >> (kStructShipTripleBit & 7)) & 1) != 0) {
        v = stopped(v * 3);
    }
    return v;
}

// ---- automatic equipment ------------------------------------------------------------------------------------------
// Puts a better drive into the record at offset `o`; the speed keeps its bonus over the old drive's full speed.
void ShipDesign::new_drive(RecordTable& rec, int o, int p, int drive) const {
    OPENMOO2_LOG_TRACE("sim", "empire {}: drive {} replaces drive {} of a record", p, drive, rec.u8(0, o + kDDrive));
    const std::int64_t old_full = at(r_.drive, rec.u8(0, o + kDDrive), 13 + rec.u8(0, o + kDHull));
    const std::int64_t spd = (rec.u8(0, o + kDSpeed) - s8(old_full)) & 0xFFFF;
    rec.w8(0, o + kDDrive, drive & 0xFF);
    rec.w8(0, o + kDFtl, ftl_speed(p, drive) & 0xFF);
    rec.w8(0, o + kDSpeed, (spd + at(r_.drive, rec.u8(0, o + kDDrive), 13 + rec.u8(0, o + kDHull))) & 0xFF);
}

void ShipDesign::refresh_player_designs(int p) {
    const int armour = look_armour(p);
    const int drive = look_drive(p);
    OPENMOO2_LOG_DEBUG("sim", "empire {}: designs refreshed to armour {} and drive {}", p, armour, drive);
    for (int j = 0; j < 6; ++j) {
        const int o = slot_off(p, j);
        s_.players.w8(0, o + kDArmour, armour & 0xFF);
        if (s_.players.u8(0, o + kDDrive) != (drive & 0xFFFF)) {
            new_drive(s_.players, o, p, drive);
        }
        const std::int64_t cost = cost_of_design(p, slot_copy(p, j));
        s_.players.w16(0, o + kDCost, cost & 0xFFFF);
    }
}

void ShipDesign::reprice_designs(int p) {
    // The price routines ask for "the human at the computer" (shields, space, prices): here that is the empire itself.
    const int seat = s_.current;
    s_.current = p;
    for (int j = 0; j < 6; ++j) {
        const int o = slot_off(p, j);
        // Without tactical combat the price is the hull class's, and the slot is the class.
        const std::int64_t cost =
            s_.tactical_off == 1 ? strategic_design_cost(p, j) : cost_of_design(p, slot_copy(p, j));
        OPENMOO2_LOG_TRACE("sim", "empire {}: design slot {} costs {} (was {})", p, j, cost,
                           s_.players.u16(0, o + kDCost));
        s_.players.w16(0, o + kDCost, cost & 0xFFFF);
    }
    s_.current = seat;
}

void ShipDesign::refresh_ships_in_production(int p) {
    if (s_.players.u8(p, kPlEmpireFlag) != 0) {
        return;
    }
    // Ships in refit (4) or under construction (6) get the newest armour and drive.
    const int armour = look_armour(p);
    const int drive = look_drive(p);
    for (int i = 0; i < s_.num_ships; ++i) {
        const int o = i * kDesignShipRecord;
        const int mode = s_.ships.u8(0, o + kShMode);
        if (s8(s_.ships.u8(0, o + kShOwner)) == p && (mode == 4 || mode == 6)) {
            if (s_.ships.u8(0, o + kDDrive) != (drive & 0xFFFF)) {
                new_drive(s_.ships, o, p, drive);
            }
            s_.ships.w8(0, o + kDArmour, armour & 0xFF);
            OPENMOO2_LOG_TRACE("sim", "empire {}: ship {} in production gets armour {} and drive {}", p, i, armour,
                               drive);
        }
    }
}

void ShipDesign::update_player_ship_designs(int p, const std::vector<std::string>& hull_names, bool ai, int difficulty,
                                            int no_design_global) {
    OPENMOO2_LOG_DEBUG("sim", "empire {}: ship designs updated (strategic={}, computer={})", p, s_.tactical_off == 1,
                       ai);
    if (s_.tactical_off == 1) {
        update_strategic_designs(p, hull_names);
    } else if (s_.players.u8(p, kPlControl) == 100) {
        refresh_player_designs(p);
        refresh_ships_in_production(p);
    } else {
        refresh_ships_in_production(p);
        if (ai) {
            for (int slot = 0; slot < 5; ++slot) {
                RecordTable rec = slot_copy(p, slot);
                ai_design_ship(p, rec, slot, no_design_global, difficulty, hull_names);
                slot_store(p, slot, rec);
            }
        }
    }
}

void ShipDesign::init_player_ship_designs(int p, const std::vector<std::string>& hull_names, bool advanced_start,
                                          int difficulty) {
    OPENMOO2_LOG_DEBUG("sim", "empire {}: first ship designs (strategic={}, advanced start={})", p,
                       s_.tactical_off == 1, advanced_start);
    const RecordTable empty(kDesignRecord, 1);
    if (s_.tactical_off == 1) {
        for (int slot = 0; slot < 6; ++slot) {
            slot_store(p, slot, empty);
            auto_strategic_design(p, slot, hull_names);
        }
        return;
    }
    const bool human = s_.players.u8(p, kPlControl) == 100;
    RecordTable rec(kDesignRecord, 1);
    ai_design_ship(p, rec, 0, kScoutDesign, difficulty, hull_names);
    slot_store(p, 0, rec);
    const int step = human && !advanced_start ? 1 : 0;
    for (int slot = 1; slot < 5; ++slot) {
        ai_design_ship(p, rec, slot - step, 0, difficulty, hull_names);
        slot_store(p, slot, rec);
    }
    if (human) {
        slot_store(p, 5, empty);
        return;
    }
    ai_design_ship(p, rec, 5, 0, difficulty, hull_names);
    name_from_race_list(p, rec);
    slot_store(p, 5, rec);
}

void ShipDesign::refresh_ai_designs(int p, const std::vector<std::string>& hull_names, int difficulty,
                                    int no_design_global) {
    s_.tactical_off = 0;
    update_player_ship_designs(p, hull_names, true, difficulty, no_design_global);
}

}  // namespace openmoo2::sim
