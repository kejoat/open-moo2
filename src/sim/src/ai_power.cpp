// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The AI's ship strength rating (docs/re/ai-colonies.md 6g, model original/tools/ai_power.py): how strong a ship is
// against a foe empire, the table the data pass fills for the needs pass and the fleet planners.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>

#include "ai_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {
using namespace aiu;

namespace {
// No strength goes above this.
constexpr int kMaxStrength = 64000;
// Weapon modifier bits that change a weapon's strength.
constexpr int kModBits[] = {1, 2, 5, 7, 8, 9, 10, 11, 12, 13, 14};
constexpr std::array<int, 4> kPlanetShieldThreshold{2, 7, 12, 22};  // damage a planetary shield of level 0..3 stops
// ship record offsets (0x81 bytes)
constexpr int kShHull = 0x10, kShShield = 0x12, kShComputer = 0x15, kShSpecials = 0x17, kShWeapons = 0x1C,
              kShOwner = 0x63, kShMode = 0x64, kShTrip = 0x65, kShCrew = 0x71, kShOfficer = 0x74,
              kShArmourDamage = 0x7B, kShStructDamage = 0x7D;

// Signed byte and 32-bit cuts as the original's registers make them.
constexpr std::int32_t s8c(std::int64_t v) noexcept {
    return static_cast<std::int8_t>(static_cast<std::uint8_t>(v & 0xFF));
}
constexpr std::int32_t s32c(std::int64_t v) noexcept {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(v & 0xFFFFFFFFU));
}
constexpr std::uint32_t u32c(std::int64_t v) noexcept {
    return static_cast<std::uint32_t>(v & 0xFFFFFFFFU);
}
}  // namespace

// The design routines work on a copy of the tables; these copy it in and back.
void Ai::sync_design(bool ships_too, int designer) {
    dstate_.players = s_.players;
    if (ships_too) {
        dstate_.ships = s_.ships;
    }
    dstate_.num_ships = s_.num_ships;
    dstate_.num_players = s_.num_players;
    if (env_ != nullptr) {
        dstate_.tactical_off = env_->tactical_off;
        dstate_.speed_flag = env_->speed_flag;
        const bool own = designer >= 0 && env_->design != nullptr && env_->design->fix_own_prices;
        dstate_.current = own ? designer : env_->current_player;
        dstate_.stardate = env_->stardate;
        dstate_.ship_names = env_->ship_names;
    }
}

void Ai::design_ships_back() {
    s_.ships = dstate_.ships;
}

ShipDesign Ai::design_routines() {
    return ShipDesign(*env_->design, dstate_);
}

// The strongest beam with the point defence bit the empire knows.
int Ai::best_point_defence_weapon(int p) const {
    if (layout_of(s_.players).special(p)) {
        return 4;
    }
    const DesignRules& dr = *env_->design;
    int best = 3;
    int top = 0;
    for (int k = 0; k < 40; ++k) {
        const auto& w = dr.weapon[static_cast<std::size_t>(k)];
        if (s_.players.u8(p, 0x117 + w[0]) == 3 && (dr.weapon_flags[static_cast<std::size_t>(k)][2] & 4) != 0 &&
            w[1] == 0 && top < s16(w[5])) {
            best = k;
            top = s16(w[5]);
        }
    }
    return best;
}

// A weapon's strength with the percentages of its modifiers.
int Ai::modified_weapon_strength(int strength, int mods) const {
    const DesignRules& dr = *env_->design;
    int total = 100;
    for (const int bit : kModBits) {
        if (((mods >> bit) & 1) != 0) {
            total = (total + dr.weapon_mod[static_cast<std::size_t>(bit)][1]) & 0xFFFF;
        }
    }
    const std::uint32_t v = u32c(tdiv(static_cast<std::int64_t>(s16(total)) * (strength & 0xFFFF), 100));
    return static_cast<int>(std::min<std::uint32_t>(v, kMaxStrength));
}

// Damaged or reinforced hulls count less than in proportion.
int Ai::strength_hits_modifier(int hits) {
    const int h = s16(hits);
    if (h <= 100) {
        return static_cast<int>(tdiv(100 - h, 10)) + h;
    }
    return static_cast<int>(tdiv(h - 100, 4)) + 100;
}

