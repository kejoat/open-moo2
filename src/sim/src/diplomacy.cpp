// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Diplomacy: helpers, relation events, treaty changes and the per-turn steps (docs/re/diplomacy.md sections 2 to 5).
// A line-by-line port of original/tools/diplomacy.py; the order of the random draws is part of the contract, so every
// draw is its own statement.
#include "openmoo2/sim/diplomacy.hpp"

#include <algorithm>
#include <utility>

#include "diplomacy_math.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {

using namespace dipmath;
using I = Diplomacy::I;
using namespace dip;

namespace {
// Half of a 16-bit value, rounded toward zero.
// cwd; sub ax,dx; sar ax,1 on a 16-bit value.
I half16(I v) {
    v = s16(v);
    return (v + (v < 0 ? 1 : 0)) >> 1;
}
}  // namespace

// ---- helpers ------------------------------------------------------------------------------------------------------
void Diplomacy::count8(int p, int off, int o, I by) {
    set8(p, off, o, r_.fix_counter_overflow ? std::clamp<I>(i8(p, off, o) + by, -128, 127) : u8(p, off, o) + by);
}

// Attitude stays within -100..100.
void Diplomacy::clamp_att(int a, int b) {
    if (i8(a, kAtt, b) < -100) {
        set8(a, kAtt, b, 0x9C);
    }
    if (i8(a, kAtt, b) > 100) {
        set8(a, kAtt, b, 100);
    }
}

I Diplomacy::temper(int a, int b) const {
    if (u8(a, kPers) == 4 && u8(a, kV727, b) == 1) {
        return 6;
    }
    return u8(a, kPers);
}

I Diplomacy::war_partners(int a, int b) const {
    I r = 0;
    for (int k = 0; k < n(); ++k) {
        if (k != a && k != b && s8(u8(a, kTreaty, k)) > 3) {
            r += human(k) ? 2 : 1;
        }
    }
    return r;
}

I Diplomacy::contacts_plus_one(int a) const {
    I r = 1;
    for (int k = 0; k < n(); ++k) {
        if (k != a && u8(a, kContact, k) == 1) {
            ++r;
        }
    }
    return r;
}

I Diplomacy::strength_ratio(int a, int b) const {
    const I x = u32((i32(a, kPower, b) + 1) * 100);
    const I y = u32(i32(b, kPower, a) + 1);
    I u = y != 0 ? x / y : 0xFFFFFFFFLL;
    if (u > 800) {
        u = 800;
    }
    for (int k = 0; k < n(); ++k) {
        if (k != a && k != b && s8(u8(a, kTreaty, k)) > 3) {
            u >>= 1;
        }
    }
    return u;
}

I Diplomacy::score_ratio(int a, int b) const {
    const I x = u32(i16(a, kScore) * 100);
    const I y = u32(i16(b, kScore) + 1);
    return y != 0 ? u32(x / y + 1) : 0;
}

I Diplomacy::upkeep_ratio(int a, int b) const {
    const I x = u32(i32(a, kUpkeep) * 100);
    const I y = u32(i32(b, kUpkeep) + 1);
    return y != 0 ? u32(x / y + 1) : 0;
}

I Diplomacy::power_trend(int a, int b) const {
    I r = s32((i32(a, kPower, b) + 1) * 100);
    r = cdiv(r, i32(b, kPower, a) + 1);
    I r2 = r + 1;
    if (r < 100) {
        r2 = cdiv(-100, r2);
    }
    return std::max<I>(-300, std::min<I>(300, r2));
}

I Diplomacy::pop_gap(int a, int b) {
    const I pa = i16(a, kPop);
    const I pb = i16(b, kPop);
    if (pa == 0) {
        return 300;
    }
    I r = cdiv((pa - pb) * 100, pa);
    r = std::max<I>(-300, std::min<I>(300, r));
    if (r == 0) {
        return 0;
    }
    if (r < 0) {
        return -rnd(-r);
    }
    return rnd(r);
}

I Diplomacy::trade_gap(int a, int b) const {
    const I ab = i16(a, kV6EF, b);
    if (ab != 0) {
        I r = cdiv((i16(b, kV6EF, a) - ab) * 100, ab);
        if (r > 300) {
            r = 300;
        }
        if (r > -301) {
            return r;
        }
    }
    return -300;
}

I Diplomacy::trade_volume_ratio(int a, int b) const {
    I other = 0;
    for (int k = 0; k < n(); ++k) {
        if (!human(k) && s8(u8(b, kTreaty, k)) > 3) {
            other += i16(b, kV6EF, k);
        }
    }
    const I x = std::max<I>(other, 10);
    const I y = std::max<I>(i16(a, kV6EF, b), 10);
    const I r = x < y ? 100 - cdiv(y * 100, x) : cdiv(x * 100, y) - 100;
    return std::max<I>(-300, std::min<I>(300, r));
}

I Diplomacy::worst_relation(int a, int b) const {
    if (s16(s_.mode) == 3) {
        return 0;
    }
    I m = rel(a, 0, b);
    for (int j = 1; j < 4; ++j) {
        m = std::min(m, rel(a, j, b));
    }
    return m;
}

I Diplomacy::can_change_treaty(int a, int b, I kind) const {
    const I cur = u8(a, kTreaty, b);
    if (s8(cur) == s16(kind) || (kind <= 3 && locked(a, b))) {
        return 0;
    }
    kind &= 0xFFFF;
    if (kind < 3) {
        if (kind == 0) {
            return 1;
        }
        if (kind >= 2) {
            return cur == 1 ? 1 : 0;
        }
        if (s8(cur) > 3) {
            return 0;
        }
        return cur == 2 ? 0 : 1;
    }
    if (kind < 4) {
        return s8(cur) > 3 ? 1 : 0;
    }
    if (kind < 7) {
        return 1;
    }
    if (kind < 8) {
        if (s8(cur) > 3) {
            return 0;
        }
        return u8(a, kTrade, b) == 1 ? 0 : 1;
    }
    if (kind != 8) {
        return 1;
    }
    if (s8(cur) > 3) {
        return 0;
    }
    return u8(a, kResearch, b) == 1 ? 0 : 1;
}

void Diplomacy::clamp_rel_all() {
    for (int a = 0; a < n(); ++a) {
        for (int b = 0; b < n(); ++b) {
            if (a != b) {
                if (rel(a, 0, b) > 0x78) {
                    set_rel(a, 0, b, 0x78);
                }
                if (rel(a, 0, b) < -200) {
                    set_rel(a, 0, b, -200);
                }
            }
        }
    }
}

