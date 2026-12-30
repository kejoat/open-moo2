// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Diplomacy: the AI's own initiative (docs/re/diplomacy.md section 6): reactions to events, scare events, AI-AI
// treaties, the war planner, peace ending and the choice of the message to the human. A port of
// original/tools/diplomacy_ai.py; the order of the random draws is part of the contract.
#include <algorithm>

#include "diplomacy_math.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/diplomacy.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {

using namespace dipmath;
using I = Diplomacy::I;
using namespace dip;

// What the war planner holds against an empire: nothing, a candidate for the draw, or a certain target.
namespace {
constexpr int kPlanNone = 0;
constexpr int kPlanCandidate = 1;
constexpr int kPlanCertain = 2;
}  // namespace

// Computer empires count or forget the grievance of a relation event among themselves.
// ---- reaction to relation events (AI against AI) ------------------------------------------------------------------
void Diplomacy::ai_react_events() {
    for (int a = 0; a < n(); ++a) {
        for (int b = 0; b < n(); ++b) {
            if (human(a) || human(b)) {
                continue;
            }
            const I amt = i16(a, kEvAmt, b);
            if (amt == 0 || u8(a, kEvKind, b) == 0 || amt == kEvMessageOnly) {
                continue;
            }
            const I tr = s8(u8(a, kTreaty, b));
            I step = 2;
            if (tr < 1 || tr > 3) {
                step = (u8(a, kTrade, b) != 0 || u8(a, kResearch, b) != 0 || i16(a, kTribute, b) < 0) ? 2 : 1;
            }
            if (amt < 1) {
                I pers = u8(a, kPers);
                if (pers == 4 && u8(a, kV727, b) == 1) {
                    pers = 6;
                }
                const I thr = s16(table(r_.threat_bias, pers) + 2 * -amt);
                if (rnd(100) < thr || step == 2) {
                    count8(a, kRefusals, b, step);
                    set8(b, kRefusals, a, u8(a, kRefusals, b));
                } else {
                    set8(a, kEvKind, b, 0);
                }
            } else if (rnd(100) < s16(amt * 2)) {
                I v = (u8(a, kRefusals, b) - 1) & 0xFF;
                if (s8(v) < 0) {
                    v = 0;
                }
                set8(a, kRefusals, b, v);
                set8(b, kRefusals, a, v);
            } else {
                set8(a, kEvKind, b, 0);
            }
        }
    }
}

// Every other turn a large fleet (+0x60C above the galaxy's limit) frightens its neighbours.
// ---- scare events -------------------------------------------------------------------------------------------------
void Diplomacy::scare_events() {
    if ((stardate() - 35000) % 2 != 0) {
        return;
    }
    for (int i = 0; i < n(); ++i) {
        for (int j = 0; j < n(); ++j) {
            if (i == j || human(i) || human(j)) {
                continue;
            }
            if (i16(j, kMil) <= 0 || u8(j, kTreaty, i) == 2 || u8(j, kTreaty, i) == 3) {
                continue;
            }
            const I limit = (s_.galaxy_size + 1) * 3;
            if (i16(i, kMil) <= limit) {
                continue;
            }
            if (rnd(4) != 1) {
                continue;
            }
            const I per = cdiv(-(i16(i, kMil) - limit), s_.galaxy_size + 6 - difficulty());
            const I draw = rnd(4);
            I amount = cdiv(draw * per, 3);
            amount = s16((amount * 4) & 0xFFFF);
            relation_event(cdiv(amount, 2), i, j, 8, 0, 0);
            OPENMOO2_LOG_TRACE("sim", "diplomacy: the fleet of empire {} worries empire {} ({})", i, j, amount);
        }
    }
}

