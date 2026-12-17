// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The AI's ship strength rating (docs/re/ai-colonies.md 6g, model original/tools/ai_power.py): how strong a ship is
// against a foe empire, the table the data pass fills for the needs pass and the fleet planners.
#include <algorithm>
#include <cstdint>
#include <cstdlib>

#include "ai_internal.hpp"
#include "openmoo2/sim/ai.hpp"

namespace openmoo2::sim {
using namespace aiu;

namespace {
constexpr int kMaxStrength = 64000;
constexpr int kModBits[] = {1, 2, 5, 7, 8, 9, 10, 11, 12, 13, 14};
// ship record offsets (0x81 bytes)
constexpr int kShHull = 0x10, kShShield = 0x12, kShComputer = 0x15, kShSpecials = 0x17, kShWeapons = 0x1C,
              kShOwner = 0x63, kShMode = 0x64, kShCrew = 0x71, kShOfficer = 0x74, kShArmourDamage = 0x7B,
              kShStructDamage = 0x7D;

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

void Ai::sync_design(bool ships_too) {
    dstate_.players = s_.players;
    if (ships_too) {
        dstate_.ships = s_.ships;
    }
    dstate_.num_ships = s_.num_ships;
    dstate_.num_players = s_.num_players;
    if (env_ != nullptr) {
        dstate_.tactical_off = env_->tactical_off;
        dstate_.speed_flag = env_->speed_flag;
        dstate_.current = env_->current_player;
        dstate_.stardate = env_->stardate;
    }
}

void Ai::design_ships_back() {
    s_.ships = dstate_.ships;
}

ShipDesign Ai::design_routines() {
    return ShipDesign(*env_->design, dstate_);
}

int Ai::best_point_defence_weapon(int p) const {
    if (p >= 8) {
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

int Ai::strength_hits_modifier(int hits) {
    const int h = s16(hits);
    if (h <= 100) {
        return static_cast<int>(tdiv(100 - h, 10)) + h;
    }
    return static_cast<int>(tdiv(h - 100, 4)) + 100;
}

int Ai::base_defence(int foe) {
    ShipDesign sd(*env_->design, dstate_);
    const int drive = sd.look_drive(foe);
    int v = s8c(r_.drive_defence[static_cast<std::size_t>(std::clamp(drive, 0, 6))] & 0xFF) * 5;
    if (foe < 8) {
        v += s8c(s_.players.u8(foe, 0x8A5));
        if (s_.players.u8(foe, 0x8BC) != 0) {
            v += 0x14;
        }
    }
    return v;
}

int Ai::attack_bonus(int i) {
    const DesignRules& dr = *env_->design;
    auto& ships = dstate_.ships;
    const int b = i * kDesignShipRecord;
    const int owner = s8c(ships.u8(0, b + kShOwner));
    ShipDesign sd = design_routines();
    if (env_->tactical_off != 0) {
        int v = dr.computer[static_cast<std::size_t>(std::clamp(sd.look_computer(owner), 0, 5))][7];
        if (owner < 8) {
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
    if (owner < 8) {
        v = s16(v + s8c(s_.players.u8(owner, 0x8A6)));
    }
    return v;
}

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
    if (owner < 10) {
        RecordTable d(kDesignRecord, 1);
        for (int k = 0; k < kDesignRecord; ++k) {
            d.w8(0, k, ships.u8(0, b + k));
        }
        base = sd.design_structure(d, 0);
    } else if (owner <= 14) {
        base = r_.monster_structure[static_cast<std::size_t>((owner - 10) * 2 + (ships.u8(0, b + 0x13) != 0 ? 1 : 0))];
    }
    return static_cast<int>(u32c(base + sd.ship_armour_hits(i)));
}

int Ai::shield_value_of(int foe) {
    if (foe < 8) {
        ShipDesign sd(*env_->design, dstate_);
        return s16(env_->design->shield[static_cast<std::size_t>(std::clamp(sd.look_shield(foe), 0, 5))][13]);
    }
    return foe == 8 ? 6 : foe == 9 ? 8 : 0;
}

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
                if (ships.u8(0, o + 7) == 2) {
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
    const int gap = s16(sd.look_shield(owner) - ships.u8(0, b + kShShield));
    int factor = gap >= 0 ? 100 : 100 - std::abs(gap) * 10;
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

int Ai::strength_vs_ships(int ship, int foe) {
    return strength_by_shield(ship, foe, shield_value_of(foe));
}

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
    std::vector<std::uint16_t> out(static_cast<std::size_t>(s_.num_ships) * 8, 0);
    if (env_ == nullptr || env_->design == nullptr || env_->crew == nullptr) {
        return out;
    }
    sync_design(true);
    auto& pl = s_.players;
    const int npl = s_.num_players;
    for (int p = 0; p < npl; ++p) {
        for (int k = 0; k < 8; ++k) {
            pl.w32(p, 0x5EC + 4 * k, 0);
        }
    }
    for (int i = s_.num_ships - 1; i >= 0; --i) {
        const auto& sh = dstate_.ships;
        const int b = i * kDesignShipRecord;
        if (s8c(sh.u8(0, b + kShMode)) >= 3) {
            continue;
        }
        const int owner = s8c(sh.u8(0, b + kShOwner));
        for (int foe = npl - 1; foe >= 0; --foe) {
            if (foe == owner || pl.u8(foe, 0x24) != 0 || sh.u8(0, b + 0x11) != 0) {
                continue;
            }
            const int v = strength_vs_ships(i, foe) & 0xFFFF;
            out[static_cast<std::size_t>(i) * 8 + static_cast<std::size_t>(foe)] = static_cast<std::uint16_t>(v);
            if (owner >= 0 && owner < 8) {
                const std::size_t at = static_cast<std::size_t>(owner * kAiEmpireInfo + 0x1A + 4 * foe);
                std::uint32_t cur = 0;
                for (int k = 3; k >= 0; --k) {
                    cur = (cur << 8) | data_.empire[at + static_cast<std::size_t>(k)];
                }
                cur += static_cast<std::uint32_t>(v);
                for (int k = 0; k < 4; ++k) {
                    data_.empire[at + static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(cur >> (8 * k));
                }
            }
        }
    }
    if (env_->tactical_off != 0) {
        design_ships_back();
    }
    for (int i = s_.num_ships - 1; i >= 0; --i) {
        const int owner = s_.ships.i8(i, kShOwner);
        if (owner < 0 || owner >= 8) {
            continue;
        }
        for (int foe = 0; foe < npl && foe < 8; ++foe) {
            pl.w32(owner, 0x5EC + 4 * foe,
                   static_cast<std::int64_t>(pl.u32(owner, 0x5EC + 4 * foe)) +
                       out[static_cast<std::size_t>(i) * 8 + static_cast<std::size_t>(foe)]);
        }
    }
    return out;
}

}  // namespace openmoo2::sim