void Diplomacy::refusal_penalty(int a, int b) {
    for (int j = 0; j < 4; ++j) {
        set_rel(a, j, b, rel(a, j, b) - 10);
    }
}

void Diplomacy::clear_unmet() {
    for (int a = 0; a < n(); ++a) {
        for (int b = 0; b < n(); ++b) {
            if (u8(a, kContact, b) == 0) {
                set_rel(a, 1, b, 0);
                set8(a, kTrade, b, 0);
                set8(a, kResearch, b, 0);
            }
        }
    }
}

// ---- relation events ----------------------------------------------------------------------------------------------
// Allies of `other` (+0x7E4) learn of an attack on their partner.
void Diplomacy::notify_allies(I other, I subj, I x1) {
    for (int k = 0; k < n(); ++k) {
        if (k != other && k != subj && u8(k, kV7E4, static_cast<int>(other)) == subj) {
            relation_event(200, other, k, 15, x1, subj);
        }
    }
}

void Diplomacy::relation_event(I amount, I other_in, I subj_in, I kind, I x1, I x2, bool limits) {
    amount = s16(amount);
    kind = s16(kind);
    const I other64 = s16(other_in);
    const I subj64 = s16(subj_in);
    const int slots = layout_of(s_.core.players).slots;
    if (other64 >= slots || subj64 >= slots || other64 > n() || subj64 > n() || other64 == subj64 || amount == 0) {
        return;
    }
    if (other64 < 0 || subj64 < 0) {
        return;  // the model rejects a negative index; the original never passes one
    }
    const int other = static_cast<int>(other64);
    const int subj = static_cast<int>(subj64);
    if (human(subj)) {
        OPENMOO2_LOG_TRACE("sim", "diplomacy: relation event of kind {} between {} and {} ({}) is for a human, ignored",
                           kind, other, subj, amount);
        return;
    }
    if (u8(other, kElim) == 1 || u8(subj, kElim) == 1) {
        return;
    }
    if (u8(other, kContact, subj) == 0 || u8(subj, kContact, other) == 0) {
        return;
    }
    if (u8(other, kTreaty, subj) == 6) {
        return;
    }
    if (kind == 10) {
        notify_allies(other, subj, x1);
    }
    // The star an event is about. A refusal still names that of the last quarrel turns later, but in the original every
    // other event writes over it: a trade agreement that goes well puts star 0 there (#2399).
    const auto note_star = [&] {
        constexpr I kSettled = 5, kAttacked = 10;  // the kinds whose messages name a star
        if (!r_.fix_right_names || kind == kSettled || kind == kAttacked) {
            set16(subj, kEvX1, other, x1);
        }
    };
    if (amount == -10000) {
        if (!human(other) || kind < 1) {
            return;
        }
        set16(subj, kEvAmt, other, 10000);
        set8(subj, kEvKind, other, kind);
        set16(subj, kEvX2, other, x2);
        note_star();
        return;
    }
    const I att = i8(subj, kAtt, other);
    I amt = s16(amount * 2);
    if (amount > 0) {
        if (att < 0) {
            if (amt + att > 10) {
                amt = s16(10 - att);
            }
        } else {
            I div = s16(cdiv(att, 25) + 1);
            if (div == 0) {
                div = 1;
            }
            amt = cdiv(amount, div);
        }
    } else if (att > 0) {
        // keeps the doubled value
    } else {
        I div = s16(cdiv(att, -25) + 1);
        if (div == 0) {
            div = 1;
        }
        amt = cdiv(amount, div);
    }
    const I pers = u8(subj, kPers);
    if (pers == 4 && amt < 0) {
        amt = s16(amt * 2);
    }
    if (pers == 0 && amt < 0) {
        amt = s16(cdiv(amt * 3, 2));
    }
    if (pers == 0 && amt > 0) {
        amt = s16((amt * 3) >> 2);
    }
    const I base = amt;
    if (u8(other, kPickCharm) == 1) {
        amt = amt > 0 ? s16(amt * 2) : s16(cdiv(amt, 2));
    }
    OPENMOO2_LOG_TRACE("sim", "diplomacy: relation event {} of kind {}: {} sees {} change by {}", amount, kind, subj,
                       other, amt);
    const I tr = u8(subj, kTreaty, other);
    if ((tr == 4 || tr == 5) && kind > 0 && kind < 10 && amt < 0) {
        if (human(other)) {
            const I q = cdiv(amt, 4);
            set_rel(subj, 3, other, rel(subj, 3, other) + q);
            set_rel(other, 3, subj, rel(other, 3, subj) - q);
            return;
        }
        amt = 0;
    }
    if (s8(tr) < 4) {
        const bool late = s32(stardate() - 35000) > 100;
        if (!human(other) && !human(subj) && amt > 0 && late) {
            amt = s16(amt * 2);
        }
        if (!human(other) && !human(subj) && amt < 0 && late) {
            amt = cdiv(amt, (difficulty() >> 1) + 1);
        }
        if (amt != 0) {
            // The original adds in one byte and looks at the limits afterwards, so a big change wraps round.
            const I next = r_.fix_relation_overflow || limits ? std::clamp<I>(i8(subj, kAtt, other) + amt, -100, 100)
                                                              : u8(subj, kAtt, other) + amt;
            set8(subj, kAtt, other, next);
            clamp_att(subj, other);
            for (int j = 0; j < 3; ++j) {
                set_rel(subj, j, other, rel(subj, j, other) + amt);
            }
            for (int j = 0; j < 3; ++j) {
                set_rel(other, j, subj, rel(subj, j, other));
            }
            if (base < 0) {
                const I q = cdiv(base, 4);
                set_rel(other, 3, subj, rel(other, 3, subj) - q);
                set_rel(subj, 3, other, rel(subj, 3, other) + q);
            } else {
                set_rel(subj, 3, other, rel(subj, 3, other) + base);
            }
            if (iabs(i16(subj, kEvAmt, other)) < iabs(amt)) {
                set16(subj, kEvAmt, other, amt);
                set8(subj, kEvKind, other, kind);
                set16(subj, kEvX2, other, x2);
                note_star();
            }
        }
        if (u8(subj, kTreaty, other) != 2 && i8(subj, kAtt, other) > 65) {
            set8(subj, kAtt, other, 65);
        }
        set8(other, kAtt, subj, u8(subj, kAtt, other));
    }
}

