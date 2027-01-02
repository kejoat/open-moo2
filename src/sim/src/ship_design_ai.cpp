// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The AI's design routine (docs/re/ship-design.md sections 9 and 10; issue #148): the class choice, the wish lists, the
// weapon helpers and the main routine. The model is original/tools/ship_design_ai.py; every function keeps its order of
// draws from the generator.
#include <algorithm>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ship_design.hpp"
#include "ship_design_internal.hpp"

namespace openmoo2::sim {

using namespace dsg;

namespace {

// Offset of the first weapon slot header in a design record, and the limits of one weapon stack.
constexpr int kSlot0 = 0x1C;
constexpr int kLimitFighters = 20;
constexpr int kLimitDefault = 99;
constexpr int kBombCutoffAdd = 2;
// Technology ids the routine asks for by number.
constexpr std::array<int, 2> kFighterTechs{83, 31};
constexpr int kTechFasterHull = 25;
constexpr int kTechMissileDefence = 59;
constexpr int kTechStringSpecial = 63;
constexpr int kRoundShare = 50;
// Wish lists by number (design.rules).
constexpr int kListH = 7;
constexpr int kListExtra2 = 8;
constexpr int kListExtra5 = 9;
constexpr std::array<int, 2> kListShieldCompare{11, 10};

// The wish list that goes with the second theme byte (-1: none).
int theme_list(int theme) {
    switch (theme) {
        case 0:
            return 3;
        case 1:
            return 1;
        case 2:
            return 0;
        case 3:
            return 4;
        case 4:
            return 2;
        case 5:
            return 5;
        case 6:
            return 6;
        case 100:
            return 4;
        default:
            return -1;
    }
}

// The steps of one ship kind run in order; each adds its share (weight column) of the hull space to what is left.
// Steps of the main routine per ship kind: weight column and step.
enum class Step : std::uint8_t { theme, wish, list, devices, fighters, ammo, beam, bombs };
struct StepRow {
    int col;
    Step step;
    int arg;
};
using StepList = std::vector<StepRow>;
// One step list per ship kind 0..6.
const std::array<StepList, 7>& steps() {
    static const std::array<StepList, 7> s = {{
        {{0, Step::theme, 0},
         {3, Step::wish, 0},
         {1, Step::list, kListH},
         {7, Step::ammo, 2},
         {8, Step::beam, 2},
         {9, Step::beam, 1},
         {11, Step::bombs, 0}},
        {{0, Step::theme, 0},
         {3, Step::wish, 0},
         {6, Step::fighters, 0},
         {8, Step::beam, 2},
         {9, Step::beam, 1},
         {11, Step::bombs, 0}},
        {{0, Step::theme, 0},
         {3, Step::wish, 0},
         {7, Step::ammo, 5},
         {8, Step::beam, 2},
         {9, Step::beam, 1},
         {11, Step::bombs, 0}},
        {{0, Step::theme, 0},
         {3, Step::wish, 0},
         {2, Step::list, kListExtra2},
         {7, Step::ammo, 10},
         {9, Step::beam, 1},
         {10, Step::beam, 0},
         {11, Step::bombs, 0}},
        {{0, Step::theme, 0},
         {3, Step::wish, 0},
         {6, Step::fighters, 0},
         {9, Step::beam, 1},
         {10, Step::beam, 0},
         {11, Step::bombs, 0}},
        {{0, Step::theme, 0},
         {5, Step::devices, 0},
         {3, Step::wish, 0},
         {8, Step::beam, 2},
         {9, Step::beam, 1},
         {11, Step::bombs, 0}},
        {{0, Step::theme, 0},
         {3, Step::wish, 0},
         {4, Step::list, kListExtra5},
         {9, Step::beam, 1},
         {8, Step::beam, 2},
         {10, Step::beam, 0},
         {11, Step::bombs, 0}},
    }};
    return s;
}

}  // namespace

// What an empire has the technology for: fighters, special weapons, the devices of the AI's device list.
// ---- the class choice ---------------------------------------------------------------------------------------------
bool ShipDesign::ai_fighters_available(int p) const {
    return known(p, 66) || known(p, 31) || known(p, 83);
}

bool ShipDesign::ai_special_weapons_available(int p) const {
    return known(p, 80) || known(p, 60) || known(p, 30) || known(p, 174) || known(p, 140);
}

bool ShipDesign::ai_devices_available(int p) const {
    for (int i = 0; i < kDesignAiDevices; ++i) {
        const int ident = static_cast<int>(at(r_.ai_devices, i, 0));
        const int kind = static_cast<int>(at(r_.ai_devices, i, 1));
        const int tech = static_cast<int>(kind == 0 ? at(r_.special, ident, 0) : at(r_.weapon, ident, 0));
        if (known(p, tech)) {
            return true;
        }
    }
    return false;
}

// The kind of the next design (0..6, 7 = scout), drawn by the empire's theme and what it knows.
int ShipDesign::ai_design_class(int p, int no_design_global) {
    if (s_.asked_kind >= 0) {
        return s_.asked_kind;  // the Remake's filled design slots (design_fill.cpp)
    }
    const bool fighters = ai_fighters_available(p);
    const bool specials = ai_special_weapons_available(p);
    const bool devices = ai_devices_available(p);
    if (s16(no_design_global) == kScoutDesign) {
        OPENMOO2_LOG_TRACE("sim", "ship design AI: class of empire {}: scout asked for", p);
        return 7;
    }
    const bool a = known(p, 100);
    const int theme = s_.players.u8(p, kPlTheme);
    const auto fallback_a = [a] { return a ? 0 : 3; };
    const auto one_or_two = [fighters] { return fighters ? 1 : 2; };
    const auto roll = [this](int n) { return static_cast<int>(s_.rng.rnd(static_cast<std::uint32_t>(n))); };

    // Themes 2 and 3: a second draw that may replace the first result.
    const auto second_roll = [&](int res) {
        const int r = roll(20);
        if (r < 6) {
            if (r < 2) {
                return r == 1 ? (a ? 0 : 3) : res;
            }
            if (r == 2) {
                return 3;
            }
            if (r == 3) {
                return fighters ? 4 : fallback_a();
            }
            return one_or_two();
        }
        if (r <= 7) {
            return 2;
        }
        if (r < 0xC) {
            return specials ? 6 : one_or_two();
        }
        if (r <= 0xF) {
            return specials ? 6 : 2;
        }
        if (r <= 0x11) {
            return devices ? 5 : one_or_two();
        }
        if (r <= 0x14) {
            return devices ? 5 : 2;
        }
        return res;
    };

    if (theme == 0 || theme == 100) {
        const int r = roll(20);
        if (r < 0x10) {
            if (r < 1) {
                return 0;
            }
            if (r < 0xE) {
                return a ? 0 : 3;
            }
            if (r == 0xE) {
                return 3;
            }
            return fighters ? 4 : fallback_a();
        }
        if (r == 0x10) {
            return fighters ? 1 : fallback_a();
        }
        if (r < 0x12) {
            return 2;
        }
        if (r <= 0x13) {
            return specials ? 6 : fallback_a();
        }
        if (r == 0x14) {
            return devices ? 5 : fallback_a();
        }
        return 0;
    }
    if (theme == 1) {
        const int r = roll(20);
        if (r < 3) {
            if (r < 1) {
                return 0;
            }
            if (r > 1) {
                return 3;
            }
            return a ? 0 : 3;
        }
        if (r <= 0xF) {
            if (fighters) {
                return 4;
            }
            return a ? 0 : 3;
        }
        if (r < 0x13) {
            return one_or_two();
        }
        if (r == 0x13) {
            return specials ? 6 : one_or_two();
        }
        if (r == 0x14) {
            return devices ? 5 : one_or_two();
        }
        return 0;
    }
    if (theme == 2) {
        const int r = roll(20);
        int res = 0;
        if (r < 0xF) {
            if (r < 1) {
                res = 0;
            } else if (r > 1) {
                res = 3;
            } else {
                res = a ? 0 : 3;
            }
        } else if (r == 0xF) {
            res = fighters ? 4 : 3;
        } else if (r < 0x13) {
            res = 2;
        } else if (r == 0x13) {
            res = specials ? 6 : 2;
        } else if (r == 0x14) {
            res = devices ? 5 : 2;
        }
        return second_roll(res);
    }
    if (theme == 3) {
        return second_roll(0);
    }
    return 0;
}

// A special is not taken with one that excludes it, and some need a shield.
bool ShipDesign::special_legal(const RecordTable& design, int sid) const {
    for (int bit = 0; bit < 0x27; ++bit) {
        if (((design.u8(0, kDSpecials + (bit >> 3)) >> (bit & 7)) & 1) != 0) {
            for (int c = 13; c < 19; ++c) {
                if (at(r_.special, bit, c) == sid) {
                    return false;
                }
            }
        }
    }
    if (design.u8(0, kDShield) == 0) {
        for (const int s : kShieldOnly) {
            if (s == sid) {
                return false;
            }
        }
    }
    return true;
}

// ---- helpers ------------------------------------------------------------------------------------------------------
// The tier of a technology's research field, and the best tier of one kind of technology an empire knows.
int ShipDesign::tier_of(int tech) const {
    if (tech < 0 || tech >= kResearchApps) {
        ++faults_;
        return 0;
    }
    const int f = s16(r_.app_field[static_cast<std::size_t>(tech)]);
    if (f < 0) {
        return 0;
    }
    if (f >= kResearchFields) {
        ++faults_;
        return 0;
    }
    return r_.field_tier[static_cast<std::size_t>(f)];
}

int ShipDesign::tier_known(int p, int kind) const {
    // The original ignores its player argument and always reads empire 0's technologies.
    const int who = r_.fix_tech_of_player_zero ? p : 0;
    int best = 0;
    for (int t = 0; t < kResearchApps; ++t) {
        if (r_.app_kind[static_cast<std::size_t>(t)] == kind && known(who, t)) {
            best = std::max(best, tier_of(t));
        }
    }
    return best;
}

// The empire the AI arms against: the first one whose kPlEmpireFlag byte is 0. With fix.ai.design_rival one that empire
// `p` has met, the worst conflict first; with nobody met its own technologies are the measure (#1742).
int ShipDesign::rival(int p) const {
    if (r_.fix_design_rival) {
        constexpr int kContact = 0x584, kTreaty = 0x627, kFirstConflict = 4, kWar = 6;
        int best = p;
        int worst = -1;
        for (int q = 0; q < s_.num_players; ++q) {
            if (q == p || s_.players.u8(q, kPlEmpireFlag) != 0 || s_.players.u8_of(p, kContact, q) == 0) {
                continue;
            }
            const int treaty = s_.players.u8_of(p, kTreaty, q);
            const int conflict = treaty >= kFirstConflict && treaty <= kWar ? treaty : 0;
            if (conflict > worst) {
                best = q;
                worst = conflict;
            }
        }
        return best;
    }
    int q = 0;
    while (s_.players.u8(q, kPlEmpireFlag) != 0) {
        ++q;
        if (q > 64) {
            ++faults_;
            return 0;
        }
    }
    return q;
}

std::int64_t ShipDesign::shield_level_of(int q) const {
    return at(r_.shield, look_shield(q), 13);
}

// The space a shield takes on a hull, after miniaturization.
std::int64_t ShipDesign::shield_space(int p, int shield, int hull) const {
    int sp = s16(at(r_.shield, shield, 1 + hull));
    if (shield > 0 && sp == 0) {
        sp = 1;
    }
    return space_given_m(sp, tech_level(p, static_cast<int>(at(r_.shield, shield, 0))), 0);
}

// Stable sort of weapon ids by tier, lowest first.
void ShipDesign::sort_by_tier(std::vector<int>& ids, std::vector<int>& tiers) const {
    bool again = true;
    while (again) {
        again = false;
        for (std::size_t i = 0; i + 1 < ids.size(); ++i) {
            if (tiers[i + 1] < tiers[i]) {
                std::swap(tiers[i], tiers[i + 1]);
                std::swap(ids[i], ids[i + 1]);
                again = true;
            }
        }
    }
}

// Writes a weapon slot: header, count, and a stack split over further slots above `limit`.
void ShipDesign::put_header(RecordTable& d, int c, const DesignHeader& h) {
    const int o = kSlot0 + 8 * c;
    d.w16(0, o, h.id & 0xFFFF);
    d.w8(0, o + 4, h.arc & 0xFF);
    d.w16(0, o + 5, h.mods & 0xFFFF);
    d.w8(0, o + 7, h.ammo & 0xFF);
}

void ShipDesign::put_counts(RecordTable& d, int c, int n) {
    const int o = kSlot0 + 8 * c;
    d.w8(0, o + 2, n & 0xFF);
    d.w8(0, o + 3, n & 0xFF);
}

std::int64_t ShipDesign::fill_stack(RecordTable& d, int& ctr, std::int64_t n, int limit, const DesignHeader& h) {
    std::int64_t used = 0;
    while (n > limit && ctr < 8) {
        put_counts(d, ctr, limit);
        used += limit;
        ++ctr;
        n -= limit;
        if (ctr < 8) {
            put_header(d, ctr, h);
        }
    }
    if (ctr < 8) {
        put_counts(d, ctr, static_cast<int>(n));
        used += n;
    }
    ++ctr;
    return used;
}

// ---- wish lists ---------------------------------------------------------------------------------------------------
// Entries of one wish list: (component, kind: 0 special, else weapon).
std::vector<std::pair<int, int>> ShipDesign::wish_list(int n) const {
    std::vector<std::pair<int, int>> out;
    for (int i = 0; i < kDesignAiWishes; ++i) {
        if (at(r_.ai_wish, i, 0) == n) {
            out.emplace_back(static_cast<int>(at(r_.ai_wish, i, 1)), static_cast<int>(at(r_.ai_wish, i, 2)));
        }
    }
    return out;
}

// Adds the wished specials and weapons that are known and fit; returns the space used.
std::int64_t ShipDesign::add_wishes(int p, RecordTable& d, int& ctr, const std::vector<std::pair<int, int>>& list,
                                    std::int64_t budget) const {
    std::int64_t total = 0;
    bool dup = false;
    const int hull = d.u8(0, kDHull);
    for (const auto& [ident, kind] : list) {
        if (kind == 0) {
            const int tech = static_cast<int>(at(r_.special, ident, 0));
            if (!known(p, tech)) {
                continue;
            }
            if (!special_legal(d, ident)) {
                continue;
            }
            if (s_.players.u8(p, kPlSpecialBlock) != 0 && ident == 0x1F) {
                continue;
            }
            const std::int64_t lvl = tech_level(p, tech);
            const std::int64_t sp = space_given_m(s16(at(r_.special, ident, 1 + hull)), lvl, mini_category(tech));
            if (s16(sp) < s16(budget)) {
                const int o = kDSpecials + (ident >> 3);
                d.w8(0, o, d.u8(0, o) | (1 << (ident & 7)));
                total += sp;
                budget -= sp;
            }
        } else {
            if (ctr >= 8) {
                continue;
            }
            if (ident == 0x21) {
                for (int j = 0; j < ctr; ++j) {
                    if (d.i16(0, kSlot0 + 8 * j) == 0x21) {
                        dup = true;
                    }
                }
            }
            if (!known(p, static_cast<int>(at(r_.weapon, ident, 0))) || dup) {
                continue;
            }
            std::int64_t sp1 = weapon_space(p, ident, 1, 0x10, 1, 0);
            std::int64_t n = cdiv(s16(budget), sp1);
            if (ident == 0x21 && hull * 10 < s16(n)) {
                n = hull * 10;
            }
            std::int64_t used = 0;
            if (s16(n) > 0) {
                n = s16(n);
                const DesignHeader h{ident, 0x10, 0, 1};
                put_header(d, ctr, h);
                used = fill_stack(d, ctr, n, kLimitDefault, h);
            }
            sp1 = weapon_space(p, ident, 1, 0x10, 1, 0);
            total += sp1 * used;
            budget -= sp1 * used;
        }
    }
    OPENMOO2_LOG_TRACE("sim", "ship design AI: empire {}: wish list of {} entries used {} space, {} slots filled", p,
                       list.size(), total, ctr);
    return total;
}

// The wish list of the empire's second theme byte.
std::int64_t ShipDesign::add_theme_specials(int p, RecordTable& d, int& ctr, std::int64_t budget) const {
    const int lst = theme_list(s_.players.u8(p, kPlTheme2));
    if (lst < 0) {
        return 0;
    }
    return add_wishes(p, d, ctr, wish_list(lst), budget);
}

// ---- fighters, bombs, missiles ------------------------------------------------------------------------------------
// One stack of the best fighter that fits.
std::int64_t ShipDesign::add_fighters(int p, RecordTable& d, int& ctr, std::int64_t budget) const {
    int fid = 0x1F;
    constexpr std::array<int, 2> ids{0x1D, 0x1E};
    for (std::size_t k = 0; k < 2; ++k) {
        if (known(p, kFighterTechs[k]) && cdiv(s16(budget), weapon_space(p, ids[k], 1, 0x10, 1, 0)) > 0) {
            fid = ids[k];
            break;
        }
    }
    const std::int64_t n = s16(cdiv(s16(budget), weapon_space(p, fid, 1, 0x10, 1, 0)));
    std::int64_t used = 0;
    if (n > 0 && fid != 0 && ctr < 8) {
        const DesignHeader h{fid, 0x10, 0, 1};
        put_header(d, ctr, h);
        used = fill_stack(d, ctr, n, kLimitFighters, h);
    }
    // the original always prices the last fighter (id 0x1F) here, not the one it chose (fix.ai.fighter_space)
    const int priced = r_.fix_fighter_space ? fid : 0x1F;
    OPENMOO2_LOG_TRACE("sim", "ship design AI: empire {}: {} fighters of weapon {}", p, used, fid);
    return used * weapon_space(p, priced, 1, 0x10, 1, 0);
}

// The weakest bomb that is good enough against the rival, else the strongest.
int ShipDesign::bomb_choice(int p) const {
    std::vector<int> ids;
    std::vector<int> tiers;
    for (int i = 1; i < 0x28; ++i) {
        if (at(r_.weapon, i, 1) == 3 && (at(r_.weapon_flags, i, 0) & 0x80) == 0 &&
            known(p, static_cast<int>(at(r_.weapon, i, 0)))) {
            ids.push_back(i);
            tiers.push_back(tier_of(static_cast<int>(at(r_.weapon, i, 0))));
        }
    }
    if (ids.empty()) {
        return 0;
    }
    sort_by_tier(ids, tiers);
    const int q = rival(p);
    const std::int64_t cutoff =
        (static_cast<std::int64_t>(tier_known(q, 0x21)) * 2 + kBombCutoffAdd) / 3 + tier_known(q, 10);
    std::size_t i = 0;
    while (i < ids.size()) {
        const std::int64_t lvl =
            std::min<std::int64_t>(5, s16(mini_level(p, static_cast<int>(at(r_.weapon, ids[i], 0)))));
        if (tiers[i] + lvl < s16(cutoff)) {
            ++i;
        } else {
            break;
        }
    }
    OPENMOO2_LOG_TRACE("sim", "ship design AI: empire {}: bomb choice out of {} against tier cutoff {}", p, ids.size(),
                       cutoff);
    return i == ids.size() ? ids.back() : ids[i];
}

// One stack of bombs; its space is not taken from what is left.
std::int64_t ShipDesign::add_bombs(int p, RecordTable& d, int& ctr, std::int64_t budget) const {
    const int bid = bomb_choice(p);
    const std::int64_t sp = weapon_space(p, bid, 1, 1, 0, 0);
    const std::int64_t n = s16(cdiv(s16(budget), sp));
    std::int64_t used = 0;
    if (n > 0 && ctr < 8 && bid != 0) {
        const DesignHeader h{bid, 0x10, 0, 10};
        put_header(d, ctr, h);
        used = fill_stack(d, ctr, n, kLimitDefault, h);
    }
    OPENMOO2_LOG_TRACE("sim", "ship design AI: empire {}: {} bombs of weapon {}", p, used, bid);
    return weapon_space(p, bid, 1, 1, 0, 0) * used;
}

// The missile with the best damage per space against the rival's shield, with its modifiers.
std::pair<int, int> ShipDesign::missile_choice(int p, int hull, std::int64_t budget, int& ammo, int difficulty) const {
    std::vector<int> ids;
    std::vector<int> tiers;
    std::vector<int> mods;
    for (int i = 1; i < 0x28; ++i) {
        const auto kind = at(r_.weapon, i, 1);
        if ((kind == 1 || kind == 2) && known(p, static_cast<int>(at(r_.weapon, i, 0)))) {
            ids.push_back(i);
            tiers.push_back(tier_of(static_cast<int>(at(r_.weapon, i, 0))));
            mods.push_back(0);
        }
    }
    if (ids.empty()) {
        return {0, 0};
    }
    sort_by_tier(ids, tiers);
    const int q = rival(p);
    const std::int64_t shield = shield_level_of(q);
    const int q_tier = tier_known(q, 0x1C);
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const int tech = static_cast<int>(at(r_.weapon, ids[i], 0));
        if (s16(at(r_.weapon, ids[i], 5)) < shield + 4) {
            ids[i] = 0;
            tiers[i] = 0;
            mods[i] = 0;
            continue;
        }
        const std::int64_t lvl = std::min<std::int64_t>(5, s16(mini_level(p, tech)));
        int m = mods[i];
        if (q_tier > 0 && lvl > 0) {
            m += 0x400;
        }
        if (lvl > 0) {
            m += 0x5820;
        }
        if (lvl > 1) {
            m += 0x300;
        }
        if (state_of(p, kTechMissileDefence) == 3 && lvl > 1) {
            m += 0x2000;
        }
        mods[i] = (m & static_cast<int>(at(r_.weapon_flags, ids[i], 2))) & 0xFFFF;
    }
    const std::size_t n = ids.size();
    OPENMOO2_LOG_TRACE("sim", "ship design AI: empire {}: {} missiles known, rival {} shield level {}", p, n, q,
                       shield);
    if (difficulty < 2) {
        return {ids.back(), 0};
    }
    int wid = 0;
    int m = 0;
    if (n == 1) {
        wid = ids[0];
        m = mods[0];
    } else {
        std::int64_t best = 0;
        std::size_t bi = 0;
        for (std::size_t i = 0; i < n; ++i) {
            if (ids[i] != 0) {
                const std::int64_t sp = weapon_space(p, ids[i], 1, 1, 5, 0);
                const int stock = kDesignRacks[1];
                const int shots = at(r_.weapon, ids[i], 1) == 1 ? r_.shots_for_rack(stock) : stock;
                const std::int64_t v = cdiv((s16(at(r_.weapon, ids[i], 5)) - shield) * 10 * shots, sp * stock);
                if (v > best) {
                    best = v;
                    bi = i;
                }
            }
        }
        wid = ids[bi];
        m = mods[bi] & 0x7FF9;
        // A small hull must still hold a minimum number: modifiers are dropped until it does.
    }
    int mn = 0;
    if (hull >= 0 && hull < 6) {
        mn = s16(r_.ai_hull_min[static_cast<std::size_t>(hull)]);
    } else {
        ++faults_;
    }
    const auto is_short = [&] { return s16(cdiv(s16(budget), weapon_space(p, wid, 1, 1, ammo, s16(m)))) < mn; };
    if (is_short()) {
        if (ammo > 5) {
            ammo = 5;
        }
        if (is_short()) {
            if ((m & 0x800) != 0) {
                m ^= 0x800;
            }
            if (is_short()) {
                if ((m & 0x1000) != 0) {
                    m ^= 0x1000;
                }
            }
        }
    }
    OPENMOO2_LOG_TRACE("sim", "ship design AI: empire {}: missile {} with modifiers {} and ammunition {}", p, wid, m,
                       ammo);
    return {wid, m};
}