// `b` is a's ally: a joins the war against b's enemies.
// ---- alliance cascade ---------------------------------------------------------------------------------------------
void Diplomacy::ally_attacked(int a, int b) {
    if (u8(a, kTreaty, b) != 2) {
        return;
    }
    for (int k = 0; k < n(); ++k) {
        if (k == a) {
            continue;
        }
        if (s8(u8(b, kTreaty, k)) >= 4 && s8(u8(a, kTreaty, k)) < 4 && u8(a, kContact, k) == 1 && u8(a, kOwn, k) == 1 &&
            !locked(a, k)) {
            if (human(k)) {
                relation_event(-10000, k, a, 19, 0, 0);
                if (r_.fix_right_names) {
                    set8(a, kWarCause, k, k);  // the original leaves whom the last message to k named (#2398)
                }
            }
            set8(a, kWarCause, b, k);
            OPENMOO2_LOG_DEBUG("sim", "diplomacy: empire {} follows its ally {} into war against {}", a, b, k);
            declare_war(a, k);
        }
    }
}

// An empire leaves two alliances whose partners are at war with each other (the loop's third party is always i + 1).
void Diplomacy::ally_conflict() {
    for (int i = 0; i < n(); ++i) {
        const int k = i + 1;
        for (int j = i + 1; j < n(); ++j) {
            if (human(i) || human(j)) {
                continue;
            }
            if (k >= n()) {
                continue;
            }
            if (r_.fix_person_anywhere && human(k)) {
                continue;  // no alliance with a person ends unasked and untold, wherever he sits (#2400)
            }
            if (s8(u8(j, kTreaty, k)) >= 4 && u8(i, kTreaty, j) == 2 && u8(i, kTreaty, k) == 2) {
                OPENMOO2_LOG_DEBUG("sim", "diplomacy: empire {} leaves its alliances with {} and {}, they are at war",
                                   i, j, k);
                break_treaty(i, j);
                break_treaty(i, k);
                break;
            }
        }
    }
}

// Computer pairs sign pacts, alliances, agreements and tributes by a draw on relations, reputation and personality.
// ---- AI-AI treaties -----------------------------------------------------------------------------------------------
void Diplomacy::ai_treaties() {
    for (int i = 0; i < n(); ++i) {
        for (int j = 0; j < n(); ++j) {
            if (human(i) || human(j) || u8(i, kPickB2) != 0 || u8(j, kPickB2) != 0 || i == j) {
                continue;
            }
            if (rnd(250 - 40 * difficulty()) != 1) {
                continue;
            }
            if (u8(i, kContact, j) != 1) {
                continue;
            }
            if (s8(u8(i, kTreaty, j)) < 4 && rel(i, 0, j) >= -30) {
                I s = i8(i, kRep, j) + i8(i, kAtt, j);
                const I tr = u8(i, kTreaty, j);
                if (tr == 1) {
                    s += 20;
                }
                if (tr == 2) {
                    s += 40;
                }
                if (u8(i, kTrade, j) != 0) {
                    s += 10;
                }
                if (u8(i, kTrade, j) != 0) {  // the original tests the trade flag twice (the research flag was meant)
                    s += 10;
                }
                for (int k = 0; k < n(); ++k) {
                    if (k != i && k != j) {
                        if (s8(u8(i, kTreaty, k)) >= 4) {
                            s += 10;
                        }
                        if (s8(u8(j, kTreaty, k)) >= 4) {
                            s += 20;
                        }
                        if (s8(u8(j, kRefusals, k)) > 0) {
                            s += 5;
                        }
                    }
                }
                I wars_h = 0;
                I wars_ai = 0;
                for (int k = 0; k < n(); ++k) {
                    if (k != i && k != j) {
                        for (const int x : {j, i}) {
                            if (s8(u8(x, kTreaty, k)) >= 4) {
                                if (human(k)) {
                                    ++wars_h;
                                } else {
                                    ++wars_ai;
                                }
                            }
                        }
                    }
                }
                I draw = rnd(100);
                const I t = rel(i, 0, j) + draw + s + wars_h * 50 + table(r_.relation_bias, u8(j, kPers)) +
                            table(r_.relation_bias, u8(i, kPers));
                if (t >= 200 && u8(i, kTreaty, j) != 2 && u8(i, kTreaty, j) == 1 && wars_ai == 0) {
                    set_treaty(i, j, 2);
                } else if (t >= 100 && u8(i, kTreaty, j) != 1 && u8(i, kTreaty, j) != 2) {
                    set_treaty(i, j, 1);
                }
                draw = rnd(100);
                const I t2 = rel(i, 1, j) + draw + s + table(r_.relation_bias, u8(j, kPers));
                if (t2 > 110 && u8(i, kResearch, j) == 0) {
                    set8(i, kResearch, j, 1);
                    set8(j, kResearch, i, 1);
                } else if (t2 > 80 && u8(i, kTrade, j) == 0) {
                    set8(i, kTrade, j, 1);
                    set8(j, kTrade, i, 1);
                }
                draw = rnd(100);
                const I t3 = rel(i, 0, j) + draw + s + table(r_.relation_bias, u8(j, kPers)) +
                             table(r_.relation_bias, u8(i, kPers));
                const bool tribute_owed = n() > 0 && i16(i, kTribute, j) < 0;
                if (t3 > 150 && !tribute_owed) {
                    if (strength_ratio(i, j) < 100 && i16(i, kGross) < i16(j, kGross)) {
                        if (rnd(20) <= difficulty() + 1) {
                            (void)rnd(4);
                            set_tribute(i, j, 2);
                            const I e = rnd(3) + 3;
                            relation_event(e, i, j, 14, 0, 0);
                        }
                    }
                }
                OPENMOO2_LOG_TRACE("sim", "diplomacy: treaty round of {} with {}: scores {} / {} / {}", i, j, t, t2,
                                   t3);
            }
            ally_attacked(i, j);
            refusal_penalty(i, j);
            refusal_penalty(i, j);
            refusal_penalty(i, j);
        }
    }
    ally_conflict();
}