// ---- treaty changes -----------------------------------------------------------------------------------------------
// Turns a bond between a and b lasts, by a's temper.
I Diplomacy::bond_unit(int a, int b) const {
    return table(r_.bond_turns, temper(a, b)) & 0xFF;
}

// Takes from what `a` thinks of `b` (+0x6D7 of a's record, which a's own answers read) after a broken agreement. The
// original adds up in one byte without a limit; with fix.diplomacy.treaty_end_penalty it ends at -100, or the repaired
// value would soon jump to the good end. Nothing ever raises it again.
void Diplomacy::lower_reputation(int a, int b, I amount) {
    const I next = i8(a, kRep, b) - amount;
    I kept = next;
    if (r_.fix_treaty_end_penalty) {
        kept = std::max<I>(next, -100);
    } else if (r_.fix_counter_overflow) {  // one byte with a sign, like the other counters
        kept = std::clamp<I>(next, -128, 127);
    }
    set8(a, kRep, b, kept);
}

bool Diplomacy::mood_falls(int a, int b, EndedBy by) const {
    const int breaker = by == EndedBy::first ? a : b;
    const int left = by == EndedBy::first ? b : a;
    return !r_.fix_treaty_end_penalty || (human(breaker) && !human(left));
}

// `a` broke a pact with a peaceful `b`: reputation and attitude suffer, more for some personalities. The original
// writes the reputation into the record of `a`, where it counts for what `a` thinks of the others. With the repair
// whoever was left and all who know one of the two think less of whoever ended the agreement (#1759).
void Diplomacy::broken_pact_penalty(int a, int b, I old, I small, I big, I code, EndedBy by) {
    if (s8(u8(b, kTreaty, a)) < 4 && old == 1) {
        OPENMOO2_LOG_TRACE("sim", "diplomacy: empire {} broke an agreement with {}: penalty (code {})", a, b, code);
        const bool repaired = r_.fix_treaty_end_penalty;
        const int breaker = !repaired || by == EndedBy::first ? a : b;
        const int left = breaker == a ? b : a;
        if (repaired) {
            lower_reputation(left, breaker, u8(left, kPers) == 4 ? big : small);
        } else {
            lower_reputation(a, b, u8(a, kPers) == 4 ? big : small);
        }
        const bool falls = mood_falls(a, b, by);
        I r = rnd(20);  // drawn in any case: the turn after it stays the same
        r += rnd(20);
        r = falls ? r : 0;
        I v = i8(a, kAtt, b);
        if (v - s16(r) < -100) {
            set8(a, kAtt, b, 0x9C);
        } else {
            set8(a, kAtt, b, v - r);
        }
        if (i8(a, kAtt, b) < -100) {
            set8(a, kAtt, b, 0x9C);
        }
        set8(b, kAtt, a, u8(a, kAtt, b));
        r = rnd(20);
        r = falls ? r : 0;
        v = i8(a, kAttTarget, b);
        if (v - r < -100) {
            set8(a, kAttTarget, b, 0x9C);
        } else {
            set8(a, kAttTarget, b, v - r);
        }
        set8(b, kAttTarget, a, u8(a, kAttTarget, b));
        set8(a, kV747, b, code);
        if (repaired) {
            others_trust_less(a, b, breaker);
            return;
        }
        for (int k = 0; k < n(); ++k) {
            if (k != a && k != b) {
                lower_reputation(a, k, 5);
            }
        }
    }
}

void Diplomacy::others_trust_less(int a, int b, int breaker) {
    for (int k = 0; k < n(); ++k) {
        if (k != a && k != b && u8(k, kElim) == 0 && (u8(a, kContact, k) == 1 || u8(b, kContact, k) == 1)) {
            lower_reputation(k, breaker, 5);
        }
    }
}

void Diplomacy::end_research(int a, int b, EndedBy by) {
    if (b >= n() || a >= n() || u8(a, kResearch, b) == 0) {
        return;
    }
    if (counts_against_first(by)) {
        set8(b, kV6DF, a, 8);
    }
    OPENMOO2_LOG_DEBUG("sim", "diplomacy: research treaty between {} and {} ends (by {})", a, b, a);
    const I old = u8(a, kResearch, b);
    if (i8(a, kAtt, b) < -100) {
        set8(a, kAtt, b, 0x9C);
    }
    set8(b, kAtt, a, u8(a, kAtt, b));
    set8(a, kResearch, b, 0);
    set8(b, kResearch, a, 0);
    set8(a, kV7E4, b, 0);
    set8(b, kV7E4, a, 0);
    broken_pact_penalty(a, b, old, 5, 15, 8, by);
}

void Diplomacy::end_trade(int a, int b, EndedBy by) {
    if (b >= n() || a >= n() || u8(a, kTrade, b) == 0) {
        return;
    }
    if (counts_against_first(by)) {
        set8(b, kV6DF, a, 7);
    }
    OPENMOO2_LOG_DEBUG("sim", "diplomacy: trade treaty between {} and {} ends (by {})", a, b, a);
    const I old = u8(a, kTrade, b);
    if (i8(a, kAtt, b) < -100) {
        set8(a, kAtt, b, 0x9C);
    }
    set8(b, kAtt, a, u8(a, kAtt, b));
    set8(a, kTrade, b, 0);
    set8(b, kTrade, a, 0);
    set8(a, kV7E4, b, 0);
    set8(b, kV7E4, a, 0);
    broken_pact_penalty(a, b, old, 5, 15, 7, by);
}

// The tribute from a to b ends; the refusal is counted.
void Diplomacy::end_tribute(int a, int b, EndedBy by) {
    if (b >= n() || a >= n()) {
        return;
    }
    if (counts_against_first(by)) {
        count8(b, kRefusals, a, 1);
    }
    const I old = i16(a, kTribute, b);
    const bool other_paid = i16(b, kTribute, a) > 0;  // the original forgets this tribute: it ends without a word
    if (i8(a, kAtt, b) < -100) {
        set8(a, kAtt, b, 0x9C);
    }
    set8(b, kAtt, a, u8(a, kAtt, b));
    OPENMOO2_LOG_DEBUG("sim", "diplomacy: tribute between {} and {} ends (by {}, level {})", a, b, a, old);
    set16(a, kTribute, b, 0);
    set16(b, kTribute, a, 0);
    set8(a, kV7E4, b, 0);
    set8(b, kV7E4, a, 0);
    if (r_.fix_treaty_end_penalty && s8(u8(b, kTreaty, a)) < 4 && (old > 0 || other_paid)) {
        // Whoever was left holds it against whoever ended it, whichever of the two has paid (#1759), and all who know
        // one of the two do as after trade and research (S165, #2458).
        const int breaker = by == EndedBy::first ? a : b;
        const int left = by == EndedBy::first ? b : a;
        lower_reputation(left, breaker, u8(left, kPers) == 4 ? 20 : 10);
        others_trust_less(a, b, breaker);
    }
    if (s8(u8(b, kTreaty, a)) < 4 && old > 0) {
        if (!r_.fix_treaty_end_penalty) {
            lower_reputation(a, b, u8(a, kPers) == 4 ? 20 : 10);
        }
        I r = rnd(50);  // drawn in any case
        r += rnd(50);
        r = mood_falls(a, b, by) ? r : 0;
        const I v = i8(a, kAtt, b);
        if (v - s16(r) < -100) {
            set8(a, kAtt, b, 0x9C);
        } else {
            set8(a, kAtt, b, v - r);
        }
        if (i8(a, kAtt, b) < -100) {
            set8(a, kAtt, b, 0x9C);
        }
        set8(b, kAtt, a, u8(a, kAtt, b));
    }
}