// One stack of missiles.
std::int64_t ShipDesign::add_missiles(int p, RecordTable& d, int& ctr, std::int64_t budget, int ammo,
                                      int difficulty) const {
    int am = ammo;
    const auto [wid, m] = missile_choice(p, d.u8(0, kDHull), budget, am, difficulty);
    if (wid == 0) {
        return 0;
    }
    ammo = am;
    const std::int64_t sp = weapon_space(p, wid, 1, 1, ammo, s16(m));
    const std::int64_t n = s16(cdiv(s16(budget), sp));
    if (n <= 0 || ctr >= 8) {
        return 0;
    }
    const DesignHeader h{wid, 0x10, m, ammo};
    put_header(d, ctr, h);
    const std::int64_t used = fill_stack(d, ctr, n, kLimitFighters, h);
    OPENMOO2_LOG_TRACE("sim", "ship design AI: empire {}: {} missiles of weapon {}", p, used, wid);
    return weapon_space(p, wid, 1, 1, ammo, s16(m)) * used;
}

// ---- beams --------------------------------------------------------------------------------------------------------
// The beam with the best damage per space among those that can be made small.
int ShipDesign::beam_favourite(int p) const {
    int best = 3;
    std::int64_t bv = 0;
    const std::int64_t need = at(r_.weapon_mod, 2, 0);
    for (int i = 0; i < 0x28; ++i) {
        const int tech = static_cast<int>(at(r_.weapon, i, 0));
        if (known(p, tech) && (at(r_.weapon_flags, i, 2) & 4) != 0 && at(r_.weapon, i, 1) == 0 &&
            s16(mini_level(p, tech)) >= need) {
            const std::int64_t sp = weapon_space(p, i, 1, 1, 1, 4);
            const std::int64_t v =
                kept16(r_.stop_sums, cdiv(s16(at(r_.weapon, i, 5)) * 100, sp) + s16(at(r_.weapon, i, 5)));
            if (v >= bv) {
                best = i;
                bv = v;
            }
        }
    }
    OPENMOO2_LOG_TRACE("sim", "ship design AI: empire {}: favourite beam {}", p, best);
    return best;
}