// What a foe's ships avoid hits with: drive, pilots and the helmsman pick.
int Ai::base_defence(int foe) {
    ShipDesign sd(*env_->design, dstate_);
    const int drive = sd.look_drive(foe);
    int v = s8c(r_.drive_defence[static_cast<std::size_t>(std::clamp(drive, 0, 6))] & 0xFF) * 5;
    if (!layout_of(s_.players).special(foe)) {
        v += s8c(s_.players.u8(foe, 0x8A5));
        if (s_.players.u8(foe, 0x8BC) != 0) {
            v += 5 * env_->design->speed_bonus[3];
        }
    }
    return v;
}

// The attack value of a ship: computer, officer, crew and empire; with Tactical Combat off the strategic value.
int Ai::attack_bonus(int i) {
    const EmpireLayout& lay = layout_of(s_.players);
    const DesignRules& dr = *env_->design;
    auto& ships = dstate_.ships;
    const int b = i * kDesignShipRecord;
    const int owner = s8c(ships.u8(0, b + kShOwner));
    ShipDesign sd = design_routines();
    if (env_->tactical_off != 0) {
        int v = dr.computer[static_cast<std::size_t>(std::clamp(sd.look_computer(owner), 0, 5))][7];
        if (!lay.special(owner)) {
            v += s8c(s_.players.u8(owner, 0x8A6));
        }
        sd.update_strategic_ship(i);
        return s16(v);
    }
    int comp = dr.computer[static_cast<std::size_t>(std::clamp(ships.u8(0, b + kShComputer), 0, 5))][7];
    if (((ships.u8(0, b + kShSpecials) >> 5) & 1) != 0) {
        comp += 0x32;
    }
    int v = s16(comp);
    const int officer = s16(ships.u16(0, b + kShOfficer));
    if (officer >= 0) {
        const int bits = s_.leaders.u8(officer, 0x2B);
        const int level = econ_.officer_level(officer);
        if ((bits & 0x40) != 0) {
            v += s16((level + 1) * 5);
        } else if ((bits & 0x80) != 0) {
            v += s16(tdiv((level + 1) * 15, 2));
        }
    }
    const int crew_level = std::clamp(ships.u8(0, b + kShCrew), 0, 4);
    v = s16(v + (*env_->crew)[static_cast<std::size_t>(crew_level)][1]);
    if (!lay.special(owner)) {
        v = s16(v + s8c(s_.players.u8(owner, 0x8A6)));
    }
    return v;
}

// The hit points of a ship.
int Ai::max_hits(int i) {
    const DesignRules& dr = *env_->design;
    auto& ships = dstate_.ships;
    ShipDesign sd(dr, dstate_);
    const int b = i * kDesignShipRecord;
    const int owner = s8c(ships.u8(0, b + kShOwner));
    if (env_->tactical_off != 0) {
        const int hull = ships.u8(0, b + kShHull);
        const int autoh = s16(dr.hull[static_cast<std::size_t>(std::clamp(hull, 0, 8))][8]);
        const int best = sd.look_armour(owner);
        if (best > 0) {
            return static_cast<int>(
                       tdiv(static_cast<std::int64_t>(s16(dr.armour[static_cast<std::size_t>(std::min(best, 6))][1])) *
                                autoh,
                            100)) +
                   autoh;
        }
        return autoh;
    }
    std::int64_t base = 0;
    if (!layout_of(s_.players).from_monsters(owner)) {
        RecordTable d(kDesignRecord, 1);
        for (int k = 0; k < kDesignRecord; ++k) {
            d.w8(0, k, ships.u8(0, b + k));
        }
        base = sd.design_structure(d, 0);
    } else if (layout_of(s_.players).monster(owner)) {
        base = r_.monster_structure[static_cast<std::size_t>(layout_of(s_.players).monster_kind(owner) * 2 +
                                                             (ships.u8(0, b + 0x13) != 0 ? 1 : 0))];
    }
    return static_cast<int>(u32c(base + sd.ship_armour_hits(i)));
}

// The damage a foe's shields stop.
int Ai::shield_value_of(int foe) {
    const EmpireLayout& lay = layout_of(s_.players);
    if (!lay.special(foe)) {
        ShipDesign sd(*env_->design, dstate_);
        return s16(env_->design->shield[static_cast<std::size_t>(std::clamp(sd.look_shield(foe), 0, 5))][13]);
    }
    return lay.is(SpecialOwner::invaders, foe) ? 6 : lay.is(SpecialOwner::guardian, foe) ? 8 : 0;
}