// A computer war that has lasted long enough ends, with a peace or with talks about a partner.
// ---- peace ending -------------------------------------------------------------------------------------------------
void Diplomacy::ai_peace() {
    for (int i = 0; i < n(); ++i) {
        if (human(i) || u8(i, kElim) != 0) {
            continue;
        }
        for (int j = 0; j < n(); ++j) {
            if (i == j || human(j) || u8(j, kElim) != 0) {
                continue;
            }
            if (u8(i, kTreaty, j) != 4 && u8(i, kTreaty, j) != 5) {
                continue;
            }
            if (u8(i, kContact, j) != 1 || locked(i, j)) {
                continue;
            }
            I cnt = 0;
            for (int k = 0; k < n(); ++k) {
                if (human(k) && u8(k, kElim) == 0 && k != i && k != j && s8(u8(i, kTreaty, k)) >= 4) {
                    ++cnt;
                }
            }
            if (90 - difficulty() * 15 - cnt * 20 < u8(i, kV717, j)) {
                const I third = peace_partner(i);
                OPENMOO2_LOG_TRACE("sim", "diplomacy: empire {} wants to end its war with {} (turns of war {})", i, j,
                                   u8(i, kV717, j));
                if (third == -1) {
                    make_peace(j, i);
                } else {
                    s_.peace_talks.emplace_back(i, static_cast<int>(third));
                    OPENMOO2_LOG_DEBUG("sim", "diplomacy: empire {} opens peace talks with {} as partner", i, third);
                    if (s_.hooks.surrender) {
                        s_.hooks.surrender(i, static_cast<int>(third));
                    }
                }
            }
        }
    }
}

// Marks every computer neighbour that is weaker than i and has no bond with it.
// ---- war planner --------------------------------------------------------------------------------------------------
void Diplomacy::mark_strong_neighbours(int i, PerEmpire<int>& kind, PerEmpire<int>& why) {
    for (int k = 0; k < n(); ++k) {
        if (!human(k) && u8(k, kElim) == 0 && i != k) {
            if (u8(i, kContact, k) == 1 && u8(i, kOwn, k) == 1) {
                if (strength_ratio(i, k) >= 100 && s8(u8(i, kBond, k)) < 1 && kind[static_cast<std::size_t>(k)] == 0) {
                    kind[static_cast<std::size_t>(k)] = kPlanCandidate;
                    why[static_cast<std::size_t>(k)] = 0x71;
                }
            }
        }
    }
}