// Three beams with modifiers and arcs: [0] point defence, [1] normal, [2] heavy.
BeamChoice ShipDesign::beam_choice(int p, int hull, int difficulty) {
    BeamChoice out;
    std::vector<int> ids;
    std::vector<int> tiers;
    for (int i = 1; i < 0x28; ++i) {
        if (at(r_.weapon, i, 1) == 0 && known(p, static_cast<int>(at(r_.weapon, i, 0)))) {
            ids.push_back(i);
            tiers.push_back(tier_of(static_cast<int>(at(r_.weapon, i, 0))));
        }
    }
    const std::size_t n = ids.size();
    if (n == 0) {
        return out;  // the original returns here without touching the arcs
    }
    std::vector<int> A(n, 0);
    std::vector<int> B(n, 0);
    std::vector<int> C(n, 0);
    sort_by_tier(ids, tiers);
    const int q = rival(p);
    // Attack against defence estimate, which decides the accuracy modifiers.
    const int lk_computer = look_computer(p);
    const std::int64_t atk = s16(at(r_.computer, lk_computer, 7));
    const std::int64_t cb = s8(s_.players.u8(p, kPlAcc2));
    std::int64_t ref_shield = 0;
    std::int64_t drive_term = 0;
    if (s_.players.u8(p, kPlControl) == 100) {
        ref_shield = 1;
        drive_term = s8(at(r_.drive, 2, 15)) + 0x14;
    } else {
        ref_shield = shield_level_of(q);
        drive_term = s8(at(r_.drive, look_drive(q), 15)) * 5 + s8(s_.players.u8(q, kPlAcc1));
    }
    const std::int64_t base = (atk + cb) - drive_term;
    const std::int64_t alt = base + 0x19;
    // A, B, C: the modifier words each known beam would get in the three roles.
    const auto g = [this](int bit) { return at(r_.weapon_mod, bit, 0); };
    for (std::size_t i = 0; i < n; ++i) {
        const int tech = static_cast<int>(at(r_.weapon, ids[i], 0));
        const std::int64_t lvl = std::min<std::int64_t>(5, s16(mini_level(p, tech)));
        int sv = s16(base);
        if (g(4) <= lvl) {
            A[i] += 0x10;
            if (sv < 0x32) {
                sv = s16(alt);
                B[i] += 0x10;
                C[i] += 0x10;
            }
        }
        if (sv > 0 && g(5) <= lvl) {
            B[i] += 0x20;
            C[i] += 0x20;
        }
        if (sv >= 0 && g(7) <= lvl) {
            if (sv > 0x1E) {
                A[i] += 0x80;
            }
            B[i] += 0x80;
            C[i] += 0x80;
        }
        const int mask = static_cast<int>(at(r_.weapon_flags, ids[i], 2));
        A[i] = ((A[i] + 4) & mask) & 0xFFFF;
        if ((A[i] & 4) == 0) {
            A[i] = 0;
        }
        if (g(3) <= lvl) {
            B[i] += 8;
            C[i] += 8;
        }
        if (g(6) <= lvl) {
            B[i] += 0x40;
            C[i] += 0x40;
        }
        if (g(8) <= lvl) {
            B[i] += 0x100;
            C[i] += 0x100;
        }
        B[i] = (B[i] & mask) & 0xFFFF;
        C[i] = ((C[i] + 2) & mask) & 0xFFFF;
        if ((C[i] & 2) == 0) {
            C[i] = 0;
        }
    }
    // Easy levels take the last beam of each kind; else the best one by damage per space.
    const auto flag = [this](int id, int col) { return static_cast<int>(at(r_.weapon_flags, id, col)); };
    if (difficulty < 2) {
        int j = static_cast<int>(n) - 1;
        while (j >= 0 && (flag(ids[static_cast<std::size_t>(j)], 2) & 4) == 0) {
            --j;
        }
        out.id[0] = j < 0 ? 0 : ids[static_cast<std::size_t>(j)];
        out.mods[0] = j < 0 ? 0 : 4;
        out.id[1] = ids[n - 1];
        out.mods[1] = 0;
        j = static_cast<int>(n) - 1;
        while (j >= 0 && (flag(ids[static_cast<std::size_t>(j)], 2) & 2) == 0) {
            --j;
        }
        out.id[2] = j < 0 ? 0 : ids[static_cast<std::size_t>(j)];
        out.mods[2] = j < 0 ? 0 : 2;
    } else if (n == 1) {
        if ((flag(ids[0], 2) & 4) != 0) {
            out.id[0] = ids[0];
            out.mods[0] = A[0] & 0x7FFD;
        } else {
            out.id[0] = 0;
        }
        out.id[1] = ids[0];
        out.mods[1] = B[0] & 0x7FF9;
        if ((flag(ids[0], 2) & 2) != 0) {
            out.id[2] = ids[0];
            out.mods[2] = C[0] & 0x7FFB;
        } else {
            out.mods[2] = 0;
        }
    } else {
        const int fav = beam_favourite(p);
        std::size_t k = 0;
        while (k < n && ids[k] != fav) {
            ++k;
        }
        if (k < n) {
            out.id[0] = ids[k];
            out.mods[0] = A[k] & 0x7FFD;
        } else {
            out.id[0] = 0;
        }
        for (int slot = 0; slot < 2; ++slot) {
            const bool tier3 = slot == 1;
            const int mods_arg = tier3 ? 2 : 0;
            const std::vector<int>& arr = tier3 ? C : B;
            const int mask_out = tier3 ? 0x7FFB : 0x7FF9;
            const bool heavy_only = tier3 && r_.fix_heavy_mount;
            std::int64_t best = 0;
            std::size_t bi = 0;
            bool barred = false;  // a beam was left out
            for (std::size_t i = 0; i < n; ++i) {
                // The original also compares beams that take no heavy mount and sets the mount all the same (#1740).
                if (ids[i] == 0) {
                    continue;
                }
                if (heavy_only && (flag(ids[i], 2) & 2) == 0) {
                    barred = true;
                    continue;
                }
                const std::int64_t top5 = s16(at(r_.weapon, ids[i], 5));
                const std::int64_t sp = weapon_space(p, ids[i], 1, 1, 1, mods_arg);
                std::int64_t dmg = 0;
                if (tier3) {
                    const std::int64_t top = cdiv(top5 * 3, 2);
                    dmg = (flag(ids[i], 1) & 1) != 0 ? top : top - ref_shield;
                } else {
                    dmg = (flag(ids[i], 1) & 1) != 0 ? top5 : top5 - ref_shield;
                }
                std::int64_t v = cdiv(dmg * 10, sp);
                if ((flag(ids[i], 0) & 0x20) != 0) {
                    v = cdiv(v * 3, 2);
                }
                if ((flag(ids[i], 0) & 4) != 0) {
                    v = cdiv(v * 5, 4);
                }
                if ((flag(ids[i], 1) & 4) != 0) {
                    v = cdiv(v * 5, 4);
                }
                if ((flag(ids[i], 1) & 2) != 0) {
                    v *= 2;
                }
                if (!tier3 && (flag(ids[i], 0) & 0x10) != 0 && s_.players.u8(p, kPlTheme2) == 1) {
                    v *= 2;
                }
                if (v > best) {
                    best = v;
                    bi = i;
                }
            }
            if (barred && best == 0) {
                continue;  // no beam with the mount gets through the shield: the space goes to the next step
            }
            out.id[static_cast<std::size_t>(1 + slot)] = ids[bi];
            out.mods[static_cast<std::size_t>(1 + slot)] = arr[bi] & mask_out;
        }
    }
    // Arcs: drawn, more likely with many modifiers and on large hulls.
    out.arc = {1, 1, 1};
    const int tier = tier_known(p, 0x12);
    std::array<int, 3> cnt{};
    for (std::size_t k = 0; k < 3; ++k) {
        for (const int m : {8, 16, 32, 64, 128, 256}) {
            cnt[k] += (out.mods[k] & m) != 0 ? 1 : 0;
        }
    }
    const std::int64_t base_chance = s16(static_cast<std::int64_t>(0x14 - tier) * hull);
    const auto roll = [this](int v) { return static_cast<std::int64_t>(s_.rng.rnd(static_cast<std::uint32_t>(v))); };
    if (roll(100) < s16(base_chance) + cnt[0] * 0x14) {
        out.arc[0] = roll(100) < cnt[0] * 0x14 + cdiv(base_chance, 2) ? 0x10 : 2;
    }
    if (roll(100) < cdiv(base_chance, 2) + cnt[1] * 0x14) {
        out.arc[1] = 2;
    }
    if (roll(100) < cdiv(base_chance, 4) + cnt[2] * 0x14) {
        out.arc[2] = 2;
    }
    OPENMOO2_LOG_TRACE("sim", "ship design AI: empire {}: beams {} {} {}, modifiers {} {} {}, arcs {} {} {}", p,
                       out.id[0], out.id[1], out.id[2], out.mods[0], out.mods[1], out.mods[2], out.arc[0], out.arc[1],
                       out.arc[2]);
    return out;
}