// A ship's strength: its weapons' damage past the shield, by hit chance and modifiers, scaled by hull and hits.
int Ai::strength_by_shield(int i, int foe, int shield) {
    const DesignRules& dr = *env_->design;
    auto& ships = dstate_.ships;
    const int b = i * kDesignShipRecord;
    const int owner = s8c(ships.u8(0, b + kShOwner));
    const int attack = attack_bonus(i);
    const int dcv = base_defence(foe);
    ShipDesign sd = design_routines();
    std::int64_t total = 0;
    for (int j = 0; j < 8; ++j) {
        const int o = b + kShWeapons + 8 * j;
        int wid = s16(ships.u16(0, o));
        if (wid <= 0) {
            // Weapons with mods bit 0x40 and ids 0x22 and 0x0D ignore the shield; fighters and missiles count as their
            // bombs or beams, three each.
            continue;
        }
        const int cnt = ships.u8(0, o + 3);
        const int mods = ships.u16(0, o + 5);
        std::int64_t ecx = 0;
        if ((mods & 0x40) == 0 && wid != 0x22 && wid != 0x0D) {
            std::int64_t n = cnt;
            if (wid == 0x1F) {
                wid = best_point_defence_weapon(owner);
                n = cnt * 3;
            } else if (wid == 0x1E || wid == 0x1D) {
                wid = sd.look_bomb(owner);
                n = cnt * 3;
            } else if (wid == 0x1C) {
                wid = 0x1B;
                n = cnt * 3;
            } else if (wid == 0x24) {
                n = cnt * 3;
            }
            if (wid < 0 || wid >= kDesignWeapons) {
                continue;
            }
            int dmg = s16(dr.weapon[static_cast<std::size_t>(wid)][5]);
            if ((mods & 2) != 0) {
                dmg = s16(tdiv(static_cast<std::int64_t>(dmg) * 50 + 50, 100) + dmg);
            } else if ((mods & 4) != 0) {
                dmg = s16(tdiv(static_cast<std::int64_t>(dmg) * 50 + 50, 100));
            }
            const int val = std::max(0, dmg - s16(shield));
            ecx = s32c(static_cast<std::int64_t>(s16(n)) * val);
        } else {
            if (wid >= kDesignWeapons) {
                continue;
            }
            ecx = s32c(static_cast<std::int64_t>(cnt) * s16(dr.weapon[static_cast<std::size_t>(wid)][5]));
        }
        const auto& wrow = dr.weapon[static_cast<std::size_t>(wid)];
        if (u32c(ecx) != 0 && wrow[1] <= 5) {
            const std::int64_t third = u32c(ecx * 3) >> 2;
            const int kind = wrow[1];
            if (kind == 0) {
                int att = s16(attack + 0x32 - dcv + (mods != 0 ? 25 : 0));
                att = att < 10 ? 10 : att > 100 ? 100 : att;
                ecx = static_cast<std::int64_t>(u32c(static_cast<std::int64_t>(att) * s32c(ecx)) / 100U);
            } else if (kind == 1) {
                const int rack = ships.u8(0, o + 7);
                // Only the five rack identifiers are mapped. Other saved values keep their original rating.
                if (std::ranges::find(kDesignRacks, rack) != kDesignRacks.end() && dr.shots_for_rack(rack) <= 2) {
                    ecx = third;
                }
            } else if (kind == 2) {
                ecx = third;
            } else if (kind == 3) {
                ecx = 0;
            }
        }
        total += modified_weapon_strength(static_cast<int>(ecx & 0xFFFF), mods);
    }
    // 1.31 takes 10 percent off for each level the shield is BETTER than the owner can build, and nothing for an old
    // one; the fix is the other way round (#1743), for empires only: the invaders' ships have no shield in their
    // record, while 7 stands for the best their side knows.
    const int gap = s16(sd.look_shield(owner) - ships.u8(0, b + kShShield));
    const int old = layout_of(s_.players).special(owner) ? 0 : std::max(gap, 0);
    const int off = r_.fix_better_shield ? old : std::max(-gap, 0);
    int factor = 100 - off * 10;
    factor = s16(factor) <= 10 ? 10 : s16(factor);
    total = static_cast<std::int64_t>(u32c(static_cast<std::int64_t>(factor) * total) / 100U);
    if (env_->tactical_off != 0) {
        return static_cast<int>(std::min<std::int64_t>(total, kMaxStrength));
    }
    const int hits = s16(s16(max_hits(i)) - ships.u16(0, b + kShStructDamage) - ships.u16(0, b + kShArmourDamage));
    const auto scaled = static_cast<std::int64_t>(
        static_cast<std::uint32_t>(s32c(static_cast<std::int64_t>(s16(strength_hits_modifier(hits))) * total)) / 100U);
    return static_cast<int>(std::min<std::int64_t>(std::max<std::int64_t>(total > 0 ? 1 : 0, scaled), kMaxStrength));
}