bool Diplomacy::locked(int a, int b) const {
    return treaty_locked(s_.core.players, a, b, s_.core.options.stardate_x10);
}

// `a` breaks the pact with `b`: everybody who knows one of them remembers it.
void Diplomacy::break_treaty(int a, int b, EndedBy by) {
    if (!(b < n() && a < n()) || locked(a, b)) {
        return;
    }
    if (u8(a, kTreaty, b) == 0 || s8(u8(b, kTreaty, a)) >= 4) {
        return;
    }
    if (counts_against_first(by)) {  // the grudge of one character (+0x727) stays for the rest of the game
        set8(b, kV727, a, 1);
        count8(b, kRefusals, a, 1);
        set8(b, kV6DF, a, u8(b, kTreaty, a));
    }
    set8(a, kBond, b, 0);
    set8(b, kBond, a, 0);
    const I tr = u8(a, kTreaty, b);
    I pen = 0;
    if (tr == 1) {
        pen = -20;
    }
    if (tr == 2) {
        pen = -40;
    }
    if (tr == 3) {
        pen = -40;
    }
    // The original takes these negative numbers away, so the reputation and the lasting attitude below rise. Its only
    // limit is the lower one, which a value that rises never needs: a penalty was meant. And it writes the reputation
    // into the record of `a`, where it counts for a's view of b. With the repair whoever was left thinks less of
    // whoever broke the treaty, by the character of the one who was left (#1568).
    const bool repaired = r_.fix_treaty_end_penalty;
    const int breaker = by == EndedBy::first ? a : b;
    const int left = by == EndedBy::first ? b : a;
    if (u8(repaired ? left : a, kPers) == 4) {
        pen *= 3;
    }
    if (repaired) {
        lower_reputation(left, breaker, -pen);
    } else {
        lower_reputation(a, b, pen);
    }
    // What all others think of the one who broke it, and whom he left with what. The original means `a`, also when it
    // was `b` who ended the treaty (#1759).
    const int judged = repaired ? breaker : a;
    const int victim = repaired ? left : b;
    for (int k = 0; k < n(); ++k) {
        if (k != a && k != b && u8(k, kElim) == 0 && (u8(a, kContact, k) == 1 || u8(b, kContact, k) == 1)) {
            count8(k, kV7EE, judged, u8(k, kPers) == 4 ? -20 : -10);
            set8(k, kV7F6, judged, victim);
            set8(k, kV7FE, judged, u8(a, kTreaty, b));
        }
    }
    count8(victim, kV7EE, judged, u8(victim, kPers) == 4 ? -20 : -10);
    set8(victim, kV7F6, judged, victim);
    set8(victim, kV7FE, judged, u8(a, kTreaty, b));
    if (repaired && mood_falls(a, b, by) && u8(a, kTreaty, b) == 2) {
        set8(a, kAttTarget, b, std::max<I>(i8(a, kAttTarget, b) + pen, -100));
        set8(b, kAttTarget, a, u8(a, kAttTarget, b));
    }
    if (!repaired && u8(a, kTreaty, b) == 2) {
        if (i8(a, kAttTarget, b) - s16(pen) < -100) {
            set8(a, kAttTarget, b, 0x9C);
        } else {
            set8(a, kAttTarget, b, u8(a, kAttTarget, b) - pen);
        }
        if (i8(a, kAttTarget, b) < -100) {
            set8(a, kAttTarget, b, 0x9C);
        }
        set8(b, kAttTarget, a, u8(a, kAttTarget, b));
    }
    if (pen != 0) {
        set8(a, kV747, b, u8(a, kTreaty, b));
        set8(b, kV747, a, u8(a, kTreaty, b));
        set8(b, kAtt, a, u8(a, kAtt, b));
    }
    OPENMOO2_LOG_DEBUG("sim", "diplomacy: empire {} breaks its pact with {} (treaty {}, penalty {})", a, b,
                       u8(a, kTreaty, b), pen);
    set8(a, kTreaty, b, 0);
    set8(b, kTreaty, a, 0);
    set8(a, kV7E4, b, 0);
    set8(b, kV7E4, a, 0);
    if (i8(a, kAtt, b) < -100) {
        set8(a, kAtt, b, 0x9C);
    }
    set8(b, kAtt, a, u8(a, kAtt, b));
    for (int j = 0; j < 4; ++j) {
        set_rel(a, j, b, -200);
        set_rel(b, j, a, -200);
    }
}