// One stack of the beam of role `code`.
std::int64_t ShipDesign::add_beams(int p, RecordTable& d, int& ctr, std::int64_t budget, int code, int difficulty) {
    BeamChoice c = beam_choice(p, d.u8(0, kDHull), difficulty);
    c.mods[0] |= 4;
    c.mods[2] |= 2;
    const auto k = static_cast<std::size_t>(code);
    const int wid = c.id[k];
    const int m = c.mods[k];
    const int a = c.arc[k];
    const std::int64_t sp = weapon_space(p, wid, 1, a, 0, m);
    const std::int64_t n = s16(cdiv(s16(budget), sp));
    if (n <= 0 || ctr >= 8 || wid == 0) {
        return 0;
    }
    const DesignHeader h{wid, a, m, 0};
    put_header(d, ctr, h);
    const std::int64_t used = fill_stack(d, ctr, n, kLimitDefault, h);
    OPENMOO2_LOG_TRACE("sim", "ship design AI: empire {}: {} beams of weapon {} in role {}", p, used, wid, code);
    return weapon_space(p, wid, 1, a, 0, m) * used;
}

// Names: the text of the design (at most 15 bytes) and the pick from the player's ship name list.
// ---- names ----------------------------------------------------------------------------------------------------------
void ShipDesign::put_name(RecordTable& d, const std::string& name) {
    const std::size_t n = std::min<std::size_t>(name.size(), 15);
    for (std::size_t i = 0; i < n; ++i) {
        d.w8(0, static_cast<int>(i), static_cast<unsigned char>(name[i]));
    }
    d.w8(0, static_cast<int>(n), 0);
}