// Each computer empire collects candidates and certain targets and declares war: certain ones all, else one drawn.
void Diplomacy::war_planner() {
    for (int i = 0; i < n(); ++i) {
        if (human(i) || u8(i, kElim) != 0) {
            continue;
        }
        if ((s_.flux_state == 2 || s_.flux_state == 4 || s_.flux_state == 6) && u8(i, kFluxFlag) != 1) {
            continue;
        }
        // kind[k] as above (3 = at war already), why[k] = the event number of the reason.
        PerEmpire<int> kind{};
        PerEmpire<int> why{};
        const auto K = [&kind](int k) -> int& { return kind[static_cast<std::size_t>(k)]; };
        const auto W = [&why](int k) -> int& { return why[static_cast<std::size_t>(k)]; };
        for (int k = 0; k < n(); ++k) {
            K(k) = (s8(u8(i, kTreaty, k)) >= 4 && u8(i, kContact, k) == 1 && i != k) ? 3 : 0;
            W(k) = 0;
        }
        // Aggressive empires (personality 3) pick a fight by chance.
        if (u8(i, kPers) == 3) {
            for (int k = 0; k < n(); ++k) {
                if (u8(i, kOwn, k) == 1 && s8(u8(i, kBond, k)) < 1 && u8(k, kElim) == 0 && K(k) == 0 && i != k) {
                    if (strength_ratio(i, k) >= 100 && !human(k)) {
                        if (rnd((difficulty() * difficulty() + 1) * 30) == 1) {
                            K(k) = kPlanCandidate;
                            W(k) = 0x14;
                        }
                    }
                }
            }
        }
        // A neighbour it dislikes, one per turn in rotation.
        for (int k = 0; k < n(); ++k) {
            if (!human(k) && u8(k, kElim) == 0 && i != k) {
                if (u8(i, kContact, k) == 1 && u8(i, kOwn, k) == 1 && s8(u8(i, kBond, k)) < 1) {
                    if (strength_ratio(i, k) >= 100 && K(k) == 0 && stardate() % n() == k) {
                        const I thr = cdiv(-i8(i, kAtt, k) - 5, 2 * difficulty() + 1);
                        if (rnd(100) <= thr) {
                            K(k) = kPlanCandidate;
                            W(k) = 0x44;
                        }
                    }
                }
            }
        }
        // A leader set on war, or a food shortage, marks every weaker neighbour.
        if (u8(i, kMood) == 1) {
            mark_strong_neighbours(i, kind, why);
        }
        if (rnd(100) < i16(i, kV7EC)) {
            mark_strong_neighbours(i, kind, why);
        }
        // An empire that attacked (+0x6FF) is a certain target.
        for (int k = 0; k < n(); ++k) {
            if (!human(k) && u8(k, kElim) == 0 && i != k) {
                if (u8(i, kContact, k) == 1 && u8(i, kOwn, k) == 1 && s8(u8(i, kBond, k)) < 1 && K(k) == 0 &&
                    i16(i, kV6FF, k) > 0) {
                    K(k) = kPlanCertain;
                    W(k) = 0x16;
                }
            }
        }
        // Nobody at war with a human is attacked.
        for (int k = 0; k < n(); ++k) {
            if (!human(k) && k != i && u8(k, kElim) == 0) {
                for (int m = 0; m < n(); ++m) {
                    if (human(m) && m != i && u8(m, kElim) == 0 && s8(u8(m, kTreaty, k)) >= 4) {
                        K(k) = kPlanNone;
                    }
                }
            }
        }
        // A weak enough neighbour, by the treaty between them and by the humans who own the same stars.
        for (int k = 0; k < n(); ++k) {
            if (!human(k) && u8(k, kElim) == 0 && i != k) {
                if (u8(i, kOwn, k) == 1 && K(k) == 0 && stardate() % n() == k && s8(u8(i, kBond, k)) < 1) {
                    I v = s16(table(r_.relation_bias, temper(i, k)) * 3);
                    const I draw = rnd(200);
                    v = v + draw + 0x7D + difficulty() * 0x19;
                    if (u8(i, kTreaty, k) == 1) {
                        v += 0x32;
                    }
                    if (u8(i, kTreaty, k) == 2) {
                        v += 0x64;
                    }
                    if (u8(i, kTreaty, k) == 3) {
                        v += 0xC8;
                    }
                    if (u8(i, kTrade, k) != 0) {
                        v += 0x32;
                    }
                    if (u8(i, kResearch, k) != 0) {
                        v += 0x32;
                    }
                    if (i16(i, kTribute, k) == 1) {
                        v += 0x32;
                    }
                    if (i16(i, kTribute, k) == 2) {
                        v += 0x64;
                    }
                    for (int m = 0; m < n(); ++m) {
                        if (human(m) && u8(m, kElim) == 0 && m != k && m != i && u8(m, kOwn, k) == 1) {
                            const I r = strength_ratio(m, i);
                            if (r > 100) {
                                v -= strength_ratio(m, i);
                            }
                        }
                    }
                    if (strength_ratio(i, k) >= s16(v)) {
                        K(k) = kPlanCandidate;
                        W(k) = 0x17;
                    }
                }
            }
        }
        // From level 3 up only one war among the computer empires at a time.
        if (difficulty() >= 3) {
            for (int m = 0; m < n(); ++m) {
                if (!human(m) && m != i && u8(m, kElim) == 0) {
                    for (int q = 0; q < n(); ++q) {
                        if (!human(q) && q != i && q != m && u8(q, kElim) == 0 && s8(u8(q, kTreaty, m)) >= 4) {
                            K(m) = kPlanNone;
                        }
                    }
                }
            }
        }
        for (int k = 0; k < n(); ++k) {
            if (locked(i, k)) {
                K(k) = kPlanNone;
            }
            if (K(k) == kPlanCertain && s8(u8(i, kBond, k)) < 1 && k != i) {
                if (human(k)) {
                    relation_event(-10000, k, i, W(k), 0, 0);
                }
                declare_war(i, k);
                OPENMOO2_LOG_DEBUG("sim", "diplomacy: war planner of empire {} attacks {} (reason {}, certain)", i, k,
                                   W(k));
            }
        }
        I wars = 0;
        I cand = 0;
        for (int k = 0; k < n(); ++k) {
            if (s8(u8(i, kBond, k)) < 1 && i != k) {
                if (s8(u8(i, kTreaty, k)) >= 4) {
                    ++wars;
                }
                if (i16(i, kPlan) != -1) {
                    ++wars;
                }
                if (K(k) == kPlanCandidate) {
                    ++cand;
                }
            }
        }
        if (wars == 0 && cand > 0) {
            OPENMOO2_LOG_TRACE("sim", "diplomacy: war planner of empire {}: {} wars or plans, {} candidates", i, wars,
                               cand);
            I r = rnd(cand);
            for (int m = 0; m < n(); ++m) {
                if (K(m) == kPlanCandidate && i != m) {
                    r = (r - 1) & 0xFFFF;
                    if (r == 0) {
                        if (human(m)) {
                            relation_event(-10000, m, i, W(m), 0, 0);
                        }
                        declare_war(i, m);
                        OPENMOO2_LOG_DEBUG("sim", "diplomacy: war planner of empire {} attacks {} (reason {}, drawn)",
                                           i, m, W(m));
                        break;
                    }
                }
            }
        }
    }
}

