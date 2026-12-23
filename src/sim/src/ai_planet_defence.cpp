// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Strengths the fleet planner computes on the spot (docs/re/ai-fleet-planner.md 3; model
// original/tools/ai_fleet_attack.py and ai_fleet_colony.py): a ship against a foe now, the ground defences and the
// orbital base of a colony.
#include <algorithm>
#include <cstdint>

#include "ai_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {
using namespace aiu;

namespace {
// No defence value goes above this.
constexpr int kMaxDefence = 0xFA00;
constexpr std::uint32_t u32c(std::int64_t v) noexcept {
    return static_cast<std::uint32_t>(v & 0xFFFFFFFFU);
}
constexpr std::int32_t s32c(std::int64_t v) noexcept {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(v & 0xFFFFFFFFU));
}
// colony bytes of the buildings the defences read (+0x136 + building id)
constexpr int kBMissiles = 0x150, kBBeams = 0x151, kBFixed = 0x160, kBPointDefence = 0x165;
constexpr int kBBaseKind1 = 0x15E, kBBaseKind2 = 0x13E, kBBaseKind3 = 0x15F;
}  // namespace

// A ship's strength against one foe, computed now; in a nebula without shields.
int Ai::strength_now(int ship, int foe, bool nebula) {
    sync_design(true);
    const int v = nebula ? strength_by_shield(ship, foe, 0) : strength_vs_ships(ship, foe);
    design_ships_back();
    return v & 0xFFFF;
}