void ShipDesign::name_from_race_list(int p, RecordTable& d) const {
    // The race byte of the player times 48, plus 8 per hull class and the picture's low three bits.
    const std::size_t index = static_cast<std::size_t>(s_.players.u8(p, 0x25)) * 48 +
                              static_cast<std::size_t>(d.u8(0, kDHull)) * 8 +
                              static_cast<std::size_t>(d.u8(0, kDPicture) & 7);
    if (s_.ship_names != nullptr && index < s_.ship_names->size()) {
        put_name(d, (*s_.ship_names)[index]);
    }
}

// Designs one ship of an empire on a hull: clears the record, fits the drive, shield, computer and armour, then runs
// the steps of the drawn kind, and prices it.
// ---- the main routine ---------------------------------------------------------------------------------------------
void ShipDesign::ai_design_ship(int p, RecordTable& d, int hull, int no_design_global, int difficulty,
                                const std::vector<std::string>& hull_names) {
    const auto roll = [this](int n) { return static_cast<int>(s_.rng.rnd(static_cast<std::uint32_t>(n))); };
    int kind = ai_design_class(p, no_design_global);
    if (hull == 5 && state_of(p, 174) == 3 && roll(4) < 4) {
        kind = 6;
    }
    if (state_of(p, 30) == 3 && hull > 3 && roll(4) < 4) {
        kind = 6;
    }
    for (int i = 0; i < 0x63; ++i) {
        d.w8(0, i, 0);
    }
    if (hull == 5 && !hull_names.empty() && hull_names.size() > 5) {
        const std::string& nm = hull_names[5];
        for (std::size_t i = 0; i < nm.size(); ++i) {
            d.w8(0, static_cast<int>(i), static_cast<unsigned char>(nm[i]));
        }
        d.w8(0, static_cast<int>(nm.size()), 0);
    }
    int picture = 0x2B;
    if (hull != 5) {
        picture = (roll(8) + (hull << 3) - 1) & 0xFF;
    }
    d.w8(0, kDPicture, picture);
    d.w8(0, kDHull, hull);
    if (hull != 5) {
        name_from_race_list(p, d);
    }
    d.w8(0, 0x11, 0);
    d.w8(0, kDShield, look_shield(p) & 0xFF);
    d.w8(0, kDDrive, look_drive(p) & 0xFF);
    d.w8(0, kDFtl, ftl_speed(p, d.u8(0, kDDrive)) & 0xFF);
    d.w8(0, kDComputer, look_computer(p) & 0xFF);
    d.w8(0, kDArmour, look_armour(p) & 0xFF);
    // The hull space; the technology of state byte 25 adds half.
    std::int64_t space = s16(at(r_.hull, hull, 1));
    if (state_of(p, kTechFasterHull) == 3) {
        space = within16(r_.stop_sums, space + cdiv(space, 2));
        d.w8(0, kDSpecials, d.u8(0, kDSpecials) | (1 << 4));
    }
    space -= shield_space(p, d.u8(0, kDShield), d.u8(0, kDHull));
    // Kind 7 is the scout: name, one special, then the steps of kind 0.
    int ctr = 0;
    if (kind == 7) {
        put_name(d, s_.scout_name);  // the stock text replaces the name; the rest of a longer name stays behind it
        if (state_of(p, kTechStringSpecial) == 3) {
            d.w8(0, kDSpecials + 1, d.u8(0, kDSpecials + 1) | (1 << 3));  // special bit 11
            space -= space_given_m(s16(at(r_.special, 11, 1)), mini_level(p, 0x3F), mini_category(0x3F));
        }
        kind = 0;
    }
    const int row = 6 * kind + hull;
    std::int64_t esi = 0;
    const int q = rival(p);
    // Each step gets its weight's share of the space plus what earlier steps left.
    for (const StepRow& st : steps()[static_cast<std::size_t>(kind)]) {
        const std::int64_t wt = at(r_.ai_weights, row, st.col);
        if (wt == -1) {
            continue;
        }
        const int rnd = st.step == Step::beam && (st.col == 9 || st.col == 10) ? kRoundShare : 0;
        esi = kept16(r_.stop_sums, esi) + cdiv(wt * kept16(r_.stop_sums, space) + rnd, 100);
        const std::int64_t b = kept16(r_.stop_sums, esi);
        switch (st.step) {
            case Step::theme:
                esi -= add_theme_specials(p, d, ctr, b);
                break;
            case Step::wish: {
                const bool use_b = tier_known(q, 0x1A) >= tier_known(q, 0x15);
                esi -= add_wishes(p, d, ctr, wish_list(kListShieldCompare[use_b ? 0 : 1]), b);
                break;
            }
            case Step::fighters:
                esi -= add_fighters(p, d, ctr, b);
                break;
            case Step::bombs:
                (void)add_bombs(p, d, ctr, b);
                break;
            case Step::list:
                esi -= add_wishes(p, d, ctr, wish_list(st.arg), b);
                break;
            case Step::devices: {
                std::vector<std::pair<int, int>> dev;
                for (int i = 0; i < kDesignAiDevices; ++i) {
                    dev.emplace_back(static_cast<int>(at(r_.ai_devices, i, 0)),
                                     static_cast<int>(at(r_.ai_devices, i, 1)));
                }
                esi -= add_wishes(p, d, ctr, dev, b);
                break;
            }
            case Step::ammo:
                esi -= add_missiles(p, d, ctr, b, st.arg, difficulty);
                break;
            case Step::beam:
                esi -= add_beams(p, d, ctr, b, st.arg, difficulty);
                break;
        }
    }
    d.w8(0, kDSpeed, at(r_.drive, d.u8(0, kDDrive), 13 + hull) & 0xFF);
    d.w8(0, kDOwner, p & 0xFF);
    const std::int64_t cost = cost_of_design(p, d);
    d.w16(0, kDCost, cost & 0xFFFF);
    d.w16(0, kDStardate, s_.stardate & 0xFFFF);
    OPENMOO2_LOG_DEBUG("sim", "ship design AI: empire {} designs hull {} as kind {}: cost {}, {} weapon slots", p, hull,
                       kind, cost, ctr);
}

