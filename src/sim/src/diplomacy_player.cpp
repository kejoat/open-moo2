// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Diplomacy: the human player's actions on the audience scene (docs/re/diplomacy-actions.md, issue #190): the bonds of
// a new trade or research treaty, the AI's reaction to something the human ended, and the payment of an accepted
// counter-offer. The rules of the proposals themselves (answer, treaty changes, penalties) are in diplomacy.cpp and
// diplomacy_talk.cpp; the command layer (commands_diplomacy.cpp) wires them in the original's order.
#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>

#include "diplomacy_math.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/diplomacy.hpp"
#include "openmoo2/sim/research_view.hpp"

namespace openmoo2::sim {

using namespace dipmath;
using I = Diplomacy::I;
using namespace dip;

// A new treaty raises the bond of both sides.
void Diplomacy::add_treaty_bond(int a, int b) {
    count8(a, kBond, b, bond_unit(a, b));
    count8(b, kBond, a, bond_unit(b, a));
}

void Diplomacy::set_offer(const Offer& offer) {
    s_.offer_bc = offer.bc;
    s_.offer_tech = offer.tech;
    s_.offer_star = offer.star;
    s_.offer_treaty = offer.treaty;
}

// Puts the current offer (treaty, tech, money, star) into both records.
void Diplomacy::write_offer_queue(int a, int b) {
    for (const auto& [x, y] : {std::pair{a, b}, std::pair{b, a}}) {
        set8(x, 0x75F, y, s_.offer_treaty);
        set8(x, 0x767, y, s_.offer_tech);
        set16(x, 0x777, y, s_.offer_bc);
        set16(x, 0x7B7, y, s_.offer_star);
    }
}

// How an AI takes a treaty or tribute the human ended: maybe war; returns the message number.
int Diplomacy::break_reaction(int kind, int human, int ai) {
    // Both draws are made before anything is tested, as the original does.
    const I trend = power_trend(ai, human);
    I value = rnd(200) - trend;
    value -= war_partners(ai, human) * 50;
    const bool tribute = kind == 9 || kind == 10;
    const I roll = rnd(tribute ? 150 : 100);
    const I limit = table(r_.treaty_end_pct, u8(ai, kPers));
    const bool angry = roll <= limit && s16(value) > (tribute ? 0x4B : 100);
    const int fourth = u8(ai, kPers) == 4 ? 1 : 0;
    // The original writes the "retaliation" message first and then always overwrites it with the plain one.
    OPENMOO2_LOG_DEBUG("sim",
                       "diplomacy: empire {} ended treaty kind {} with {}: angry {} (value {}, roll {} of limit {})",
                       human, kind, ai, angry, value, roll, limit);
    switch (kind) {
        case 1:
        case 2:
            if (angry) {
                declare_war(human, ai, EndedBy::second);
            }
            set8(human, 0x727, ai, 1);
            set8(ai, 0x727, human, 1);
            return 0x99 + fourth;
        case 7:
        case 8:
            if (angry && (u8(ai, kTreaty, human) == 1 || u8(ai, kTreaty, human) == 2)) {
                break_treaty(human, ai, EndedBy::second);
            }
            return kind == 7 ? 0x9C : 0x9E;
        default:
            if (angry) {
                declare_war(human, ai, EndedBy::second);
            }
            return 0xAB + fourth;
    }
}

// The most expensive finished field, in steps of 25.
I Diplomacy::best_field_cost(int p) const {
    I best = 0;
    for (int f = 0; f < kResearchFields; ++f) {
        const auto k = static_cast<std::size_t>(f);
        if (best < res_.field_cost[k] &&
            field_counts(s_.core.players, p, f, res_.field_apps[k], res_.repeat_each_tech)) {
            best = res_.field_cost[static_cast<std::size_t>(f)];
        }
    }
    return cdiv(best, 25);
}

// How far b is ahead of a in research, percent, -300..300.
I Diplomacy::tech_gap(int a, int b) const {
    const I own = s16(best_field_cost(a));
    if (own == 0) {
        return 300;
    }
    const I r = cdiv((s16(best_field_cost(b)) - own) * 100, own);
    return std::max<I>(-300, std::min<I>(300, r));
}

// The human h demands something of the AI a: the score decides yes, refusal or war.
DemandAnswer Diplomacy::demand_answer(int h, int a, int kind, int third, I star_population) {
    DemandAnswer out;
    I score = s16(power_trend(h, a));
    score += pop_gap(h, a);
    score = cdiv(s16(tech_gap(h, a)) + score, 3);
    score += rnd(200);
    score += s16(worst_relation(h, a));
    // A grudge of the AI replaces its personality in the bias.
    const bool grudge = u8(a, kPers) == 4 && u8(h, kV727, a) == 1;
    const I bias = table(r_.relation_bias, grudge ? 6 : u8(a, kPers));
    score += 2 * bias;
    // Each kind of demand (kind 0..8) costs score points.
    if (kind <= 8) {
        const I base = score;
        switch (kind) {
            case 0: {
                const I t = u8(a, kTreaty, third);
                score = t == 1 ? base - 0x4B : (t == 2 ? base - 0x96 : base - 0x19);
                score = s16(score) - cdiv(i8(a, kAtt, third), 2);
                score = s16(score) - cdiv(s16(power_trend(a, third)), 4);
                if (u8(third, kCtl) != 100) {
                    score -= 0x19;
                }
                break;
            }
            case 1:
                score = base - (table(r_.relation_bias, u8(third, kPers)) + 0x50);
                if (u8(third, kCtl) == 100) {
                    score = 0;
                }
                break;
            case 2:
                score = base - s16(i8(a, kAtt, third) * 2);
                break;
            case 4:
                score = base - 0x96;
                break;
            case 6: {
                const I v = static_cast<I>(tech_.tech_value(h, third, tech_.rival_tiers(h)));
                // On the harder levels the product does not fit 32 bits either (#1226).
                const I price = r_.fix_demand_dear_tech ? v * 100 : s32(v * 100);
                score = base - cdiv(price, s16(best_field_cost(h)));
                break;
            }
            case 7: {
                I share = cdiv(s32(s16(star_population) * 1000), i16(a, kPop));
                share = s16(share) > 300 ? 300 : s16(share);
                score = base - share;
                break;
            }
            default:  // 3, 5, 8
                score = base - 0x32;
                break;
        }
    }
    for (int k = 0; k < 5; ++k) {
        refusal_penalty(h, a);
    }
    // The price of a very valuable technology is beyond 16 bits: the original cuts it, and a no turns into a yes
    // (#1226).
    const I s = r_.fix_demand_dear_tech ? std::clamp<I>(score, -32768, 32767) : s16(score);
    bool accepted = false;
    const bool pact = u8(h, kTreaty, a) == 1 || u8(h, kTreaty, a) == 2;
    const auto bad_mood = [&]() {  // refusal counters up, the human's attitude about the AI -10 (mirrored)
        count8(h, kRefusals, a, 1);
        count8(a, kRefusals, h, 1);
        // fix.diplomacy.relation_overflow: also a value that stands far below the limit does not wrap.
        const I next = i8(h, kAttTarget, a) - 10;
        set8(h, kAttTarget, a, r_.fix_relation_overflow ? std::max<I>(next, -100) : next);
        if (i8(h, kAttTarget, a) < -100) {
            set8(h, kAttTarget, a, 0x9C);
        }
        set8(a, kAttTarget, h, u8(h, kAttTarget, a));
        out.message = 0xA7;
    };
    // A campaign that keeps the treaty of the two lets neither a war nor the end of a pact happen: so nobody announces
    // it, and trade and research go on, too (#1225).
    const bool kept = locked(h, a);
    const auto mood_war = [&]() {
        if (kept) {
            bad_mood();
            return;
        }
        out.message = 0xA5;
        declare_war(h, a, EndedBy::second);
    };
    if (pact) {
        if (s < -100 || temper(a, h) == 6) {
            mood_war();
        } else if (s < -50 && !kept) {
            count8(h, kRefusals, a, 1);
            count8(a, kRefusals, h, 1);
            out.message = 0xA6;
            break_treaty(h, a, EndedBy::second);
            end_research(h, a, EndedBy::second);
            end_trade(h, a, EndedBy::second);
        } else if (s < -25) {
            bad_mood();
        } else if (s < 0) {
            out.message = 0xA8;
        } else {
            out.message = 0xA9;
            accepted = true;
        }
    } else if (s < -150 || temper(a, h) == 6) {
        mood_war();
    } else if (s < -75) {
        bad_mood();
    } else if (s < 0) {
        out.message = 0xA8;
    } else if (s > 0) {
        out.message = 0xA9;
        accepted = true;
    }
    out.accepted = accepted;
    if (accepted && kind == 5) {
        const I t = 10 + rnd(50);
        set8(a, kV806, third, t + rnd(50));
    }
    OPENMOO2_LOG_DEBUG("sim",
                       "diplomacy: demand kind {} of empire {} to {} (third {}): score {}, accepted {}, message {}",
                       kind, h, a, third, s, accepted, out.message);
    return out;
}

// The AI's thanks for a gift: its value by kind (money, star map, tech, system) warms the attitude.
int Diplomacy::gift_thanks(int g, int t, int kind, I amount, I star_population, bool small) {
    set8(t, kV6E7, g, kind);
    int message = 0;
    I x = 0;
    switch (kind) {
        case 1: {
            message = 0xA3;
            I up = i32(g, kUpkeep);
            up = up < 10 ? 10 : up;
            x = s16(cdiv(cdiv(s16(amount), up), 10));
            x = x > 8 ? 8 : x;
            break;
        }
        case 2:
            message = 0xA2;
            x = 2;
            break;
        case 3: {
            message = 0xA1;
            I best = 1;
            for (int k = 0; k < 0xCC; ++k) {
                if (u8(g, kAppState + k) == 3) {
                    best = std::max(best, tier_rank(res_.app_field[static_cast<std::size_t>(k)]));
                }
            }
            x = cdiv(tier_rank(res_.app_field[static_cast<std::size_t>(s16(amount))]) * 5, best);
            x = small ? cdiv(x, kSmallTechnologyShare) : x;
            break;
        }
        case 4:
            message = 0xA4;
            x = cdiv(s16(star_population), 2) + 1;
            break;
        default:
            break;
    }
    if (x != 0) {
        set16(g, kV817, t, cdiv(i16(g, kV817, t), s16(x)));
        set16(t, kV817, g, cdiv(i16(t, kV817, g), s16(x)));
    }
    OPENMOO2_LOG_DEBUG("sim", "diplomacy: gift kind {} of empire {} to {}: worth {}", kind, g, t, x);
    const I bonus = x * (rnd(4) + 4);
    if (i8(g, kAtt, t) + bonus > 100) {
        set8(g, kAtt, t, 100);
    } else {
        set8(g, kAtt, t, u8(g, kAtt, t) + bonus);
    }
    if (i8(g, kAtt, t) > 100) {
        set8(g, kAtt, t, 100);
    }
    if (i8(g, kAttTarget, t) + x > 100) {
        set8(g, kAttTarget, t, 100);
    } else {
        set8(g, kAttTarget, t, u8(g, kAttTarget, t) + x);
    }
    if (i8(g, kAttTarget, t) > 100) {
        set8(g, kAttTarget, t, 100);
    }
    set8(t, kAttTarget, g, u8(g, kAttTarget, t));
    set8(t, kAtt, g, u8(g, kAtt, t));
    return message;
}

// Sets the AI's countdown.
void Diplomacy::start_leave_timer(int ai, int human) {
    const I t = 10 + rnd(50);
    set8(ai, kV80E, human, t + rnd(50));
}

// Whether a technology counts less for a computer empire: measured by the middle one it could begin to research now.
// The best one would be too strict: an empire rates its favourite many times above all others.
bool Diplomacy::small_technology(int taker, I value) const {
    if (!r_.small_technologies_less || human(taker)) {
        return false;
    }
    const auto rival = tech_.rival_tiers(taker);
    std::vector<I> wanted;
    for (const int app : tech_.selectable_apps(taker)) {
        if (const I worth = tech_.tech_value(taker, app, rival); worth > 0) {
            wanted.push_back(worth);
        }
    }
    if (wanted.empty()) {
        return false;
    }
    // Of two in the middle the lower one: with two to choose from the other one is the favourite.
    const auto middle = wanted.begin() + static_cast<std::ptrdiff_t>((wanted.size() - 1) / 2);
    std::ranges::nth_element(wanted, middle);
    const bool small = value * kSmallTechnologyShare < *middle;
    OPENMOO2_LOG_DEBUG("sim",
                       "diplomacy: a technology worth {} to empire {}, the middle one it could research {}: small={}",
                       value, taker, *middle, small);
    return small;
}

// Counts gifts up and refusals down, by personality.
void Diplomacy::remember_gift(int a, int b, bool good, bool small) {
    const I before = i16(a, kV827, b);
    I v = before;
    if (good) {
        if (v < 0) {
            switch (u8(a, kPers)) {
                case 1:
                case 2:
                case 3:
                case 4:
                case 5:
                    v = 1;
                    break;
                default:
                    break;
            }
            if (u8(a, kPers) == 0) {
                v += 1;
            }
        } else {
            v += 1;
        }
    } else if (v < 1) {
        v -= 1;
    } else {
        switch (u8(a, kPers)) {
            case 1:
            case 2:
            case 3:
                v = cdiv(v, 2);
                break;
            case 4:
                if (u8(a, kV727, b) != 1) {
                    break;
                }
                v = -1;
                break;
            case 0:
                v = -1;
                break;
            case 5:
                v -= 1;
                break;
            default:
                break;
        }
    }
    if (good && small) {
        v = std::max(before, std::min<I>(v, 1));
    }
    set16(a, kV827, b, v);
    set16(b, kV827, a, v);
}

// Pays an accepted counter-offer of the AI.
bool Diplomacy::apply_counter_offer(int human, int ai, const AudienceReply& reply) {
    OPENMOO2_LOG_DEBUG("sim", "diplomacy: empire {} pays counter-offer kind {} to {}", human, reply.out_kind, ai);
    switch (reply.out_kind) {
        case 1:
            set32(human, kTreasury, 0, i32(human, kTreasury) - reply.out_bc);
            set32(ai, kTreasury, 0, i32(ai, kTreasury) + reply.out_bc);
            return true;
        case 2:
            return true;  // the caller hands the system over (it owns the star table)
        case 3:
            set16(human, kTribute, ai, reply.out_treaty);
            return true;
        case 4:
            gain_tech(ai, static_cast<int>(reply.out_tech));
            return true;
        default:
            return true;
    }
}

}  // namespace openmoo2::sim