// ---- the whole planner pass ---------------------------------------------------------------------------------------
// All computer initiative of the turn.
void Diplomacy::ai_planners() {
    ai_ask_human();
    OPENMOO2_LOG_TRACE("sim", "diplomacy: computer planners run, turn state {} of {} empires", s_.flux_state, n());
    scare_events();
    ai_react_events();
    ai_treaties();
    war_planner();
    ai_peace();
    tech_swap();
}

// ---- AI messages to the human -------------------------------------------------------------------------------------
// `a` answers b's grievance with war, or notes it for a later attack.
void Diplomacy::war_counter_message(int a, int b, I kind) {
    const I v837 = i16(a, kMemTarget, b);
    if (v837 != -1 && i32(a, kMemValue, b) >= 200 && temper(a, b) != 4) {
        set16(a, kPlan, 0, v837);
        OPENMOO2_LOG_DEBUG("sim", "diplomacy: empire {} keeps a war plan against planet {} of empire {}", a, v837, b);
        set8(a, kPlanByte9, 0, kind + 0x46);
        if (r_.fix_secret_attacks || r_.fix_revenge_plan) {  // the original never notes whom the plan is against
            set8(a, kPlanAgainst, 0, b);
        }
        if (r_.fix_revenge_plan) {
            // The original starts no wait here, and ai_ask_human drops a plan without one in the next turn, before a
            // fleet can leave (#2583). The shortest wait of the plans made there, without a draw; the end of this turn
            // takes one off, which leaves 20 turns for a fleet.
            constexpr I kShortestWait = 21;
            set8(a, kV816, 0, std::max(u8(a, kV816), kShortestWait));
        }
        return;
    }
    const I num = s32((i32(a, kPower, b) + 1) * 100);
    const I den = i32(b, kPower, a) + 1;
    if (cdiv(num, den) > 0x42) {
        declare_war(b, a, EndedBy::second);
        set8(a, kEvPool, b, kind + 0x38);
        OPENMOO2_LOG_DEBUG("sim", "diplomacy: empire {} answers {} with war (event {})", b, a, kind);
    }
}