// ---- design screen ------------------------------------------------------------------------------------------------
// Which modifier bits a weapon kind can take.
bool ShipDesign::mod_bit_allowed(int weapon_id, int bit) const {
    if (weapon_id < 0) {
        return false;
    }
    constexpr std::array<std::uint32_t, 3> masks{0x1FE, 0x3E00, 0x6520};  // beam, missile, torpedo
    const auto kind = at(r_.weapon, weapon_id, 1);
    if (kind >= static_cast<std::int64_t>(masks.size())) {
        return false;
    }
    return ((masks[static_cast<std::size_t>(kind)] >> (static_cast<std::uint32_t>(bit) & 31U)) & 1U) != 0;
}

// The space of one weapon with one more arc or modifier bit, for the design screen.
std::int64_t ShipDesign::preview_arc_space(int weapon_id, int bit, int ammo, int mods) const {
    if (weapon_id < 0) {
        return 0;
    }
    return weapon_space(s_.current, weapon_id, 1, s16(1 << (bit & 31)), s16(ammo), s16(mods));
}

std::int64_t ShipDesign::preview_mod_space(int weapon_id, int bit, const std::array<int, 15>& flags, int arc,
                                           int ammo) const {
    if (weapon_id < 0) {
        return 0;
    }
    int mods = 0;
    for (int i = 0; i < 15; ++i) {
        if (flags[static_cast<std::size_t>(i)] == 1) {
            mods |= 1 << i;
        }
    }
    mods |= 1 << (bit & 31);
    return weapon_space(s_.current, weapon_id, 1, arc, s16(ammo), s16(mods));
}