// War between a and b: agreements end, attitudes and relations drop.
void Diplomacy::declare_war(int a, int b, EndedBy by) {
    if (locked(a, b)) {
        return;
    }
    if (human(a) && u8(a, kWarFlag, b) == 0) {
        set8(a, kWarFlag, b, 1);
    }
    if (human(b) && u8(b, kWarFlag, a) == 0) {
        set8(b, kWarFlag, a, 1);
    }
    if (!(a < n() && b < n())) {
        return;
    }
    if (s8(u8(a, kTreaty, b)) >= 4) {
        OPENMOO2_LOG_TRACE("sim", "diplomacy: empires {} and {} are at war already", a, b);
        return;
    }
    set8(a, kRefusals, b, 0);
    set8(b, kRefusals, a, 0);
    for (const int off : {kV6EF, kV6FF}) {
        set16(a, off, b, 0);
        set16(b, off, a, 0);
    }
    set8(a, kV70F, b, 0);
    set8(b, kV70F, a, 0);
    end_trade(a, b, by);
    end_research(a, b, by);
    end_tribute(a, b, by);
    break_treaty(a, b, by);
    for (const auto& [x, y] : {std::pair{a, b}, std::pair{b, a}}) {
        const I next = i8(x, kAttTarget, y) - 10;
        // Either repair stops at the limit: the value never comes back up once it has wrapped to the friendly end.
        const bool stops = r_.fix_treaty_end_penalty || r_.fix_relation_overflow;
        set8(x, kAttTarget, y, stops ? std::max<I>(next, -100) : next);
    }
    const I v = (0xB5 - rnd(25)) & 0xFF;
    set8(a, kAtt, b, v);
    set8(b, kAtt, a, v);
    I st = 0;
    if (!human(a) && !human(b)) {
        st = 4;
    } else {
        st = difficulty() < 3 ? 5 : 6;
    }
    if (human(a) || human(b)) {
        set8(a, kTreaty, b, st);
        set8(b, kTreaty, a, st);
    } else {
        set8(a, kTreaty, b, 4);
        set8(b, kTreaty, a, 4);
    }
    for (int j = 0; j < 3; ++j) {
        set_rel(a, j, b, -200);
        set_rel(b, j, a, -200);
    }
    set_rel(a, 3, b, -130);
    set_rel(b, 3, a, -130);
    set8(a, kV7E4, b, 0xFF);
    set8(b, kV7E4, a, 0xFF);
    set8(a, kV717, b, 0);
    set8(b, kV717, a, 0);
    set8(a, kBond, b, 0);
    set8(b, kBond, a, 0);
    OPENMOO2_LOG_DEBUG("sim", "diplomacy: empire {} declares war on {} (treaty {})", a, b, st);
}

// Peace between a and b, with a bond of 30 turns.
void Diplomacy::make_peace(int a, int b) {
    if (locked(a, b)) {
        return;
    }
    set8(a, kTreaty, b, 3);
    set8(b, kTreaty, a, 3);
    set8(a, kAtt, b, u8(a, kAtt, b) + 0x32);
    if (i8(a, kAtt, b) > 0) {
        set8(a, kAtt, b, 0);
    }
    set8(b, kAtt, a, u8(a, kAtt, b));
    set8(a, kBond, b, 0x1E);
    set8(b, kBond, a, 0x1E);
    set8(a, kRefusals, b, 0);
    set8(b, kRefusals, a, 0);
    for (const int off : {kV6EF, kV6FF}) {
        set16(a, off, b, 0);
        set16(b, off, a, 0);
    }
    set8(b, kV70F, a, 0);
    set8(a, kV70F, b, 0);
    OPENMOO2_LOG_DEBUG("sim", "diplomacy: peace between empires {} and {}", a, b);
}

// a pays b the tribute level `amount`.
void Diplomacy::set_tribute(int a, int b, I amount) {
    set16(a, kTribute, b, amount);
    set8(a, kRefusals, b, 0);
    set8(b, kRefusals, a, 0);
    count8(a, kBond, b, bond_unit(a, b) * 2);
    count8(b, kBond, a, bond_unit(b, a) * 2);
    OPENMOO2_LOG_DEBUG("sim", "diplomacy: empire {} pays empire {} a tribute of level {}", a, b, amount);
}

// Sets the treaty (1 pact, 2 alliance) with its bond.
void Diplomacy::set_treaty(int a, int b, int kind) {
    if (locked(a, b)) {
        return;
    }
    set8(a, kTreaty, b, kind);
    set8(b, kTreaty, a, kind);
    set8(a, kRefusals, b, 0);
    set8(b, kRefusals, a, 0);
    const I ua = bond_unit(a, b);
    const I ub = bond_unit(b, a);
    if (kind == 1) {
        count8(a, kBond, b, ua + cdiv(ua, 2));
        count8(b, kBond, a, ub + cdiv(ub, 2));
    } else if (kind == 2) {
        count8(a, kBond, b, ua * 2);
        count8(b, kBond, a, ub * 2);
    }
    OPENMOO2_LOG_DEBUG("sim", "diplomacy: treaty {} between empires {} and {}", kind, a, b);
}

// Carries out the orders in the pending bytes (0 war, 1 peace, 2 break).
void Diplomacy::pending_actions() {
    for (int a = 0; a < n(); ++a) {
        for (int b = 0; b < n(); ++b) {
            if (a == b || u8(b, kElim) != 0 || u8(a, kElim) != 0) {
                continue;
            }
            const I act = u8(a, kPending, b);
            if (act == 0) {
                OPENMOO2_LOG_DEBUG("sim", "diplomacy: pending order of empire {}: declare war on {}", a, b);
                declare_war(a, b);
            } else if (act == 1) {
                make_peace(a, b);
            } else if (act == 2) {
                break_treaty(a, b);
            } else {
                set8(a, kPending, b, 0xFF);
            }
            set8(a, kPending, b, 0xFF);
        }
    }
}

// ---- per-turn steps -----------------------------------------------------------------------------------------------
// From difficulty 3 on, humans with many agreements lose standing with the other computer empires.
void Diplomacy::pressure_on_humans() {
    if (difficulty() < 3) {
        return;
    }
    for (int h = 0; h < n(); ++h) {
        if (!human(h)) {
            continue;
        }
        I sums = 0;
        for (int j = 0; j < n(); ++j) {
            if (u8(h, kContact, j) != 0 && j != h) {
                if (u8(h, kTreaty, j) == 1) {
                    sums += 100;
                }
                if (u8(h, kTreaty, j) == 2) {
                    sums += 200;
                }
                if (u8(h, kTrade, j) != 0) {
                    sums += 50;
                }
                if (u8(h, kResearch, j) != 0) {
                    sums += 50;
                }
            }
        }
        if (u8(h, kGov) == 3) {
            sums = cdiv(s16(sums) * 2, 3);
        }
        if (difficulty() == 3) {
            sums = half16(sums);
        }
        sums = s16(sums);
        OPENMOO2_LOG_TRACE("sim", "diplomacy: pressure on human empire {}: {}", h, sums);
        if (sums <= 0) {
            continue;
        }
        for (int i = 0; i < n(); ++i) {
            if (human(i)) {
                continue;
            }
            if (u8(h, kContact, i) != 0 && u8(h, kTreaty, i) == 0 && u8(h, kResearch, i) == 0 &&
                u8(h, kTrade, i) == 0 && u8(i, kPers) != 5) {
                // More than eight empires can take so much in one turn that the byte would run over (#1716).
                set8(h, kAtt, i, std::max<I>(i8(h, kAtt, i) - cdiv(sums, 100), -100));
                if (rnd(100) <= sums % 100) {
                    set8(h, kAtt, i, u8(h, kAtt, i) - 1);
                }
                if (i8(h, kAtt, i) <= -100) {
                    set8(h, kAtt, i, 0x9C);
                }
                set8(i, kAtt, h, u8(h, kAtt, i));
            }
        }
    }
}