// What a computer empire says to b about its last event: protest, demand, broken treaty or war.
void Diplomacy::react_to_event(int a, int b) {
    const I amt = i16(a, kEvAmt, b);
    if (amt == 0 || locked(a, b)) {
        OPENMOO2_LOG_TRACE("sim", "diplomacy: empire {} has no event to answer from {}", a, b);
        return;
    }
    if (s8(u8(a, kTreaty, b)) >= 4) {
        war_talk(a, b);
        return;
    }
    if (!((u8(b, kPickB2) != 1 && u8(a, kPickB2) != 1) || amt == -10000)) {
        return;
    }
    I pv = (u8(a, kPers) == 4 && u8(a, kV727, b) == 1) ? 6 : u8(a, kPers);
    I x = s16(iabs(2 * amt) - table(r_.relation_bias, pv) - i8(a, kRep, b) - i8(a, kV7EE, b));
    const I kind = u8(a, kEvKind, b);
    if (kind == 9 && s8(u8(a, kPlanWar)) == b) {
        x = 100;
        set8(a, kPlanWar, 0, 0xFF);
    }
    if (i8(a, kAtt, b) < 0) {
        x = s16(x - i8(a, kAtt, b));
    }
    const I thresholds[3] = {x, cdiv(x, 2), cdiv(x, 4)};
    for (const I thr : thresholds) {
        if (rnd(100) <= thr) {
            count8(a, kRefusals, b, 1);
        }
    }
    const I treaty = u8(a, kTreaty, b);
    OPENMOO2_LOG_TRACE("sim", "diplomacy: empire {} reacts to event {} of empire {}: threshold {}, refusals {}", a,
                       kind, b, x, u8(a, kRefusals, b));
    const bool has_deal = treaty == 1 || treaty == 2 || u8(a, kTrade, b) != 0 || u8(a, kResearch, b) != 0;
    if (kind >= 1 && kind <= 9) {
        set8(a, kV6CF, b, kind);
    }
    I ref = s8(u8(a, kRefusals, b));
    if (ref > 0 && temper(a, b) == 4 && has_deal) {
        if (counts_against_first(EndedBy::second)) {  // with the repair no grudge against whom it leaves itself
            set8(a, kV727, b, 1);
            set8(b, kV727, a, 1);
        }
        declare_war(b, a, EndedBy::second);
        set8(a, kEvPool, b, 0x42);
        return;
    }
    ref = s8(u8(a, kRefusals, b));
    if (ref >= 3 || (ref >= 2 && !has_deal)) {
        war_counter_message(a, b, kind);
        return;
    }
    if (ref == 1) {
        set8(a, kEvPool, b, kind + (has_deal ? 0x26 : 0x12));
        return;
    }
    if (ref == 2 && has_deal) {
        pv = (u8(a, kPers) == 4 && u8(a, kV727, b) == 1) ? 6 : u8(a, kPers);
        if (rnd(100) <= table(r_.offer_chance, pv)) {
            if (build_offer(a, b, 1, 6, 1, 1, 1) != 0) {
                set8(a, kEvPool, b, kind + 0x1B);
                queue_offer(a, b);
                return;
            }
        }
        // The statement names the last of them; with the repair the routines themselves do not write it down.
        const I named = u8(a, kTrade, b) != 0 ? 7 : (u8(a, kResearch, b) != 0 ? 8 : treaty);
        break_treaty(b, a, EndedBy::second);
        end_research(b, a, EndedBy::second);
        end_trade(b, a, EndedBy::second);
        if (!counts_against_first(EndedBy::second)) {
            set8(a, kV6DF, b, named);
        }
        set8(a, kEvPool, b, kind + 0x2F);
    }
}