// The design screen's limits: BUILD button, one more weapon.
bool ShipDesign::build_button_exists(const RecordTable& t) {
    return g32(t, kTHullSpace) >= g32(t, kTSpaceUsed);
}

bool ShipDesign::count_increment_fits(const RecordTable& t, int slot) const {
    const std::int64_t one = weapon_space(s_.current, g16(t, kTWId + 2 * slot), 1, t.u8(0, kTWArc + slot),
                                          t.u8(0, kTWAmmo + slot), g16(t, kTWMods + 2 * slot));
    return s16(one) + g32(t, kTSpaceUsed) <= g32(t, kTHullSpace);
}

// Late in the game a computer empire refits one waiting ship to the current design, when a draw says so.
int ShipDesign::ai_ship_upgrade_cheat(int p, RecordTable& queue, RecordTable& stars, const RecordTable& enroute_human,
                                      int empire_colonies, int difficulty, int stardate, int no_design_global,
                                      const std::vector<std::string>& hull_names) {
    constexpr int kMinStardate = 0x88DB;
    constexpr int kPopMin = 8;
    constexpr int kColoniesMin = 2;
    constexpr int kSafeTurns = 3;
    const int count = queue.i16(0, 0);
    if (stardate <= kMinStardate || count == 0) {
        return 0;
    }
    const int last = 2 + 6 * (count - 1);
    const std::uint64_t extra = queue.u32(0, last + 2);
    if (difficulty < 0 || difficulty >= 5) {
        ++faults_;
        return 0;
    }
    const std::uint64_t limit =
        (2 * (static_cast<std::uint64_t>(r_.ai_refit_chance[static_cast<std::size_t>(difficulty)]) + extra)) &
        0xFFFFFFFFULL;
    int chance = s_.rng.rnd(900) <= limit ? 1 : 0;
    if (empire_colonies < kColoniesMin) {
        chance = 0;
    } else if (s_.rng.rnd(static_cast<std::uint32_t>(
                   static_cast<std::int32_t>(static_cast<std::int16_t>(s_.players.u16(p, 0xA6))))) <= kPopMin) {
        chance = 0;
    }
    OPENMOO2_LOG_TRACE("sim", "ship design AI: refit draw of empire {}: chance {} ({} waiting ships)", p, chance,
                       count);
    int done = 0;
    int cnt = count;
    int i = count;
    // From the last entry down: skips ships whose star is threatened or seen by others.
    while (i != 0 && chance != 0) {
        --i;
        const int e = 2 + 6 * i;
        const int sh = queue.i16(0, e);
        const int rec = sh * kDesignShipRecord;
        const int star = s_.ships.i16(0, rec + 0x65);
        if (enroute_human.u8(0, star * 10 + kSafeTurns) != 0) {
            continue;
        }
        if ((stars.mask(star, 0x38) & ~(1 << (p & 31))) != 0) {
            continue;
        }
        const int hull = s_.ships.u8(0, rec + kDHull);
        if (hull < 5) {
            const int o = slot_off(p, hull);
            for (int k = 0; k < kDesignRecord; ++k) {
                s_.ships.w8(0, rec + k, s_.players.u8(0, o + k));
            }
        } else {
            RecordTable d(0x100, 1);
            for (int k = 0; k < kDesignShipRecord; ++k) {
                d.w8(0, k, s_.ships.u8(0, rec + k));
            }
            if (r_.fix_largest_class_simple && s_.tactical_off != 0) {
                strategic_design(d, p, 5, hull_names);
            } else {
                ai_design_ship(p, d, 5, no_design_global, difficulty, hull_names);
            }
            for (int k = 0; k < 0x63; ++k) {
                s_.ships.w8(0, rec + k, d.u8(0, k));
            }
            if (hull_names.size() > 5) {
                const std::string& nm = hull_names[5];
                for (std::size_t k = 0; k < nm.size(); ++k) {
                    s_.ships.w8(0, rec + static_cast<int>(k), static_cast<unsigned char>(nm[k]));
                }
                s_.ships.w8(0, rec + static_cast<int>(nm.size()), 0);
            }
        }
        --cnt;
        queue.w16(0, 0, cnt & 0xFFFF);
        const int n = (cnt - i) * 6;
        for (int k = 0; k < n; ++k) {
            queue.w8(0, e + k, queue.u8(0, e + 6 + k));
        }
        --chance;
        OPENMOO2_LOG_DEBUG("sim", "ship design AI: empire {} refits ship {} (hull {})", p, sh, hull);
        ++done;
    }
    return done;
}

// The price of a refit: twice the cost difference, at least a quarter of the hull's cost.
std::int64_t ShipDesign::refit_price(int ship_hull, int new_cost, int old_cost) const {
    const std::int64_t quarter = cdiv(s16(at(r_.hull, ship_hull, 0)), 4);
    const std::int64_t diff2 = (static_cast<std::int64_t>(s16(new_cost)) - s16(old_cost)) * 2;
    return stopped(quarter < diff2 ? diff2 : quarter) & 0xFFFF;
}

}  // namespace openmoo2::sim