// Negative relation values drift back each turn.
void Diplomacy::relax_relations() {
    for (int a = 0; a < n(); ++a) {
        for (int b = 0; b < n(); ++b) {
            if (u8(a, kTreaty, b) == 6) {
                continue;
            }
            for (int j = 0; j < 4; ++j) {
                if (rel(a, j, b) < 0) {
                    const I r = rnd(5);
                    set_rel(a, j, b, rel(a, j, b) + r);
                }
                if (rel(a, j, b) < 0x32) {
                    const I r = rnd(5);
                    set_rel(a, j, b, rel(a, j, b) + r);
                }
            }
            if (rel(a, 3, b) < -200) {
                set_rel(a, 3, b, -200);
            }
            if (rel(a, 3, b) > 200) {
                set_rel(a, 3, b, 200);
            }
        }
    }
}

// Start of the diplomacy turn: events are cleared, bonds and war counters move on.
void Diplomacy::turn_begin() {
    relax_relations();
    OPENMOO2_LOG_TRACE("sim", "diplomacy: turn begins for {} empires", n());
    for (int a = 0; a < n(); ++a) {
        for (int b = 0; b < n(); ++b) {
            set16(a, kV737, b, i16(a, kEvAmt, b));
            set16(a, kEvAmt, b, 0);
            if (r_.fix_treaty_end_penalty && names_ended_treaty(u8(a, kEvPool, b))) {
                set8(a, kV6DF, b, 0);  // a statement nobody has heard: what it names ended the empire itself
            }
            for (const int off : {kEvKind, 0x757, 0x75F, 0x767, 0x76F, kEvPool}) {
                set8(a, off, b, 0);
            }
            set16(a, 0x777, b, 0);
        }
    }
    for (int a = 0; a < n(); ++a) {
        for (int b = a + 1; b < n(); ++b) {
            for (const auto& [x, y] : {std::pair{a, b}, std::pair{b, a}}) {
                if (r_.fix_counter_overflow && i8(x, kBond, y) < 0) {
                    set8(x, kBond, y, 127);  // it ran over in a game without the repair
                }
            }
            if (i8(a, kBond, b) > 0) {
                set8(a, kBond, b, u8(a, kBond, b) - 1);
            }
            if (i8(b, kBond, a) > 0) {
                set8(b, kBond, a, u8(b, kBond, a) - 1);
            }
            // A truce that a campaign keeps waits for the end of the lock (#1721).
            if (u8(a, kBond, b) == 0 && u8(a, kTreaty, b) == 3 && !locked(a, b)) {
                set8(a, kTreaty, b, 0);
                set8(b, kTreaty, a, 0);
            }
        }
    }
    for (int a = 0; a < n(); ++a) {
        for (int b = a + 1; b < n(); ++b) {
            if (s8(u8(a, kTreaty, b)) > 3) {
                if (u8(a, kV717, b) < 0xFA) {
                    set8(a, kV717, b, u8(a, kV717, b) + 1);
                }
                if (u8(b, kV717, a) < 0xFA) {
                    set8(b, kV717, a, u8(b, kV717, a) + 1);
                }
            }
        }
    }
}

// A human empire meets a new contact: the first time sets the pair up, later ones only tell of it.
void Diplomacy::first_contact() {
    constexpr I kFirstMeeting = 0x11, kNewContact = 0x12, kHumanCtl = 100;
    for (int p = 0; p < n(); ++p) {
        if (u8(p, kCtl) != kHumanCtl) {
            continue;
        }
        for (int o = 0; o < n(); ++o) {
            if (u8(p, kContact, o) != 1) {
                continue;
            }
            const bool both_human = u8(o, kCtl) == kHumanCtl;
            if (u8(p, kWarFlag, o) == 0) {
                set8(p, kWarFlag, o, 1);
                // An empire counts as its own contact from the start, so the original sets up that pair too.
                if (p != o) {
                    OPENMOO2_LOG_DEBUG("sim", "diplomacy: empires {} and {} meet for the first time", p, o);
                }
                set8(p, kTreaty, o, 0);
                set8(o, kTreaty, p, 0);
                count8(p, kBond, o, bond_unit(p, o) * 2);
                count8(o, kBond, p, bond_unit(o, p) * 2);
                if (both_human) {
                    if (s_.mode != 3) {
                        set8(o, kEvPool, p, u8(o, kPers) + 1);
                    }
                } else {
                    relation_event(-10000, p, o, kFirstMeeting, 0, 0);
                }
            } else if (s_.core.players.mask_has(p, kContactNew, o)) {
                OPENMOO2_LOG_DEBUG("sim", "diplomacy: empire {} has contact with {} again", p, o);
                if (both_human) {
                    if (s_.mode != 3) {
                        if (s8(u8(o, kAtt, p)) < 0 && s8(u8(o, kTreaty, p)) < 4) {
                            set8(o, kEvPool, p, u8(o, kPers) + 7);
                        } else {
                            set8(o, kEvPool, p, u8(o, kPers) + 13);
                        }
                    }
                } else {
                    relation_event(-10000, p, o, kNewContact, 0, 0);
                }
            }
        }
    }
}

// Every pair whose treaty differs from the one at the end of the last turn is told to the empires that know one of the
// two (0x1FEF5). The original means to tell of an expired peace as well, but its test compares the address of the
// counter with 0, so that text never appears.
void Diplomacy::treaty_messages(int viewer) {
    for (int a = 0; a < n(); ++a) {
        for (int b = a + 1; b < n(); ++b) {
            if (u8(a, kElim) != 0 || u8(b, kElim) != 0 ||
                (viewer >= 0 && u8(viewer, kContact, b) != 1 && u8(viewer, kContact, a) != 1)) {
                continue;
            }
            const int now = static_cast<int>(u8(a, kTreaty, b));
            if (now == u8(a, kPrevTreaty, b) || now < 1 || now > 6) {
                continue;
            }
            const int variant = now <= 3 ? 4 - now : 0;
            const Message m = make_message(MessageKind::treaty).b(2, variant).b(3, a).b(4, b);
            OPENMOO2_LOG_TRACE("sim", "diplomacy: treaty of empires {} and {} is now {}: told to those who know them",
                               a, b, now);
            for (int e = n() - 1; e >= 0; --e) {
                if (u8(e, kContact, a) != 0 || u8(e, kContact, b) != 0) {
                    s_.messages.emplace_back(e, m);
                }
            }
        }
    }
}