// A remark about an agreement that works, sometimes with an offer.
void Diplomacy::pact_event_message(int a, int b) {
    const I kind = u8(a, kEvKind, b);
    I thr = 3;
    if (kind == 0xF) {
        thr = 10;
    }
    if (kind == 0x10) {
        thr = 20;
    }
    if (rnd(100) > thr) {
        return;
    }
    set8(a, kRefusals, b, 0);
    if (kind == 0xC) {
        set8(a, kEvPool, b, 0x59);
    } else if (kind == 0xD) {
        set8(a, kEvPool, b, 0x5A);
    } else if (kind == 0xE) {
        set8(a, kEvPool, b, 0x5B);
    } else if (kind == 0xF) {
        if (s8(u8(a, kV7E4, b)) != -1) {
            set8(a, kV7E4, b, 0xFF);
            set8(a, kEvPool, b, 0x5D);
            return;
        }
        const I draw = rnd(100);
        if (draw + i8(a, kAtt, b) >= 0x4B) {
            set8(a, kEvPool, b, 0x5E);
            return;
        }
        if (rnd(3) == 1) {
            if (build_offer(b, a, 0, 4, 1, 1, 0) != 0) {
                set16(a, kOfferWord, b, s_.offer_bc);
                set8(a, kEvPool, b, 0x5D);
                set8(a, kOfferByte, b, s_.offer_tech);
                queue_offer(a, b);
                return;
            }
        }
        set8(a, kEvPool, b, 0x5C);
    } else if (kind == 0x10) {
        if (rnd(4) == 1 && build_offer(b, a, 0, 4, 1, 1, 0) != 0) {
            set8(a, kEvPool, b, 0x60);
            queue_offer(a, b);
        } else {
            set8(a, kEvPool, b, 0x5F);
        }
    }
}

// `a` joins its ally b against one of b's enemies (one chance in ten).
void Diplomacy::ally_war_message(int a, int b) {
    if (u8(a, kTreaty, b) != 2) {
        return;
    }
    if (rnd(10) != 1) {
        return;
    }
    int pick = -1;
    for (int k = 0; k < n(); ++k) {
        if (k != a && k != b && (u8(k, kTreaty, b) == 4 || u8(k, kTreaty, b) == 5) && u8(a, kContact, k) == 1 &&
            u8(a, kOwn, k) == 1 && s8(u8(a, kTreaty, k)) < 4 && !locked(a, k)) {
            pick = k;
        }
    }
    if (pick != -1) {
        set8(a, kEvPool, b, 0x46);
        set8(a, kWarCause, b, pick);
        OPENMOO2_LOG_DEBUG("sim", "diplomacy: empire {} takes up the war of its ally {} against {}", a, b, pick);
        declare_war(a, pick);
    }
}

// `a` asks its ally b to join a war (one chance in ten).
void Diplomacy::ally_peace_message(int a, int b) {
    if (u8(a, kTreaty, b) != 2) {
        return;
    }
    if (rnd(10) != 1) {
        return;
    }
    int pick = -1;
    for (int k = 0; k < n(); ++k) {
        if (k != a && k != b && s8(u8(k, kTreaty, a)) >= 4 && u8(b, kContact, k) == 1 && u8(b, kOwn, k) == 1 &&
            s8(u8(b, kTreaty, k)) < 4 && !locked(b, k)) {
            pick = k;
        }
    }
    if (pick != -1) {
        OPENMOO2_LOG_DEBUG("sim", "diplomacy: empire {} asks its ally {} to join the war against {}", a, b, pick);
        set8(a, kEvPool, b, 0x56);
        set8(a, kWarCause, b, pick);
    }
}

