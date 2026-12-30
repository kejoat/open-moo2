// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Diplomacy: tech swap, the choice of a peace partner, the offer assembly, the war-time talk, the AI's own wishes, the
// ask of the human and the answer to a proposal (docs/re/diplomacy.md sections 6.7 to 6.9). A port of
// original/tools/diplomacy_talk.py; the order of the random draws is part of the contract.
#include <algorithm>

#include "diplomacy_math.hpp"
#include "economy_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/diplomacy.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "watcom_sort.hpp"

namespace openmoo2::sim {

using namespace dipmath;
using I = Diplomacy::I;
using namespace dip;

namespace {
constexpr I kTechMax = 0xC343CB00LL;  // upper bound the offer assembly passes to the tech list (no limit in practice)
constexpr int kApps = 0xCC;           // the techs the diplomacy code looks at: ids 0..0xCB
}  // namespace

// `i` may still be asked by `a` with the council in view: `a` has voted for nobody and `i` not for `a`.
bool Diplomacy::council_free(int a, int i) const {
    if (i8(i, kCouncilVote) == a) {
        return false;
    }
    return i8(a, kCouncilVote) == -1;
}

// Entry f + 1 of the research cost table's tier byte (entry 0 is the byte before the table: 0).
I Diplomacy::tier_rank(I f) const {
    return f >= 0 && f < kResearchFields ? res_.field_tier[static_cast<std::size_t>(f)] : 0;
}

// Gives empire `p` the technology, through the hook (with the recalculations) or the research port alone.
void Diplomacy::gain_tech(int p, int app) {
    if (s_.hooks.gain_tech) {
        const auto gain = s_.hooks.gain_tech;  // a copy: the call may exchange the hooks
        gain(p, app);
    } else if (!tech_.gain_app(p, app)) {
        OPENMOO2_LOG_TRACE("sim", "diplomacy: empire {} cannot gain technology {}", p, app);
        failed_ = true;
    }
}

// ---- tech swap ------------------------------------------------------------------------------------------------------
// The research cost of the application's field; applications of kind 0x27 count 1000-fold.
I Diplomacy::tech_price(int k) const {
    // The model indexes with the field id, a negative one counts from the end of the table.
    I f = res_.app_field[static_cast<std::size_t>(k)];
    if (f < 0) {
        f += kResearchFields;
    }
    I v = res_.field_cost[static_cast<std::size_t>(f)];
    if (res_.app_kind[static_cast<std::size_t>(k)] == 0x27) {
        v = u32(v * 1000);
    }
    return v;
}

// Computer empires in contact trade their dearest missing technologies, each empire every n-th turn.
void Diplomacy::tech_swap() {
    for (int i = 0; i < n(); ++i) {
        if (human(i) || u8(i, kPickB2) != 0) {
            continue;
        }
        if (stardate() - cdiv(stardate(), n()) * n() != i) {
            continue;
        }
        for (int j = 0; j < n(); ++j) {
            if (j == i || human(j) || u8(j, kPickB2) != 0) {
                continue;
            }
            if (u8(i, kContact, j) == 0) {
                continue;
            }
            if (!(rnd(100) < i8(i, kAtt, j) + 50)) {
                continue;
            }
            if (rnd(4) > difficulty()) {
                continue;
            }
            int best_i = -1;
            int best_j = -1;
            I val_i = 0;
            I val_j = 0;
            for (int k = 1; k < kApps; ++k) {
                if (u8(i, kAppState + k) == 3 && u8(j, kAppState + k) != 3 && tech_.may_get(j, k)) {
                    const I v = tech_price(k);
                    if (v > val_i) {
                        val_i = v;
                        best_i = k;
                    }
                }
                if (u8(j, kAppState + k) == 3 && u8(i, kAppState + k) != 3 && tech_.may_get(i, k)) {
                    const I v = tech_price(k);
                    if (v > val_j) {
                        val_j = v;
                        best_j = k;
                    }
                }
            }
            if (best_i != -1 && best_j != -1) {
                gain_tech(i, best_j);
                gain_tech(j, best_i);
                OPENMOO2_LOG_DEBUG("sim", "diplomacy: computer empires {} and {} swap technologies {} and {}", i, j,
                                   best_i, best_j);
            }
        }
    }
}

// ---- choice of a peace partner
// ----------------------------------------------------------------------------------------
// The empire a computer empire wants peace with because it is weak or busy elsewhere, -1 none.
I Diplomacy::peace_partner(int a) {
    if (human(a) || stardate() - 35000 < 0x96) {
        return -1;
    }
    I maxpop = 1;
    for (int i = 0; i < n(); ++i) {
        if (i != a && u8(i, kElim) == 0 && i16(i, kPop) > maxpop) {
            maxpop = i16(i, kPop);
        }
    }
    I cnt = 0;
    I tot = 0;
    for (int x = 0; x < n(); ++x) {
        if (x != a && u8(a, kContact, x) == 1 && u8(x, kElim) == 0) {
            ++cnt;
            tot = s32(tot + i32(a, kPower, x));
        }
    }
    const I avg = cnt > 0 ? cdiv(tot, cnt) : tot;
    const I s1 = cdiv(i16(a, kPop) * 100, maxpop);
    const I s2 = cdiv(s32(avg * 100), maxpop);
    I score = 0;
    if (s1 < 26 || s2 < 26) {
        score = 5;
        if (s1 < 26) {
            score = cdiv(s32((26 - s1) * score), 12);
        }
        if (s2 < 26) {
            score = cdiv(s32((26 - s2) * score), 12);
        }
    }
    const I pop = std::max<I>(1, i16(a, kPop));
    I sv = 0;
    for (int x = 0; x < n(); ++x) {
        if (x != a) {
            sv = s16(sv + i16(a, kV6FF, x));
        }
    }
    const I den = pop + sv;
    const I v = cdiv(cdiv(s32(sv * sv * 100), den), den);
    if (v > score) {
        score = v;
    }
    OPENMOO2_LOG_TRACE(
        "sim", "diplomacy: peace wish of empire {}: score {} (population {}% of the largest, average power {}%)", a,
        score, s1, s2);
    if (score < rnd(100)) {
        return -1;
    }
    // A partner it has contact with: the most populous peaceful computer empire, else weaker fallbacks.
    int best = -1;
    I bp = 0;
    for (int i = 0; i < n(); ++i) {
        if (u8(a, kContact, i) == 1 && i != a && u8(i, kElim) == 0 && council_free(a, i) && !human(i) &&
            s8(u8(a, kTreaty, i)) < 4 && i16(i, kPop) >= bp) {
            best = i;
            bp = i16(i, kPop);
        }
    }
    if (best == -1) {
        bp = 0;
        for (int i = 0; i < n(); ++i) {
            if (u8(a, kContact, i) == 1 && i != a && u8(i, kElim) == 0 && !human(i) && council_free(a, i) &&
                i16(i, kPop) < bp) {
                best = i;
                bp = i16(i, kPop);
            }
        }
    }
    if (best == -1 && difficulty() < 3) {
        bp = 0;
        for (int i = 0; i < n(); ++i) {
            if (u8(a, kContact, i) == 1 && i != a && u8(i, kElim) == 0 && council_free(a, i) &&
                s8(u8(a, kTreaty, i)) < 4 && i16(i, kPop) < bp) {
                best = i;
                bp = i16(i, kPop);
            }
        }
    }
    if (best == -1 && difficulty() < 3) {
        bp = 0;
        for (int i = 0; i < n(); ++i) {
            if (u8(a, kContact, i) == 1 && i != a && u8(i, kElim) == 0 && council_free(a, i) && i16(i, kPop) > bp) {
                best = i;
                bp = i16(i, kPop);
            }
        }
    }
    OPENMOO2_LOG_TRACE("sim", "diplomacy: empire {} picks empire {} as peace partner", a, best);
    return best;
}

// ---- the offer assembly
// -------------------------------------------------------------------------------------------------
// What a values: the technologies of b it may get, with their value within lo..hi, best first when sorted.
std::vector<std::pair<int, I>> Diplomacy::tech_offer_list(int a, int b, I lo, I hi, bool sort) {
    std::vector<std::pair<int, I>> out;
    std::vector<std::pair<int, I>> of_no_use;  // fix.diplomacy.human_exchange_list: they stand at the end
    const auto rival = tech_.rival_tiers(a);
    for (int k = 0; k < kApps; ++k) {
        if (u8(b, kAppState + k) != 3) {
            continue;
        }
        I v = tech_.tech_value(a, k, rival);
        const I gov = u8(a, kTechGov);
        bool open = u8(a, kAppState + k) != 3;
        if ((k == 0x2A && gov != 0) || (k == 0x5C && gov != 2) || (k == 0x41 && gov != 4) || (k == 0x4D && gov != 6)) {
            v = 0;
            open = false;
        }
        if (!tech_.may_get(a, k)) {
            v = 0;
            open = false;
        }
        // What a computer empire has no use for is worth 0; between humans it may still be offered.
        if (v == 0 && lo <= 0 && open && r_.fix_human_exchange_list && human(a) && human(b)) {
            of_no_use.emplace_back(k, v);
        }
        if (v != 0 && lo <= v && v <= hi) {
            out.emplace_back(k, v);
        }
    }
    if (sort && !out.empty()) {
        watcom_sort<std::pair<int, I>>(
            out,
            [](const std::pair<int, I>& x, const std::pair<int, I>& y) {
                const I d = s32(y.second - x.second);
                return d > 0 ? 1 : (d < 0 ? -1 : 0);
            },
            true);
    }
    out.insert(out.end(), of_no_use.begin(), of_no_use.end());
    return out;
}

// Builds one offer from a to b (BC, technology, treaty or star) into the four offer words; 1 when there is one.
I Diplomacy::offer_assembly(int a, int b, I level, I kind4, I tech_ok, I bc_ok, I star_ok) {
    s_.offer_bc = 0;
    s_.offer_tech = 0;
    s_.offer_star = 0xFFFF;
    s_.offer_treaty = 0;
    const I lvl = std::min<I>(s16(level), 10);
    I count = 0;
    std::vector<std::pair<int, I>> lst;
    I ratio = 0;
    // How much of each kind the giver can afford at this level.
    if (tech_ok == 1) {
        lst = tech_offer_list(a, b, 0, kTechMax, true);
        count = static_cast<I>(lst.size());
        I ma = 1;
        I mb = 1;
        for (int k = 0; k < kApps; ++k) {
            const I f = res_.app_field[static_cast<std::size_t>(k)];
            if (u8(a, kAppState + k) == 3 && tier_rank(f) > ma) {
                ma = tier_rank(f);
            }
            if (u8(b, kAppState + k) == 3 && tier_rank(f) > mb) {
                mb = tier_rank(f);
            }
        }
        ratio = mb >= ma ? 10 : (mb * 10) / ma;
        if (s16(ratio) < 1) {
            ratio = 1;
        }
    }
    I bc_ratio = 0;
    if (bc_ok == 1) {
        I up = ru32(a, kUpkeep);
        if (up < 10) {
            up = 10;
        }
        const I tr = i32(b, kTreasury);
        bc_ratio = tr == 0 ? 0 : cdiv(cdiv(tr, s32(up)), 10);
        if (s16(bc_ratio) > 10) {
            bc_ratio = 10;
        }
    }
    if (lvl == 0) {
        OPENMOO2_LOG_TRACE("sim", "diplomacy: no offer from empire {} to empire {} at level 0", a, b);
        return 0;
    }
    if (lvl > 6) {
        kind4 = 0;
    }
    if (tech_ok == 1 && lvl > s16(ratio)) {
        tech_ok = 0;
    }
    if (count == 0) {
        tech_ok = 0;
    }
    if (bc_ok == 1 && lvl > s16(bc_ratio)) {
        bc_ok = 0;
    }
    if (lvl < 6) {
        star_ok = 0;
    }
    const I base = kind4 + tech_ok + bc_ok;
    if (base + star_ok == 0) {
        return 0;
    }
    // Which kind: a star first, then a technology, the treaty, money.
    int choice = 0;
    if (star_ok == 1 && (rnd(3) == 1 || base == 0)) {
        choice = 3;
    }
    if (choice == 0 && tech_ok == 1 && (rnd(3) == 1 || kind4 + bc_ok == 0)) {
        choice = 2;
    }
    if (choice == 0 && kind4 == 1 && (rnd(2) == 1 || bc_ok == 0)) {
        choice = 4;
    }
    if (choice == 0 && bc_ok != 0) {
        choice = 1;
    }
    if (choice == 4) {
        s_.offer_star = 0xFFFF;
        s_.offer_treaty = (lvl >= 3 ? 1 : 0) + 1;
        OPENMOO2_LOG_TRACE("sim", "diplomacy: offer {} to {}: treaty {} (level {})", a, b, s_.offer_treaty, lvl);
        return 1;
    }
    if (choice == 1) {
        I up = ru32(a, kUpkeep);
        if (up < 10) {
            up = 10;
        }
        I v = s32(up * (lvl * 10));
        const I tr = i32(b, kTreasury);
        if (v > tr) {
            v = tr;
        }
        v = v < 100 ? cdiv(v, 10) * 10 : cdiv(v, 100) * 100;
        if (v == 0) {
            return 0;
        }
        if (v > 0x7D00) {
            v = 0x7D00;
        }
        s_.offer_bc = v & 0xFFFF;
        s_.offer_tech = 0;
        OPENMOO2_LOG_TRACE("sim", "diplomacy: offer {} to {}: {} BC (level {})", a, b, s_.offer_bc, lvl);
        return 1;
    }
    if (choice == 3) {
        // 0xE5BE3: the giver's candidate stars by population; a high level takes one of the most populated half, else
        // one of the least populated half.
        I star = -1;
        if (s_.hooks.star_offer) {
            star = s16(s_.hooks.star_offer(b, a, lvl > 6 ? 1 : 0));
        } else if (s_.hooks.star_candidates) {
            const std::vector<int> candidates = s_.hooks.star_candidates(b, a);
            const auto n = static_cast<I>(candidates.size());
            if (n > 0) {
                const I half = (n + 1) / 2;
                const I at = lvl > 6 ? n - rnd(static_cast<int>(half)) : rnd(static_cast<int>(half)) - 1;
                star = candidates[static_cast<std::size_t>(at)];
            }
        }
        if (star != -1 && s_.hooks.star_offer_ok && s_.hooks.star_offer_ok(static_cast<int>(star), b, a)) {
            s_.offer_star = econ::star_byte(star & 0xFF) & 0xFFFF;
            s_.offer_treaty = 0;
            OPENMOO2_LOG_TRACE("sim", "diplomacy: offer {} to {}: star {}", a, b, star);
            return 1;
        }
        return 0;
    }
    if (choice == 2) {
        const I x = cdiv(count * lvl, s16(ratio)) + rnd(3) - 2;
        I idx = s16(count - 1 - x);
        if (idx < 0) {
            idx = 0;
        }
        if (idx >= count) {
            idx = count - 1;
        }
        s_.offer_bc = 0;
        s_.offer_tech = lst[static_cast<std::size_t>(idx)].first;
        OPENMOO2_LOG_TRACE("sim", "diplomacy: offer {} to {}: technology {} (level {})", a, b, s_.offer_tech, lvl);
        return 1;
    }
    return 0;
}

// ---- the war-time talk
// --------------------------------------------------------------------------------------------------
// With enough war pressure (+0x717) the computer empire asks for a price or offers one to end the war.
void Diplomacy::war_talk(int a, int b) {
    if (locked(a, b)) {
        return;  // no talk of peace while a campaign keeps the war
    }
    const I v = u8(a, kV717, b);
    if (v < 10) {
        return;
    }
    const I w = v - 9;
    const auto seen = [this](int x, int y) -> I { return s_.hooks.seen_systems ? s_.hooks.seen_systems(x, y) : 0; };
    // Its view of the war: allies, strength, systems seen, relations and reputation.
    I e = s16(war_partners(a, b)) * 5 - s16(war_partners(b, a)) * 5;
    e += cdiv(strength_ratio(a, b), 10);
    e = e - 10 + seen(a, b) * 40 - seen(b, a) * 20;
    e += i8(a, kV7EE, b) + cdiv(i8(a, kRep, b), 2) + cdiv(s16(trade_volume_ratio(a, b)), 10);
    e -= cdiv(table(r_.relation_bias, s16(temper(a, b))), 5);
    for (int k = 0; k < n(); ++k) {
        if (k != a && k != b) {
            e += seen(k, b) * 20;
        }
    }
    e = s32(e);
    const I sc = s16(e);
    I thr = 0;
    if (sc >= 0) {
        thr = cdiv(s16(w), int_sqrt(sc + 3));
    } else {
        thr = s16(-e * w);
    }
    if (rnd(100) > thr) {
        OPENMOO2_LOG_TRACE("sim", "diplomacy: war talk {} with {}: score {}, no talk this turn", a, b, sc);
        return;
    }
    if (sc < -10) {
        const I x = s16(cdiv(-sc - 10, 5) + 2);
        if (s16(build_offer(b, a, 1, x, 1, 1, 1)) == 1) {
            set8(a, kEvPool, b, 0x55);
            queue_offer(a, b);
        } else {
            set8(a, kEvPool, b, 0x53);
        }
    } else if (sc > 10) {
        const I x = s16(cdiv(sc - 10, 5) + 2);
        if (s16(build_offer(a, b, 1, x, 1, 1, 1)) == 1) {
            set8(a, kEvPool, b, 0x54);
            queue_offer(a, b);
        } else {
            set8(a, kEvPool, b, 0x53);
        }
    } else {
        set8(a, kEvPool, b, 0x53);
    }
    set8(a, kV717, b, 0);
    OPENMOO2_LOG_DEBUG("sim", "diplomacy: war talk {} with {}: score {}, event {}", a, b, sc, u8(a, kEvPool, b));
}

// ---- the AI's own wishes
// ------------------------------------------------------------------------------------------------
// How ready `first` is to give to `second`, a percentage from reputation, traits and a draw rnd(150).
I Diplomacy::willingness(int first, int second) {
    const I r = rnd(150);
    I v = i8(first, kRep, second) - difficulty() * 25 + r;
    if (u8(first, kPickCharm) != 0) {
        v += 0x32;
    }
    if (u8(first, kGov) == 3) {
        v += 0x32;
    }
    if (u8(second, kPers) == 4 && u8(second, kV727, first) == 1) {
        v += table(r_.relation_bias, 6);
    } else {
        v += table(r_.relation_bias, u8(second, kPers));
    }
    if (v >= 0) {
        return v + 100;
    }
    return cdiv(10000, 100 - v);
}

// Whether a's wishes towards b come to a head now.
bool Diplomacy::wish_gate(int a, int b) {
    if (s8(u8(a, kTreaty, b)) >= 4 || locked(a, b)) {
        return false;
    }
    const I lb = leader_bonus(b);
    I s = 10 - cdiv(rel(a, 0, b), 20) - cdiv(i8(a, kRep, b), 20) + cdiv(i8(a, kAtt, b), 20) - cdiv(lb, 15);
    s += i16(a, kV827, b) * 3;
    s += difficulty() * 4;
    s -= cdiv(table(r_.relation_bias, u8(a, kPers)), 5);
    if (u8(b, kTreaty, a) == 1) {
        s -= 4;
    }
    if (u8(b, kTreaty, a) == 2) {
        s -= 8;
    }
    if (u8(b, kGov) == 3) {
        s -= 5;
    }
    s = std::max<I>(0, std::min<I>(s, 0x28));
    const I q = cdiv(i16(a, kV817, b), cdiv(s * s, 50) + 1);
    return rnd(100) <= q;
}

// Both sides start to collect pressure again.
void Diplomacy::clear_wish_pressure(int a, int b) {
    set16(a, kV817, b, 0);
    set16(b, kV817, a, 0);
}

// A computer empire picks a technology of b that it would like as a gift.
void Diplomacy::gift_tech(int a, int b) {
    if (u8(a, kEvPool, b) != 0 || s8(u8(a, kTreaty, b)) >= 4) {
        return;
    }
    const I w = std::max<I>(10, willingness(b, a));
    const auto rival = tech_.rival_tiers(a);
    std::vector<std::pair<int, I>> items;
    for (int k = 0; k < kApps; ++k) {
        if (u8(b, kAppState + k) == 3) {
            I v = tech_.tech_value(a, k, rival);
            v = u32(v * 2);
            if (v != 0) {
                items.emplace_back(k, v);
            }
        }
    }
    if (items.empty()) {
        return;
    }
    watcom_sort<std::pair<int, I>>(
        items,
        [](const std::pair<int, I>& x, const std::pair<int, I>& y) {
            const I d = s32(y.second - x.second);
            return d > 0 ? 1 : (d < 0 ? -1 : 0);
        },
        true);
    const I count = static_cast<I>(items.size());
    const auto pick = items[static_cast<std::size_t>(rnd((count + 1) / 2) - 1)];
    const I price = cdiv(s32(pick.second * w), 100);
    if (!tech_offer_list(b, a, 0, u32(price), false).empty()) {
        set8(a, kEvPool, b, 0x65);
        set32(a, kGiftPrice, b, u32(price));
        set8(a, kGiftTech, b, pick.first);
        OPENMOO2_LOG_DEBUG("sim", "diplomacy: empire {} asks empire {} for technology {} as a gift (price {})", a, b,
                           pick.first, price);
    }
}

// What a computer empire wants from b: a gift, a treaty or agreement, or a joint war; the message goes to the event
// pool.
void Diplomacy::ai_wish(int a, int b) {
    if (s8(u8(a, kTreaty, b)) >= 4) {
        return;
    }
    if (!wish_gate(a, b)) {
        return;
    }
    int pick = 0;
    // Three draws; the last one that names something wins.
    for (int t = 0; t < 3; ++t) {
        const I r = rnd(20);
        if (r < 10) {
            if (r != 0) {
                if (r <= 5) {
                    pick = 5;
                } else if (u8(a, kTreaty, b) == 0) {
                    pick = 2;
                }
            }
        } else if (r <= 12) {
            if (i8(a, kAtt, b) >= 0 && u8(a, kTrade, b) == 0) {
                pick = 1;
            }
        } else if (r < 0x10) {
            if (i8(a, kAtt, b) >= 0 && u8(a, kResearch, b) == 0) {
                pick = 4;
            }
        } else if (r <= 0x12) {
            if (u8(a, kTreaty, b) == 1) {
                pick = 3;
            }
        } else if (r <= 0x14) {
            if (u8(a, kTreaty, b) != 2 && rnd(3) == 1 && i8(a, kAtt, b) >= 0) {
                pick = 6;
            }
        }
    }
    OPENMOO2_LOG_TRACE("sim", "diplomacy: wish of empire {} towards {}: pick {}", a, b, pick);
    const I tb = table(r_.relation_bias, u8(a, kPers));
    if (pick == 5) {
        gift_tech(a, b);
        if (u8(a, kEvPool, b) != 0) {
            clear_wish_pressure(a, b);
            OPENMOO2_LOG_DEBUG("sim", "diplomacy: wish of empire {} towards {} ends with event {}", a, b,
                               u8(a, kEvPool, b));
            return;
        }
    }
    if (pick == 2) {
        const I v = strength_ratio(a, b);
        if (rnd(u32(500 - difficulty() * 50 + tb * 2)) >= v) {
            set8(a, kEvPool, b, 0x61);
            clear_wish_pressure(a, b);
            OPENMOO2_LOG_DEBUG("sim", "diplomacy: wish of empire {} towards {} ends with event {}", a, b,
                               u8(a, kEvPool, b));
            return;
        }
    }
    if (pick == 3) {
        const I v = strength_ratio(a, b);
        if (rnd(u32(0x15E - difficulty() * 50 + tb * 2)) >= v) {
            set8(a, kEvPool, b, 0x62);
            clear_wish_pressure(a, b);
            OPENMOO2_LOG_DEBUG("sim", "diplomacy: wish of empire {} towards {} ends with event {}", a, b,
                               u8(a, kEvPool, b));
            return;
        }
    }
    const I tw = (tb * 2) & 0xFFFF;  // the original loads the table word unsigned and uses the low 16 bits
    if (pick == 4) {
        const I num = u32(i16(a, kScore) * 100);
        const I den = u32(i16(b, kScore) + 1);
        I thr = cdiv(num, den) + 1 + difficulty() * 50 - tw;
        if (u8(a, kTreaty, b) == 1) {
            thr -= 25;
        }
        if (u8(a, kTreaty, b) == 2) {
            thr -= 50;
        }
        if (s16(thr) <= rnd(300)) {
            set8(a, kEvPool, b, 0x64);
            clear_wish_pressure(a, b);
            OPENMOO2_LOG_DEBUG("sim", "diplomacy: wish of empire {} towards {} ends with event {}", a, b,
                               u8(a, kEvPool, b));
            return;
        }
    }
    if (pick == 1) {
        const I num = u32(ru32(a, kUpkeep) * 100);
        const I den = u32(ru32(b, kUpkeep) + 1);
        I thr = cdiv(num, den) + 1 + difficulty() * 50 - tw;
        if (u8(a, kTreaty, b) == 1) {
            thr -= 25;
        }
        if (u8(a, kTreaty, b) == 2) {
            thr -= 50;
        }
        if (s16(thr) <= rnd(300)) {
            set8(a, kEvPool, b, 0x63);
            clear_wish_pressure(a, b);
            OPENMOO2_LOG_DEBUG("sim", "diplomacy: wish of empire {} towards {} ends with event {}", a, b,
                               u8(a, kEvPool, b));
            return;
        }
    }
    if (pick == 1) {
        std::vector<int> cand;
        for (int k = 0; k < n(); ++k) {
            if (k == a || k == b) {
                continue;
            }
            if (u8(a, kContact, k) == 1 && u8(b, kContact, k) == 1 && s8(u8(b, kTreaty, k)) < 4 &&
                i8(a, kAtt, k) <= -0x32 && i16(a, kV6EF, k) > i16(k, kV6EF, a) && u8(a, kPers) != 0 &&
                u8(a, kV717, k) >= 0x14 && i16(a, kV6EF, k) > 0) {
                cand.push_back(k);
            }
        }
        if (!cand.empty()) {
            const int third = cand[static_cast<std::size_t>(rnd(static_cast<I>(cand.size())) - 1)];
            // The original divides the values of the record after the last empire (a stray register holds the loop's
            // end value there instead of the chosen third empire); that slot exists and is empty in a real game, so
            // nobody asks. With 13 empires there is no slot behind the last one: empty as well. With eight empires
            // a's word for the ninth is the first one of the next field, and the price comes from that:
            // fix.diplomacy.joint_war_price takes the third empire there (#1266).
            const bool slot_behind = n() < wide::kSlots;
            const int priced = r_.fix_joint_war_price && n() == wide::kOld ? third : n();
            I lvl = slot_behind ? s16(cdiv(i16(a, kV6EF, priced), i16(priced, kV6EF, a) + 1)) : 0;
            if (lvl > 6) {
                lvl = 6;
            }
            if (s16(build_offer(b, a, 0, lvl, 1, 1, 0)) == 1) {
                set8(a, kEvPool, b, 0x7D);
                set16(a, kOfferWord, b, s_.offer_bc);
                set8(a, kOfferByte, b, s_.offer_tech);
                set8(a, kV7E4, b, third);
                clear_wish_pressure(a, b);
                queue_offer(a, b);
                OPENMOO2_LOG_DEBUG("sim", "diplomacy: wish of empire {} towards {} ends with event {}", a, b,
                                   u8(a, kEvPool, b));
                return;
            }
        }
    }
    clear_wish_pressure(a, b);
    OPENMOO2_LOG_DEBUG("sim", "diplomacy: wish of empire {} towards {} ends with event {}", a, b, u8(a, kEvPool, b));
}

// ---- the AI asks the human
// ----------------------------------------------------------------------------------------------
// One byte of empire p's history record.
I Diplomacy::hist(int p, I i) {
    return u8(p, kHist + static_cast<int>(i));
}

namespace {
// `ADD BX, w`: only the low half of the register changes.
I add16(I ebx, I w) {
    const I e = u32(ebx);
    return s32((e & 0xFFFF0000LL) | ((e + w) & 0xFFFF));
}
}  // namespace

// Why and how strongly computer empire a turns to the human h: grudges, strength, trends; then a draw decides.
AskChoice Diplomacy::ask_choice(int a, int h) {
    const I att = i8(a, kAtt, h);
    I best = cdiv(att, att >= 50 ? 5 : 10);
    I ebx = best;
    I reason = 0x43;
    I limit = 200;
    const I ref = i8(a, kRefusals, h);
    if (ref > 0 && u8(a, kV6CF, h) != 0) {
        const I t = cdiv(ref * -10, s16(table(r_.threat_cap, temper(a, h))));
        if (s16(t) < s16(ebx)) {
            best = t;
            reason = u8(a, kV6CF, h) + 0x46;
        }
        ebx = s32(ebx + t);
    }
    if (u8(a, kMood) == 1) {
        const I total = s_.hooks.colony_total ? s_.hooks.colony_total(h) : 0;
        if (u8(a, kCtl) == 2 || i16(a, kPop) > cdiv(s16(total), 2)) {
            best = ebx = -0x96;
            reason = 0x72;
        }
    }
    if (u8(a, kPers) == 3 && rnd(200) <= difficulty() + 1) {
        best = ebx = -0x96;
        reason = 0x6D;
        limit = 100;
    }
    if (rnd(100) < i16(a, kV7EC)) {
        best = ebx = -0x96;
        reason = 0x77;
    }
    if (u8(a, kPers) == 1) {
        if (strength_ratio(a, h) >= 100 && i32(a, kMemValue, h) >= 200 && i16(a, kMemTarget, h) != -1) {
            const I v = cdiv(s32(-i32(a, kMemValue, h)), 20);
            if (s16(v) < s16(best)) {
                reason = 0x73;
                best = v;
            }
            ebx = s32(ebx + v);
        }
    }
    if (u8(a, kPers) == 0) {
        const I x = s16(s_.hooks.star_overlap ? s_.hooks.star_overlap(a, h) : 0);
        if (rnd(400) <= x) {
            best = ebx = -0x96;
            reason = 0x79;
        }
    }
    I v = cdiv(i8(a, kV7EE, h) * 3, 5);
    if (s16(v) < s16(best) && s8(u8(a, kV7F6, h)) != -1) {
        best = v;
        reason = s8(u8(a, kV7F6, h)) == a ? 0xB1 : 0xB0;
    }
    ebx = s32(ebx + v);
    const I sr = strength_ratio(a, h);
    if (sr >= 300 || i16(a, kPop) <= 0) {
        if (u8(a, kPers) != 5) {
            v = cdiv(-strength_ratio(a, h), 40);
            if (s16(v) < s16(best)) {
                reason = 0x70;
                best = v;
            }
            limit = 150;
            ebx = s32(ebx + v);
        }
    }
    I cnt = 0;
    I maxpop = 0;
    for (int k = 0; k < n(); ++k) {
        if (!human(k) && u8(k, kElim) == 0) {
            ++cnt;
            if (k != a && s16(maxpop) < i16(k, kPop)) {
                maxpop = i16(k, kPop);
            }
        }
    }
    if ((cnt < 3 && i16(a, kPop) > s16(maxpop)) || cnt == 1) {
        if (-10 < s16(best)) {
            reason = 0xB2;
            best = -10;
        }
        limit = 150;
        ebx = s32(ebx - 10);
    }
    const I t = s16((stardate() & 0xFFFF) - 0x88B9);
    if (t >= 100) {
        // The list has 350 places and starts anew when it is full. The original reads on behind its end, where the
        // buildings and the spies stand, and compares that with place 309 (#1717).
        constexpr I kPlaces = 0x15E, kBack = 0x28;
        const bool anew = r_.fix_growth_after_350;
        const I now = anew ? t % kPlaces : t;
        const I then = anew ? (t - kBack) % kPlaces : (t >= kPlaces ? kPlaces - 1 - kBack : t - kBack);
        const I sa = s16(hist(a, now) - hist(a, then));
        const I sb = s16(hist(h, now) - hist(h, then));
        if (sb > sa) {
            v = cdiv(-(sb - sa), 2);
            if (s16(v) < s16(best)) {
                reason = 0x75;
                best = v;
            }
            ebx = s32(ebx + v);
        }
    }
    const I tr = u8(a, kTreaty, h);
    if (tr == 1) {
        ebx = s32(ebx + 10);
    }
    if (tr == 2) {
        ebx = s32(ebx + 20);
    }
    ebx = add16(ebx, table(r_.ask_bias, temper(a, h)));
    if (u8(h, kGov) == 3) {
        ebx = s32(ebx + 5);
    }
    if (u8(h, kPickCharm) == 1) {
        ebx = s32(ebx + 10);
    }
    ebx = s32(ebx + leader_bonus(h));
    ebx = s32(ebx + 0xF - difficulty());
    // The sum decides the chance, the pressure counter (+0x88F) the readiness.
    const I s = s16(ebx);
    OPENMOO2_LOG_TRACE("sim", "diplomacy: ask {} of {}: grievance {} (reason {}), weight {}", a, h, best, reason, s);
    const I counter = u8(a, kV88F, h);
    I chance = 0;
    if (s >= 0) {
        chance = s16(counter / int_sqrt(u32(s * s * s + 5)));
    } else {
        chance = s16(counter * (-ebx));
    }
    if ((tr == 1 || tr == 2) && temper(a, h) == 4) {
        chance = 0;
    }
    I lvl = rnd(3);
    lvl += cdiv(strength_ratio(a, h), 40) - 1;
    if (lvl < 1) {
        lvl = 1;
    }
    if ((build_offer(a, h, 1, lvl, 1, 1, 1) & 0xFFFF) == 0) {
        lvl = 0;
    }
    AskChoice out;
    if (rnd(100) > chance) {
        OPENMOO2_LOG_TRACE("sim", "diplomacy: ask {} of {}: not this turn (chance {}, level {})", a, h, chance, lvl);
        return out;
    }
    if (u8(a, kV88F, h) < 10) {
        OPENMOO2_LOG_TRACE("sim", "diplomacy: ask {} of {}: pressure {} too low", a, h, u8(a, kV88F, h));
        return out;
    }
    out.has_limit = true;
    out.limit = limit;
    out.reason = reason;
    if (rnd(16) + difficulty() < 16 && lvl > 0 && s16(best) != -0x96) {
        bool flag = true;
        for (int k = 0; k < n(); ++k) {
            if (i16(a, kPop) < i16(k, kPop) && k != a) {
                flag = false;
            }
        }
        if (rnd(4) <= 3 && flag && s16(s_.mode) == 1 && lvl > 3) {
            out.kind = 4;
            return out;
        }
        if (u8(a, kPickB2) != 0 || u8(h, kPickB2) != 0) {
            out.has_limit = false;
            return out;
        }
        const I r = rnd(4);
        out.kind = r <= int_sqrt(lvl + 4) ? 1 : 3;
        return out;
    }
    out.kind = 2;
    return out;
}

// Peace with every computer empire `a` is at war with.
void Diplomacy::peace_all(int a) {
    for (int b = 0; b < n(); ++b) {
        if (!human(b) && s8(u8(a, kTreaty, b)) >= 4) {
            make_peace(a, b);
        }
    }
}

// Every computer empire without a war plan asks each human it knows: a warning, a demand, a request or a war plan.
void Diplomacy::ai_ask_human() {
    for (int a = 0; a < n(); ++a) {
        if (human(a) || u8(a, kElim) != 0) {
            continue;
        }
        I hum_war = 0;
        I ai_war = 0;
        for (int k = 0; k < n(); ++k) {
            if (s8(u8(a, kTreaty, k)) >= 4) {
                if (human(k)) {
                    ++hum_war;
                } else {
                    ++ai_war;
                }
            }
        }
        if (!(i16(a, kPlan) == -1 && hum_war <= 0)) {
            if (u8(a, kV816) == 0) {
                set16(a, kPlan, 0, -1);
            }
            continue;
        }
        for (int k = 0; k < n(); ++k) {
            if (i16(a, kMemTarget, k) == -1) {
                set16(a, kMemCount, k, 0);
                set32(a, kMemValue, k, 0);
            }
        }
        // The choice per human.
        PerEmpire<I> kind{};
        PerEmpire<I> lim{};
        PerEmpire<I> why{};
        PerEmpire<Offer> offers{};  // what was worked out for each person
        for (int k = 0; k < n(); ++k) {
            if (human(k) && s8(u8(a, kTreaty, k)) < 4 && u8(a, kOwn, k) == 1 && u8(a, kContact, k) == 1 &&
                u8(k, kElim) == 0 && u8(a, kPrevTreaty, k) != 1 && u8(a, kPrevTreaty, k) != 2 &&
                u8(a, kPrevTreaty, k) != 3 && !locked(a, k)) {
                const AskChoice c = ask_choice(a, k);
                kind[static_cast<std::size_t>(k)] = c.kind;
                offers[static_cast<std::size_t>(k)] = offer();
                if (c.has_limit) {
                    lim[static_cast<std::size_t>(k)] = s16(c.limit);
                    why[static_cast<std::size_t>(k)] = c.reason & 0xFFFF;
                }
            }
        }
        for (int k = 0; k < n(); ++k) {
            if (u8(a, kBond, k) != 0) {
                const bool within = rnd(100) <= s16(table(r_.ask_despite_bond_pct, temper(a, k)));
                if (!within && kind[static_cast<std::size_t>(k)] != 0) {
                    set8(a, kV816, 0, rnd(20) + 0x14);
                    OPENMOO2_LOG_TRACE("sim", "diplomacy: empire {} stays silent towards {} for a while", a, k);
                    continue;
                }
            }
            const I kd = kind[static_cast<std::size_t>(k)];
            I msg = 0;
            if (kd == 2 && temper(a, k) != 4) {
                set8(a, kV88F, k, 0);
                set8(k, kV88F, a, 0);
                const I tgt = i16(a, kMemTarget, k);
                if (tgt == -1 || i32(a, kMemValue, k) <= lim[static_cast<std::size_t>(k)]) {
                    set8(a, kV816, 0, rnd(20) + 0x14);
                    if (ai_war > 0 && rnd(4) < difficulty()) {
                        peace_all(a);
                    }
                    OPENMOO2_LOG_DEBUG("sim", "diplomacy: empire {} lets a grievance against {} rest", a, k);
                } else if (i16(a, kMemCount, k) > 0) {
                    set16(a, kPlan, 0, tgt);
                    set8(a, kPlanByte9, 0, why[static_cast<std::size_t>(k)]);
                    if (r_.fix_secret_attacks || r_.fix_revenge_plan) {  // the original never notes whom it is against
                        set8(a, kPlanAgainst, 0, k);
                    }
                    set8(a, kV816, 0, rnd(20) + 0x14);
                    if (ai_war > 0) {
                        peace_all(a);
                    }
                }
                OPENMOO2_LOG_DEBUG("sim", "diplomacy: empire {} plans to attack planet {} of empire {} (reason {})", a,
                                   tgt, k, why[static_cast<std::size_t>(k)]);
                continue;
            }
            if (kd == 1) {
                set8(a, kV88F, k, 0);
                set8(k, kV88F, a, 0);
                set8(a, kAskReason, k, why[static_cast<std::size_t>(k)]);
                set8(a, kV816, 0, rnd(20) + 0x14);
                msg = 0x6A;
            } else if (kd == 3) {
                set8(a, kV88F, k, 0);
                set8(k, kV88F, a, 0);
                msg = 0x69;
                set8(a, kV816, 0, rnd(20) + 0x0A);
            } else if (kd == 4) {
                set8(a, kPlanWar, 0, k);
                set8(a, kV88F, k, 0);
                set8(k, kV88F, a, 0);
                msg = 0x7C;
                set8(a, kV816, 0, rnd(20) + 0x14);
            } else {
                continue;
            }
            set16(a, kEvAmt, k, 10000);
            set8(a, kEvKind, k, 0);
            set8(a, kEvPool, k, msg);
            if (r_.fix_only_own_goods) {  // the original writes down the last person's offer for everybody (#1714)
                set_offer(offers[static_cast<std::size_t>(k)]);
            }
            queue_offer(a, k);
            OPENMOO2_LOG_DEBUG("sim", "diplomacy: empire {} asks human empire {} (message {}, choice {})", a, k, msg,
                               kd);
        }
    }
}

// ---- the answer of an AI to a proposal of the human in an audience
// -------------------------------------------------------
// One of the reasons the empire gives for saying no (some drawn when they apply).
I Diplomacy::refusal_message(int a, int h) {
    // With the repair not for a treaty the empire has ended itself and only names in a statement that waits.
    const bool own_end = r_.fix_treaty_end_penalty && names_ended_treaty(u8(a, kEvPool, h));
    if (rnd(4) == 1 && u8(a, kV6DF, h) != 0 && !own_end) {
        return 0x8B;
    }
    if (rnd(4) == 1 && u8(a, kPers) == 4 && u8(a, kV727, h) != 0) {
        return 0x8C;
    }
    if (rnd(4) == 1 && u8(a, kV7EE, h) != 0) {
        return 0x8D;
    }
    if (rnd(4) == 1 && u8(a, kV6CF, h) != 0) {
        return u8(a, kV6CF, h) + 0x8D;
    }
    return 0x8A;
}

// Builds an offer of a for h and writes it into the reply; false when nothing could be offered.
bool Diplomacy::counter_offer(int a, int h, I level, I treaty_ok, I s1, I s2, I s3, AudienceReply& out) {
    if ((build_offer(a, h, treaty_ok, level, s1, s2, s3) & 0xFFFF) != 1) {
        return false;
    }
    const I bc = s_.offer_bc;
    const I tech = s_.offer_tech;
    const I star = s_.offer_star;
    const I treaty = s_.offer_treaty;
    if (treaty != 0) {
        out.out_kind = 3;
        out.out_treaty = s8(treaty);
        queue_offer(a, h);
    }
    if (bc != 0) {
        out.out_kind = 1;
        out.out_bc = bc;
        queue_offer(a, h);
    }
    if (s16(star) != -1) {
        out.out_kind = 2;
        out.out_star = star;
        queue_offer(a, h);
    }
    if (tech != 0) {
        out.out_kind = 4;
        out.out_tech = tech;
        queue_offer(a, h);
    }
    return true;
}

// The answer of computer empire a to what the human h proposes (kind 1, 2, 3, 7, 8); with a counter-offer for classes
// 1, 2.
AudienceReply Diplomacy::audience_answer(int a, int h, I kind) {
    AudienceReply out;
    if (kind != 1 && kind != 2 && kind != 3 && kind != 7 && kind != 8) {
        OPENMOO2_LOG_TRACE("sim", "diplomacy: audience {} with {}: no answer to proposal kind {}", a, h, kind);
        return out;
    }
    I cls = 0;
    if (kind == 1) {
        cls = answer_class(a, h, 0x4B, 0);
    } else if (kind == 2) {
        cls = answer_class(a, h, s16(i8(a, kRep, h) + 0x7D), 0);
        if (i8(a, kAtt, h) < 0x32) {
            cls = 0;
        }
    } else if (kind == 3) {
        const auto seen = [this](int x, int y) -> I { return s_.hooks.seen_systems ? s_.hooks.seen_systems(x, y) : 0; };
        const I c = 100 - 25 * s16(war_partners(a, h));
        I acc = 25 * s16(war_partners(h, a)) + c + cdiv(strength_ratio(a, h) - 100, 2);
        acc += seen(a, h) * 100;
        acc -= seen(h, a) * 50;
        acc = acc - i8(a, kV7EE, h) - i8(a, kRep, h) - s16(trade_volume_ratio(a, h));
        const I hard = s16((acc & 0xFFFF) - u8(a, kV717, h) + 9 + i8(a, kAtt, h));
        cls = answer_class(a, h, hard, 0);
        if (u8(a, kV717, h) < 10) {
            cls = 0;
        }
    } else {
        cls = answer_class(a, h, kind == 7 ? 0x3C : 0x28, 0);
    }
    cls &= 0xFFFF;
    out.cls = static_cast<int>(cls);
    OPENMOO2_LOG_TRACE("sim", "diplomacy: audience {} with {}: proposal kind {}, answer class {}", a, h, kind, cls);
    if (cls > 3) {
        return out;
    }
    if (cls == 0) {
        out.has_message = true;
        out.message = static_cast<int>(refusal_message(a, h));
        return out;
    }
    if (cls == 3) {
        if (kind == 2 || kind == 3) {  // no alliance-partner remark for these two
            out.has_message = true;
            if (rnd(4) == 1 && u8(h, kV6E7, a) != 0) {
                out.message = 0x89;
            } else {
                out.message = kind == 2 ? 0x84 : 0x87;
            }
        } else {
            if (rnd(3) == 1 && u8(a, kTreaty, h) == 2) {
                out.has_message = true;
                out.message = 0x88;
                return out;
            }
            out.has_message = true;
            if (rnd(4) == 1 && u8(h, kV6E7, a) != 0) {
                out.message = 0x89;
            } else {
                out.message = kind == 1 ? 0x83 : (kind == 3 ? 0x87 : (kind == 7 ? 0x85 : 0x86));
            }
        }
        return out;
    }
    // classes 1 and 2: a counter-offer (level 4 / 8) or nothing
    if (kind == 7) {
        out.cls = 0;
        return out;
    }
    if (kind == 8) {
        out.cls = 0;
        out.has_message = true;
        out.message = 0x8A;
        return out;
    }
    const I level = cls == 2 ? 8 : 4;
    bool ok = false;
    if (kind == 1 || kind == 2) {
        if (rnd(kind == 1 ? 2 : 4) != 1) {
            out.cls = 0;
            out.has_message = true;
            out.message = 0x8A;
            return out;
        }
        ok = counter_offer(a, h, level, 0, 1, 1, 0, out);
    } else {
        ok = counter_offer(a, h, level, 1, 1, 1, 1, out);
    }
    if (!ok) {
        out.cls = 0;
        out.has_message = true;
        out.message = 0x8A;
        return out;
    }
    out.cls = static_cast<int>(cls);
    if (out.out_kind != 0) {
        out.has_message = true;
        out.message = 0xAA;
    }
    OPENMOO2_LOG_DEBUG(
        "sim", "diplomacy: empire {} answers the proposal {} of empire {}: class {}, message {}, counter kind {}", a,
        kind, h, out.cls, out.message, out.out_kind);
    return out;
}

// ---- the exchange of technologies (0x26BBD, 0x26D19, 0x2755F; docs/re/diplomacy-actions.md "Exchange technology")
// ----
I Diplomacy::swap_ratio(int x, int y, int mode) {
    const I r = rnd(150);
    I v = i16(x, kV827, y) * 20 + (i8(x, kAtt, y) + i8(x, kRep, y) + leader_bonus(x) - difficulty() * 50) + 150;
    if (u8(x, kPickCharm) != 0) {
        v += 50;
    }
    if (u8(x, kGov) == 3) {
        v += 50;
    }
    if (u8(y, kPers) == 4 && u8(y, kV727, x) == 1) {
        v += table(r_.relation_bias, 6);
    } else {
        v += table(r_.relation_bias, u8(y, kPers));
    }
    v += mode == 1 ? 150 : rel(x, 2, y) + r - 1;
    return s16(v >= 0 ? v + 100 : cdiv(10000, 100 - v));
}

// The technology pairs of an exchange between x and y: what y can give and what x hands over for it.
std::vector<Diplomacy::SwapEntry> Diplomacy::swap_lists(int x, int y) {
    const I w = swap_ratio(x, y);
    if (w <= 0) {
        return {};
    }
    using Item = std::pair<int, I>;  // technology, value
    std::vector<Item> mine;          // what x knows and y may get, valued by y
    const auto rival_y = tech_.rival_tiers(y);
    for (int k = 0; k < kApps; ++k) {
        if (u8(x, kAppState + k) == 3 && tech_.may_get(y, k)) {
            const I v = static_cast<std::int32_t>(tech_.tech_value(y, k, rival_y));
            if (v != 0) {
                mine.emplace_back(k, v);
            }
        }
    }
    I top = 0;
    for (Item& e : mine) {
        e.second = cdiv(s32(e.second * w), 100);
        top = std::max(top, e.second);
    }
    const I limit = cdiv(s32(top * w), w);
    std::vector<Item> theirs;  // what y knows and x may get, valued by x, not above the limit
    const auto rival_x = tech_.rival_tiers(x);
    for (int k = 0; k < kApps; ++k) {
        if (u8(y, kAppState + k) == 3 && tech_.may_get(x, k)) {
            const I v = static_cast<std::int32_t>(tech_.tech_value(x, k, rival_x));
            if (v != 0 && v <= limit) {
                theirs.emplace_back(k, v);
            }
        }
    }
    if (mine.empty() || theirs.empty()) {
        return {};
    }
    const auto order = [](bool ascending) {
        return [ascending](const Item& p, const Item& q) {
            const I d = ascending ? s32(p.second - q.second) : s32(q.second - p.second);
            return d > 0 ? 1 : (d < 0 ? -1 : 0);
        };
    };
    watcom_sort<Item>(mine, order(true), true);
    watcom_sort<Item>(theirs, order(false), true);
    const std::size_t n = mine.size();
    const std::size_t middle = n / 2;
    const I pivot = mine[middle].second;
    std::vector<SwapEntry> out;
    for (const Item& t : theirs) {
        SwapEntry e{t.first, 0};
        if (t.second <= top) {
            std::size_t i = t.second >= pivot ? middle : 0;
            while (i < n && mine[i].second < t.second) {
                ++i;
            }
            e.give = i < n ? mine[i].first : 1;
        }
        out.push_back(e);
    }
    OPENMOO2_LOG_TRACE("sim", "diplomacy: technology swap list of {} with {}: {} lines, ratio {}", x, y, out.size(), w);
    return out;
}

// An angry computer empire answers a refusal more sharply and remembers it.
void Diplomacy::grumpy_reply(int ai, int human, I& message) {
    const I memory = i16(ai, kV827, human);
    if (memory > -4) {
        return;
    }
    if (!((message >= 0x8A && message <= 0x98) || message == 0xAE)) {
        return;
    }
    message = 0xAF;
    I v = memory;
    switch (u8(ai, kPers)) {
        case 1:
        case 2:
            v = -1 - rnd(3);
            break;
        case 3:
            v = -rnd(4);
            break;
        case 4:
            if (u8(ai, kV727, human) != 1) {
                v = -rnd(3);
                break;
            }
            [[fallthrough]];
        case 0:
            v = rnd(4) - 6;
            break;
        case 5:
            v = -rnd(3);
            break;
        default:
            break;
    }
    set16(ai, kV827, human, v);
    set16(human, kV827, ai, v);
    OPENMOO2_LOG_DEBUG("sim", "diplomacy: empire {} answers {} with a grudge, counter {}", ai, human, v);
}

}  // namespace openmoo2::sim