// Expired peace, food shortage, grudges and pressure counters before the planners run.
void Diplomacy::turn_start(int viewer) {
    clear_unmet();
    OPENMOO2_LOG_TRACE("sim", "diplomacy: turn start, viewer {}", viewer);
    pressure_on_humans();
    treaty_messages(viewer);
    for (int a = 0; a < n(); ++a) {
        for (int b = 0; b < n(); ++b) {
            set8(a, kPrevTreaty, b, u8(a, kTreaty, b));
        }
    }
    for (int a = 0; a < n(); ++a) {
        if (i16(a, kFoodNet) < 0) {
            set16(a, kV7EC, 0, i16(a, kV7EC) + 1);
        } else {
            set16(a, kV7EC, 0, 0);
        }
    }
    for (int a = 0; a < n(); ++a) {
        for (int b = 0; b < n(); ++b) {
            for (int j = 0; j < 4; ++j) {
                set_rel(a, j, b, rel(a, j, b) + 10);
            }
            for (int j = 0; j < 4; ++j) {
                if (rel(a, j, b) > 0) {
                    set_rel(a, j, b, 0);
                }
            }
        }
    }
    for (int a = 0; a < n(); ++a) {
        if (u8(a, kV816) != 0) {
            set8(a, kV816, 0, u8(a, kV816) - 1);
        }
    }
    for (int a = 0; a < n(); ++a) {
        for (int b = 0; b < n(); ++b) {
            if (!human(a) && human(b) && u8(a, kContact, b) != 0) {
                if (i16(a, kV817, b) < 0xFA) {
                    set16(a, kV817, b, i16(a, kV817, b) + 1);
                }
                if (u8(a, kV88F, b) < 0xFA) {
                    set8(a, kV88F, b, u8(a, kV88F, b) + 1);
                }
            }
        }
    }
}

// Attitudes move: events from agreements and from colonies near by, then toward their targets.
void Diplomacy::attitude_drift() {
    const int cnt = n();
    for (int low = 0; low < cnt; ++low) {
        for (int high = low + 1; high < cnt; ++high) {
            if (human(low) && human(high)) {
                continue;
            }
            // The mood that changes is that of `j`. The original always takes the higher number, and nothing happens
            // when a person has it (#2400).
            const bool swapped = r_.fix_person_anywhere && human(high);
            const int i = swapped ? high : low;
            const int j = swapped ? low : high;
            if (rnd(2) == 1 && i8(i, kAtt, j) < -50 && i8(i, kBond, j) > 0) {
                relation_event(1, i, j, 0, 0, 0);
            }
            if (u8(i, kTreaty, j) == 1) {
                if (rnd(100) <= 100 - i8(i, kAtt, j)) {
                    relation_event(rnd(3), i, j, 0, 0, 0);
                }
            }
            if (u8(i, kTrade, j) == 1) {
                if (rnd(100) <= 100 - i8(i, kAtt, j)) {
                    relation_event(rnd(3), i, j, 12, 0, 0);
                }
            }
            if (u8(i, kResearch, j) == 1) {
                if (rnd(100) <= 100 - i8(i, kAtt, j)) {
                    relation_event(rnd(3), i, j, 13, 0, 0);
                }
            }
            if (u8(i, kTreaty, j) == 2) {
                relation_event(rnd(5), i, j, 0, 0, 0);
            }
            if (i16(i, kTribute, j) == 1) {
                if (rnd(100) <= 100 - i8(i, kAtt, j)) {
                    relation_event(rnd(3), i, j, 14, 0, 0);
                }
            }
            if (i16(i, kTribute, j) == 2) {
                if (rnd(100) <= 100 - i8(i, kAtt, j)) {
                    relation_event(rnd(8), i, j, 14, 0, 0);
                }
            }
            if (i8(i, kAtt, j) > 100) {
                set8(i, kAtt, j, 100);
            }
            if (i8(j, kAtt, i) > 100) {
                set8(j, kAtt, i, 100);
            }
        }
    }
    if (s_.hooks.near_colony) {
        for (int i = 0; i < cnt; ++i) {
            for (int j = 0; j < cnt; ++j) {
                if (human(i) && !human(j) && u8(i, kTreaty, j) != 2) {
                    const auto nc = s_.hooks.near_colony(i, j);
                    if (!nc) {
                        continue;
                    }
                    if (nc->planet == -1 || nc->far == -1 || nc->pop <= 4 || nc->value <= 100) {
                        continue;
                    }
                    relation_event(-(nc->pop - 4 + cdiv(nc->value, 50)), i, j, 5, nc->far, 0);
                }
            }
        }
    }
    for (int i = 0; i < cnt; ++i) {
        for (int j = 0; j < cnt; ++j) {
            const I r = rnd(0x69);
            I delta = 0;
            if (iabs(i8(i, kAtt, j)) < r) {
                if (rnd(4) != 1) {
                    delta = 0;
                } else {
                    delta = rnd(2) - 1;
                }
            }
            if (j != i && i16(i, kV737, j) == 0) {
                const I tgt = i8(i, kAttTarget, j);
                const I cur = i8(i, kAtt, j);
                if (tgt > cur) {
                    set8(i, kAtt, j, cur + delta);
                    if (i8(i, kAtt, j) > tgt) {
                        set8(i, kAtt, j, tgt);
                    }
                } else {
                    set8(i, kAtt, j, cur - delta);
                    if (i8(i, kAtt, j) < tgt) {
                        set8(i, kAtt, j, tgt);
                    }
                }
                clamp_att(i, j);
            }
            if (s8(u8(i, kTreaty, j)) >= 4 && i8(i, kAtt, j) > -90) {
                set8(i, kAtt, j, 0xA6);
                set8(j, kAtt, i, 0xA6);
            }
        }
    }
    for (int i = 0; i < cnt; ++i) {
        for (int j = 0; j < cnt; ++j) {
            if (i == j) {
                set8(i, kAtt, j, 0);
            } else {
                set8(i, kAtt, j, u8(j, kAtt, i));
            }
        }
    }
    for (int i = 0; i < cnt; ++i) {
        for (int j = 0; j < cnt; ++j) {
            if (u8(i, kV806, j) != 0) {
                set8(i, kV806, j, u8(i, kV806, j) - 1);
            }
            if (u8(i, kV80E, j) != 0) {
                set8(i, kV80E, j, u8(i, kV80E, j) - 1);
            }
        }
    }
    // A campaign can postpone the other candidate's declaration. Use the same terms as at the
    // council, exactly once, even if a later meeting has changed the election result (#2326).
    auto& players = s_.core.players;
    for (int candidate = 0; candidate < cnt; ++candidate) {
        const auto owed = players.mark(kCouncilWars + candidate);
        if (owed == 0 || owed > static_cast<std::uint32_t>(cnt)) {
            continue;
        }
        const int person = static_cast<int>(owed) - 1;
        if (!locked(candidate, person)) {
            players.set_mark(kCouncilWars + candidate, 0);
            if (u8(candidate, kElim) == 0 && u8(person, kElim) == 0) {
                const bool at_war = s8(u8(candidate, kTreaty, person)) >= 4;
                declare_war(candidate, person, EndedBy::second);
                if (!at_war) {  // the refusal is long ago: the turn says why
                    s_.messages.emplace_back(person, make_message(MessageKind::election_war).b(2, candidate));
                }
            }
        }
    }
    if (s16(s_.mode) == 3) {  // total war after a refused ruling
        for (int i = 0; i < cnt; ++i) {
            for (int j = 0; j < cnt; ++j) {
                if (i != j && !locked(i, j)) {  // what a campaign keeps waits for the end of its lock (#2308)
                    set8(i, kTreaty, j, 6);
                    set8(j, kTreaty, i, 6);
                    set8(i, kAtt, j, 0x9C);
                    set8(j, kAtt, i, 0x9C);
                }
            }
        }
    }
}