// For every computer empire and human: the one message of this turn, from the event, the war or a wish.
void Diplomacy::ai_messages() {
    clamp_rel_all();
    for (int i = 0; i < n(); ++i) {
        for (int j = 0; j < n(); ++j) {
            if (!(u8(i, kContact, j) == 1 && u8(i, kEvPool, j) == 0 && !human(i) && human(j) && u8(j, kElim) == 0 &&
                  u8(i, kElim) == 0 && (u8(i, kTreaty, j) != 6 || u8(i, kPrevTreaty, j) != 6))) {
                continue;
            }
            const I kind = u8(i, kEvKind, j);
            if (s_.mode == 3) {
                if (kind != 0 && kind < 12) {
                    const I r = rnd(100);
                    if (r <= iabs(cdiv(i16(i, kEvAmt, j), 10))) {
                        set8(i, kEvPool, j, 0x7B);
                    }
                }
            } else {
                const I pers = u8(i, kPers);
                if (kind < 0x11) {
                    if (kind < 10) {
                        if (kind != 0) {
                            react_to_event(i, j);
                        }
                    } else if (kind < 12) {
                        if (s8(u8(i, kTreaty, j)) < 4 && !locked(i, j)) {
                            const I pv = (pers == 4 && u8(i, kV727, j) == 1) ? 6 : pers;
                            const bool deal = u8(i, kTreaty, j) == 1 || u8(i, kTreaty, j) == 2 ||
                                              u8(i, kTrade, j) != 0 || u8(i, kResearch, j) != 0;
                            if (pv == 4 && deal) {
                                set8(i, kV727, j, 1);
                                set8(j, kV727, i, 1);
                                set8(i, kEvPool, j, 0x42);
                            } else {
                                set8(i, kEvPool, j, kind < 11 ? 0x50 : 0x51);
                            }
                            declare_war(j, i);
                        }
                    } else {
                        pact_event_message(i, j);
                    }
                } else if (kind < 0x12) {
                    set8(i, kEvPool, j, pers + 1);
                } else if (kind < 0x14) {
                    if (kind < 0x13) {
                        if (i8(i, kAtt, j) < 0 && s8(u8(i, kTreaty, j)) < 4) {
                            set8(i, kEvPool, j, pers + 7);
                        } else {
                            set8(i, kEvPool, j, pers + 13);
                        }
                    } else {
                        set8(i, kEvPool, j, 0x46);
                    }
                } else if (kind < 0x15) {
                    set8(i, kEvPool, j, 0x6C);
                } else if (kind < 0x16) {
                    set8(i, kEvPool, j, 0x52);
                } else if (kind < 0x17) {
                    set8(i, kEvPool, j, 0x50);
                } else if (kind == 0x17) {
                    set8(i, kEvPool, j, 0x6F);
                }
                if (u8(i, kEvPool, j) == 0 && s8(u8(i, kTreaty, j)) > 3) {
                    war_talk(i, j);
                }
                if (u8(i, kEvPool, j) == 0) {
                    ally_peace_message(i, j);
                }
                if (u8(i, kEvPool, j) == 0) {
                    ally_war_message(i, j);
                }
                if (u8(i, kEvPool, j) == 0) {
                    ai_wish(i, j);
                }
            }
            const I m = u8(i, kEvPool, j);
            if (((m > 0x12 && m < 0x39) || (m > 0x55 && m < 0x6C) || (m > 0x7B && m < 0x7E)) &&
                (u8(i, kPickB2) == 1 || u8(j, kPickB2) == 1)) {
                set8(i, kEvPool, j, 0);
                set8(j, kEvPool, i, 0);
            }
            OPENMOO2_LOG_DEBUG("sim", "diplomacy: empire {} has message {} for empire {} (event {})", i,
                               u8(i, kEvPool, j), j, u8(i, kEvKind, j));
        }
    }
}

}  // namespace openmoo2::sim