std::array<int, 4> Ai::strength_vs_planet_shields(int ship) {
    const DesignRules& dr = *env_->design;
    const auto& ships = dstate_.ships;
    const int b = ship * kDesignShipRecord;
    // Bomb damage against the four planetary shield levels.
    std::array<std::uint32_t, 4> acc{};
    if (env_->tactical_off == 1) {
        const int hull = ships.u8(0, b + kShHull);
        acc[0] = u32c(static_cast<std::int64_t>(hull) * hull * 10);
        for (std::uint32_t k = 1; k < 4; ++k) {
            acc[k] = static_cast<std::uint32_t>((static_cast<std::uint64_t>(acc[0]) + k - 1) / k);
        }
    } else {
        for (int j = 0; j < 8; ++j) {
            const int o = b + kShWeapons + 8 * j;
            const int wid = s16(ships.u16(0, o));
            if (wid <= 0 || wid >= kDesignWeapons) {
                continue;
            }
            const auto& w = dr.weapon[static_cast<std::size_t>(wid)];
            int dmg = s16(w[5]);
            if (w[1] == 0 || w[1] == 2) {
                dmg = static_cast<int>(tdiv(dmg, 2));
            }
            for (std::size_t k = 0; k < 4; ++k) {
                const std::int32_t v =
                    s32c(static_cast<std::int64_t>(dmg - kPlanetShieldThreshold[k]) * ships.u8(0, o + 3));
                acc[k] = u32c(static_cast<std::int64_t>(acc[k]) + (v > 0 ? v : 0));
            }
        }
    }
    const int top = s16(max_hits(ship));
    int cur = s16(top) - ships.u16(0, b + kShStructDamage);
    if (env_->tactical_off == 0) {
        cur -= ships.u16(0, b + kShArmourDamage);
    }
    cur = s16(cur);
    std::array<int, 4> out{};
    for (std::size_t k = 0; k < 4; ++k) {
        const auto div = static_cast<std::uint32_t>(top);  // the original divides by the signed word as unsigned
        const std::uint32_t num = u32c(static_cast<std::int64_t>(s32c(static_cast<std::int64_t>(acc[k]) * cur)));
        const std::uint32_t v = div == 0 ? 0U : num / div;  // (the original faults on 0)
        out[k] = static_cast<int>(std::min<std::uint32_t>(v, kMaxStrength));
    }
    return out;
}

int Ai::strength_vs_ships(int ship, int foe) {
    return strength_by_shield(ship, foe, shield_value_of(foe));
}

// Strength against a foe's own shields; `live_strength` computes it outside the data pass.
int Ai::live_strength(int ship, int foe, bool nebula) {
    if (env_ == nullptr || env_->design == nullptr || env_->crew == nullptr) {
        return 0;
    }
    sync_design(true);
    const int v = nebula ? strength_by_shield(ship, foe, 0) : strength_vs_ships(ship, foe);
    if (env_->tactical_off != 0) {
        design_ships_back();
    }
    return v;
}