// ---- answers to proposals -----------------------------------------------------------------------------------------
// How a takes a proposal of b: reputation, attitude, personality, leaders and a draw rnd(100) against `hardness`.
I Diplomacy::answer_class(int a, int b, I hardness, int comp) {
    hardness = s16(hardness);
    I s = s16(i8(a, kRep, b)) + s16(i8(a, kAtt, b));
    const I v7ee = i8(a, kV7EE, b);
    s = s16(s + v7ee);
    if (u8(a, kPers) == 4) {
        s = s + v7ee;
    }
    I bias = 0;
    if (u8(a, kPers) == 4 && u8(a, kV727, b) == 1) {
        bias = table(r_.relation_bias, 6);
    } else {
        bias = table(r_.relation_bias, u8(a, kPers));
    }
    const I bx = s16(hardness - bias);
    const I r = rnd(100);
    I score = s16(r + s - bx);
    if (comp <= 3) {
        score = s16(score + rel(a, comp, b));
    }
    refusal_penalty(a, b);
    if (comp <= 3) {
        static constexpr I kExtra[4][2] = {{30, 20}, {30, 20}, {50, 20}, {50, 50}};
        const I draw = rnd(kExtra[comp][0]);
        set_rel(a, comp, b, rel(a, comp, b) - (draw + kExtra[comp][1]));
    }
    if (u8(b, kPickCharm) != 0) {
        score = s16(score + 0x32);
    } else if (u8(b, kPickB2) != 0) {
        score = s16(score - 0x32);
    }
    if (u8(b, kPickB8) != 0) {
        score = s16(score + 0x19);
    }
    if (u8(b, kGov) == 3) {
        score = s16(score + 0x1E);
    }
    score = s16(score + leader_bonus(b));
    OPENMOO2_LOG_TRACE("sim", "diplomacy: empire {} takes a proposal of {}: score {} (hardness {}, component {})", a, b,
                       score, hardness, comp);
    if (score < -0x4B) {
        return 0;
    }
    if (score < -0x32) {
        return 2;
    }
    if (score < 0) {
        return 1;
    }
    return 3;
}

// A new game: attitudes by race, everything else cleared.
void Diplomacy::init_pair_state() {
    const int cnt = n();
    for (int a = 0; a < cnt; ++a) {
        for (int b = 0; b < cnt; ++b) {
            const auto idx = static_cast<std::size_t>(u8(a, kRace) * kDipRaces + u8(b, kRace));
            const I start = idx < r_.race_attitude.size() ? (r_.race_attitude[idx] & 0xFF) : 0;
            for (const int off : {kTreaty, kTrade, kResearch}) {
                set8(a, off, b, 0);
            }
            set8(a, kAtt, b, start);
            set8(a, kAttTarget, b, start);
            set8(a, kWarFlag, b, 0);
            for (const int off : {0x65F, 0x66F, 0x67F, 0x68F, 0x69F, 0x6AF, 0x6BF}) {
                set16(a, off, b, 0);
            }
            for (const int off : {0x64F, 0x6CF, kRep, 0x71F, 0x7EE, 0x88F, 0x72F, 0x70F, 0x717, 0x727, 0x74F, 0x657,
                                  0x757, 0x75F, 0x767, 0x76F, 0x787, 0x7DC}) {
                set8(a, off, b, 0);
            }
            for (const int off : {0x7F6, 0x7E4}) {
                set8(a, off, b, 0xFF);
            }
            for (const int off : {0x7CC, 0x63F, 0x6EF, 0x6FF, 0x777}) {
                set16(a, off, b, 0);
            }
            set16(a, 0x837, b, 0xFFFF);
            set8(a, kPending, b, 0xFF);
            set8(a, kV816, 0, 0);
            set16(a, kV817, b, 0);
            set16(b, kV817, a, 0);
        }
        set8(a, 0xE71, 0, 0xFF);
        set8(a, 0x7CB, 0, 0xFF);
        set16(a, 0x7C7, 0, 0xFFFF);
        set8(a, 0x7C9, 0, 0);
        set16(a, 0xE73, 0, 0);
    }
    for (int a = 0; a < cnt; ++a) {
        if (human(a)) {
            continue;
        }
        for (int b = a + 1; b < cnt; ++b) {
            if (human(b)) {
                const I pers = u8(a, kPers);
                if (pers >= 0 && pers < 6) {
                    const I v = r_.wish_start[static_cast<std::size_t>(pers)];
                    set16(a, 0x827, b, v);
                    set16(b, 0x827, a, v);
                }
            }
        }
    }
    s_.mode = 0;
    OPENMOO2_LOG_TRACE("sim", "diplomacy: pair state of {} empires set up", cnt);
}

}  // namespace openmoo2::sim