// The weapon the missile estimates use: fixed for monsters, else the empire's strongest missile.
int Ai::best_missile_only(int o) const {
    if (layout_of(s_.players).special(o)) {
        switch (layout_of(s_.players).special_kind(o)) {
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
    const DesignRules& dr = *env_->design;
    int best = 0xE;
    int top = 0;
    for (int k = 0; k < 40; ++k) {
        const auto& w = dr.weapon[static_cast<std::size_t>(k)];
        if (s_.players.u8(o, 0x117 + w[0]) == 3 && w[1] == 1 && top < s16(w[5])) {
            best = k;
            top = s16(w[5]);
        }
    }
    return best;
}

// The missile, beam and point defence ground buildings as strength points.
int Ai::ground_missiles(int o, int foe) {
    if (env_->tactical_off == 1) {
        return 0x5A;
    }
    const DesignRules& dr = *env_->design;
    const int m = best_missile_only(o);
    ShipDesign sd = design_routines();
    const std::int64_t n = tdiv(300, sd.weapon_space(o, m, 1, 0x10, 5, 0));
    const int v = std::max(0, s16(dr.weapon[static_cast<std::size_t>(m)][5]) - s16(shield_value_of(foe)));
    return static_cast<int>(std::min<std::uint32_t>(u32c(static_cast<std::int64_t>(v) * s16(n) * 2), kMaxDefence));
}

int Ai::ground_beams(int o, int foe) {
    if (env_->tactical_off == 1) {
        return 0x78;
    }
    const DesignRules& dr = *env_->design;
    ShipDesign sd = design_routines();
    const int b = sd.look_beam(o);
    const int n = s16(tdiv(0xE1, sd.weapon_space(o, b, 1, 1, 1, 2)));
    const int a = std::max<int>(
        0, static_cast<int>(tdiv(s16(dr.weapon[static_cast<std::size_t>(b)][5]) * 3, 2)) - s16(shield_value_of(foe)));
    std::uint32_t v = u32c(static_cast<std::int64_t>(a) * n);
    if ((dr.weapon_flags[static_cast<std::size_t>(b)][0] & 8) != 0) {
        v = u32c(static_cast<std::int64_t>(v) * 3);
    }
    return static_cast<int>(std::min<std::uint32_t>(v, kMaxDefence));
}

int Ai::ground_pd(int o, int foe) {
    const DesignRules& dr = *env_->design;
    const int pd = best_point_defence_weapon(o);
    ShipDesign sd = design_routines();
    const int bomb = sd.look_bomb(o);
    const int sh = s16(shield_value_of(foe));
    if (env_->tactical_off == 1) {
        return 0x78;
    }
    int esi = 0;
    int edi = 0;
    int ecx = 10;
    if (s_.players.u8(o, 0x16A) == 3) {
        esi = 4;
        ecx = 0;
    } else if (s_.players.u8(o, 0x136) == 3) {
        edi = 6;
        ecx = 0;
    }
    const int w1 = s16((esi + esi + ecx) * 4);
    const int w2 = s16((static_cast<int>(tdiv(s16(esi) * 3, 2)) + s16(edi)) * 4);
    const int a = std::max(0, s16(dr.weapon[static_cast<std::size_t>(pd)][5]) - sh);
    int bx = (a * w1) & 0xFFFF;
    const int b = std::max(0, s16(dr.weapon[static_cast<std::size_t>(bomb)][5]) - sh);
    bx = ((bx + b * w2) & 0xFFFF) >> 1;
    return std::min(bx, kMaxDefence);
}

int Ai::planet_defence(int c, int foe) {
    sync_design(false);
    const auto& col = s_.colonies;
    const int o = col.i8(c, 0);
    std::int64_t v = 0;
    if (col.u8(c, kBMissiles) != 0) {
        v = ground_missiles(o, foe);
    }
    if (col.u8(c, kBBeams) != 0) {
        v += ground_beams(o, foe);
    }
    if (col.u8(c, kBFixed) != 0) {
        v += env_->tactical_off == 1 ? 0xC8 : 0x1F4;
    }
    if (col.u8(c, kBPointDefence) != 0) {
        v += ground_pd(o, foe);
    }
    OPENMOO2_LOG_TRACE("sim", "ai defence: planet defence of colony {} against {}: {}", c, foe,
                       std::min(static_cast<int>(v & 0xFFFF), kMaxDefence));
    return std::min(static_cast<int>(v & 0xFFFF), kMaxDefence);
}

// The strength of an orbital station of a kind, from the empire's best weapons.
int Ai::base_strength(int kind, int o, int foe) {
    if (s16(kind) == -1) {
        return 0;
    }
    const DesignRules& dr = *env_->design;
    const auto& hull = dr.hull[static_cast<std::size_t>(kind + 5)];
    ShipDesign sd = design_routines();
    int att = dr.computer[static_cast<std::size_t>(std::clamp(sd.look_computer(o), 0, 5))][7];
    if (!layout_of(s_.players).special(o)) {
        att += static_cast<std::int8_t>(s_.players.u8(o, 0x8A6));
    }
    int chance = s16(s16(att) + 100 - base_defence(foe));
    chance = chance < 10 ? 10 : chance > 100 ? 100 : chance;
    const int beam = sd.look_beam(o);
    const int miss = best_missile_only(o);
    std::int64_t n_beam = 0;
    std::int64_t heavy = 0;
    std::int64_t n_miss = 0;
    if (env_->tactical_off != 0) {
        n_beam = s16(hull[4]);
        n_miss = s16(hull[5]);
    } else {
        const int space = s16(hull[1]);
        const std::int64_t half = tdiv(space, 2);
        const int rest = s16(static_cast<int>(space - half));
        n_beam = tdiv(tdiv(half, 4), sd.weapon_space(o, beam, 1, 0xF, 0, 0));
        heavy = tdiv(tdiv(half, 2), sd.weapon_space(o, beam, 1, 0xF, 0, 2));
        n_miss = tdiv(rest, sd.weapon_space(o, miss, 1, 0xF, 0x14, 0));
    }
    const int sh = s16(shield_value_of(foe));
    const int wbeam = s16(dr.weapon[static_cast<std::size_t>(beam)][5]);
    const int a1 = std::max(0, wbeam - sh);
    std::int64_t v =
        s32c(tdiv(s32c(static_cast<std::int64_t>(chance) * s32c(static_cast<std::int64_t>(s16(n_beam)) * a1)), 100));
    const int a2 = std::max(0, static_cast<int>(tdiv(wbeam * 3, 2)) - sh);
    v = s32c(v + tdiv(s32c(s32c(static_cast<std::int64_t>(a2) * s16(heavy)) * static_cast<std::int64_t>(chance)), 100));
    const int a3 = std::max(0, s16(dr.weapon[static_cast<std::size_t>(miss)][5]) - sh);
    std::uint32_t r = u32c(v + static_cast<std::int64_t>(a3) * s16(n_miss));
    if (env_->tactical_off == 0) {
        const int m = s16(strength_hits_modifier(r_.base_hits[static_cast<std::size_t>(kind)]));
        const std::uint32_t t = u32c(static_cast<std::int64_t>(m) * r) / 100U;
        r = t > 1 ? t : 1U;
        r = u32c(static_cast<std::int64_t>(r) * 0x4B) / 100U;
    }
    return static_cast<int>(std::min<std::uint32_t>(r, kMaxDefence));
}

// The station a colony has, rated against the foe.
int Ai::orbital_base(int c, int foe) {
    sync_design(false);
    const auto& col = s_.colonies;
    int kind = -1;
    if (col.u8(c, kBBaseKind1) != 0) {
        kind = 1;
    } else if (col.u8(c, kBBaseKind2) != 0) {
        kind = 2;
    } else if (col.u8(c, kBBaseKind3) != 0) {
        kind = 3;
    }
    return base_strength(kind, col.i8(c, 0), foe);
}

}  // namespace openmoo2::sim