std::vector<std::uint16_t> Ai::strength_pass() {
    const EmpireLayout& lay = layout_of(s_.players);
    data_.size_for(data_.star_slots, data_.planet_slots, lay.slots,
                   data_.colony_slots);  // changes nothing after the data pass
    const AiRows rows = data_.rows;
    std::vector<std::uint16_t> out(rows.at(s_.num_ships, 0), 0);
    nebula_.assign(rows.at(s_.num_ships, 0), 0);
    bombs_.assign(static_cast<std::size_t>(s_.num_ships) * 4, 0);
    if (env_ == nullptr || env_->design == nullptr || env_->crew == nullptr) {
        return out;
        // The whole table: every ship in orbit or under way against every living foe, with the sums per empire.
    }
    sync_design(true);
    auto& pl = s_.players;
    const int npl = s_.num_players;
    for (int p = 0; p < npl; ++p) {
        for (int k = 0; k < rows.slots; ++k) {
            pl.w32_of(p, 0x5EC, k, 0);
        }
    }
    for (int i = s_.num_ships - 1; i >= 0; --i) {
        const auto& sh = dstate_.ships;
        const int b = i * kDesignShipRecord;
        const int mode = s8c(sh.u8(0, b + kShMode));
        if (mode >= 3) {
            continue;
        }
        // Ships at the extra star or on the way there count for nothing (and keep their equipment here).
        const int star = s16(sh.u16(0, b + kShTrip)) - (mode == 1 ? 500 : 0);
        if (mode < 2 && num_stars_ > 0 && star >= num_stars_) {
            continue;
        }
        const int owner = s8c(sh.u8(0, b + kShOwner));
        bool bombs_known = false;  // the same against every foe
        for (int foe = npl - 1; foe >= 0; --foe) {
            if (foe == owner || pl.u8(foe, 0x24) != 0 || sh.u8(0, b + 0x11) != 0) {
                continue;
            }
            const int v = strength_vs_ships(i, foe) & 0xFFFF;
            out[rows.at(i, foe)] = static_cast<std::uint16_t>(v);
            if (lay.empire(owner)) {
                const std::size_t at = rows.info(owner, AiRows::strength(foe));
                std::uint32_t cur = 0;
                for (int k = 3; k >= 0; --k) {
                    cur = (cur << 8) | data_.empire[at + static_cast<std::size_t>(k)];
                }
                cur += static_cast<std::uint32_t>(v);
                for (int k = 0; k < 4; ++k) {
                    data_.empire[at + static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(cur >> (8 * k));
                }
            }
            // the original's next two calls for the same ship and foe (the fleet planner's tables)
            nebula_[rows.at(i, foe)] = static_cast<std::uint16_t>(strength_by_shield(i, foe, 0) & 0xFFFF);
            if (bombs_known) {
                continue;
            }
            bombs_known = true;
            const auto bomb = strength_vs_planet_shields(i);
            for (std::size_t k = 0; k < 4; ++k) {
                bombs_[static_cast<std::size_t>(i) * 4 + k] = static_cast<std::uint16_t>(bomb[k] & 0xFFFF);
            }
        }
    }
    if (env_->tactical_off != 0) {
        design_ships_back();
    }
    for (int i = s_.num_ships - 1; i >= 0; --i) {
        const int owner = s_.ships.i8(i, kShOwner);
        if (!lay.empire(owner)) {
            continue;
        }
        for (int foe = 0; foe < npl && foe < rows.slots; ++foe) {
            pl.w32_of(owner, 0x5EC, foe,
                      static_cast<std::int64_t>(pl.u32_of(owner, 0x5EC, foe)) + out[rows.at(i, foe)]);
        }
    }
    OPENMOO2_LOG_TRACE("sim", "ai power: strengths of {} ships against {} empires rated", s_.num_ships, npl);
    return out;
}

std::array<int, 4> Ai::bomb_strengths_now(int ship) {
    sync_design(true);
    const std::array<int, 4> v = strength_vs_planet_shields(ship);
    design_ships_back();
    return v;
}

void Ai::refresh_strategic_ship(int ship) {
    // The same parts for callers outside the pass: bombs, the strategic equipment update and structure points.
    if (env_ == nullptr || env_->design == nullptr) {
        return;
    }
    sync_design(true);
    design_routines().update_strategic_ship(ship);
    design_ships_back();
}

int Ai::ship_design_structure(int ship) {
    if (env_ == nullptr || env_->design == nullptr) {
        return 0;
    }
    sync_design(false);
    RecordTable d(kDesignRecord, 1);
    for (int k = 0; k < kDesignRecord; ++k) {
        d.w8(0, k, s_.ships.u8(ship, k));
    }
    return static_cast<int>(design_routines().design_structure(d, env_->tactical_off) & 0xFFFF);
}

}  // namespace openmoo2::sim
