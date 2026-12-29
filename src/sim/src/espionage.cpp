// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Espionage: spy counts, the contest of the spies, theft, sabotage, the AI's spy plan and the spy-hunting leaders
// (docs/re/espionage.md). A line-by-line port of original/tools/espionage.py; the order of the random draws is part of
// the contract.
#include "openmoo2/sim/espionage.hpp"

#include <algorithm>
#include <numeric>

#include "diplomacy_math.hpp"
#include "economy_internal.hpp"
#include "openmoo2/core/log.hpp"

namespace openmoo2::sim {

using namespace dipmath;
using I = Espionage::I;

namespace {
// Player fields espionage reads (spy bytes, technologies, government, the spy picks, contacts and agreements).
constexpr int kSpies = 0xE57;  // u8[8]: spies against each empire (low 6 bits count, top 2 bits mode)
constexpr int kTech = 0x117;   // u8[212]: 3 = technology known
constexpr int kTargetField = 0x321;
constexpr int kNoContactCd = 0x806;
constexpr int kGovernment = 0x89F;
constexpr int kPickSpy = 0x8A8;
constexpr int kPickSpy10 = 0x8B8;
constexpr int kPickFamous = 0x8BD;
constexpr int kElim = 0x24;
constexpr int kCtl = 0x28;
constexpr int kContact = 0x584;
constexpr int kTreaty = 0x627;
constexpr int kTrade = 0x62F;
constexpr int kResearchFlag = 0x637;
constexpr int kPers = 0x27;
// Leader and colony record fields.
constexpr int kLExp = 0x24;
constexpr int kLSkillChance = 0x26;
constexpr int kLSkillAtt = 0x27;
constexpr int kLSkillDef = 0x28;
constexpr int kLStatus = 0x39;
constexpr int kLEmployer = 0x3A;
constexpr int kCOwner = 0;
constexpr int kCPlanet = 2;
constexpr int kCBuildings = 0x136;
constexpr int kBuildings = 49;
constexpr int kApps = 0xCC;
constexpr int kModeHide = 2;
}  // namespace

// The research cost of a field.
I Espionage::cost_at(I field) const {
    // The model indexes with the field id, a negative one counts from the end of the table.
    return res_.field_cost[static_cast<std::size_t>(field < 0 ? field + kResearchFields : field)];
}

// A spy byte: count (max 63) and mode (0 steal, 1 sabotage, 2 hide).
I Espionage::spies(int p, int o) const {
    return u8(p, kSpies, o) & 0x3F;
}
I Espionage::mode(int p, int o) const {
    return u8(p, kSpies, o) >> 6;
}
void Espionage::set_spies(int p, int o, I n) {
    set8(p, kSpies, o, (u8(p, kSpies, o) & 0xC0) | (n & 0x3F));
}
void Espionage::set_mode(int p, int o, I m) {
    set8(p, kSpies, o, (u8(p, kSpies, o) & 0x3F) | ((m << 6) & 0xFF));
}
I Espionage::add_spy(int p, int o) {
    const I n = (u8(p, kSpies, o) & 0x3F) + 1;
    if (n > kMaxSpies) {
        return 0;
    }
    set8(p, kSpies, o, n);
    return n;
}

// The spies of a against b come home.
void Espionage::return_spies(int a, int b) {
    I n = spies(a, b);
    if (n != 0) {
        n += spies(a, a);
        set_spies(a, a, std::min<I>(n, kMaxSpies));
        set_spies(a, b, 0);
    }
    OPENMOO2_LOG_TRACE("sim", "espionage: empire {}: spies against {} are home, now {}", a, b, spies(a, a));
}

// Empires that lost contact lose their agreements and call their spies back.
void Espionage::release_lost_contacts() {
    for (int p = n() - 1; p >= 0; --p) {
        for (int o = n() - 1; o >= 0; --o) {
            if (u8(p, kContact, o) == 0) {
                set8(p, kTrade, o, 0);
                set8(p, kResearchFlag, o, 0);
                return_spies(p, o);
                return_spies(o, p);
            }
        }
    }
}

// A spy count's strength: it grows ever more slowly.
I Espionage::spy_power(I n) {
    if (n <= 5) {
        return n + n;
    }
    if (n <= 10) {
        return n + 5;
    }
    return (n - 10) / 2 + 15;
}

// The bonus of the technologies and the level (0..5) of a leader by experience.
I Espionage::tech_bonus(int p) const {
    I sum = 0;
    for (int i = 0; i < kEspTechBonuses; ++i) {
        if (u8(p, kTech + r_.bonus_tech[static_cast<std::size_t>(i)]) == 3) {
            sum += r_.bonus_value[static_cast<std::size_t>(i)];
        }
    }
    return sum;
}

I Espionage::leader_level(int lid) const {
    const auto& l = s_.leaders;
    const I e = s16(l.u8(lid, kLExp) | (l.u8(lid, kLExp + 1) << 8));
    const bool famous =
        lid != eco_.no_famous_leader && u8(static_cast<int>(s8(l.u8(lid, kLEmployer))), kPickFamous) != 0;
    return econ::leader_level(eco_, static_cast<int>(e), famous);
}

// Attack and defence value of an empire: technology, picks, the best leader of each kind, the government.
bool Espionage::skills_of(int p, I& attack, I& defence) {
    const I base = tech_bonus(p) + s8(u8(p, kPickSpy)) + 10 * s8(u8(p, kPickSpy10));
    I best_att = 0;
    I best_def = 0;
    const auto& l = s_.leaders;
    for (int lid = kLeaderCount - 1; lid >= 0; --lid) {
        if (s8(l.u8(lid, kLEmployer)) != p || l.u8(lid, kLStatus) >= 3 || (s_.blackout && s_.blackout(lid))) {
            continue;
        }
        I a = 0;
        if ((l.u8(lid, kLSkillAtt) & 0x80) != 0) {
            a = 3 * (leader_level(lid) + 1);
        } else if ((l.u8(lid, kLSkillAtt) & 0x40) != 0) {
            a = 2 * leader_level(lid) + 2;
        }
        best_att = std::max(best_att, a);
        I df = 0;
        const I def_level = leader_level(lid) + (r_.fix_mind_reader_level ? 1 : 0);  // the original counts from 0
        if ((l.u8(lid, kLSkillDef) & 0x02) != 0) {
            df = 3 * def_level;
        } else if ((l.u8(lid, kLSkillDef) & 0x01) != 0) {
            df = 2 * def_level;
        }
        best_def = std::max(best_def, df);
    }
    const I gov = u8(p, kGovernment);
    if (gov > 7) {
        return false;  // the original reads past its 8-entry table
    }
    attack = s16(base + best_att);
    defence = s16(base + best_def + r_.gov_defence[static_cast<std::size_t>(gov)]);
    OPENMOO2_LOG_TRACE("sim", "espionage: empire {}: attack {}, defence {}", p, attack, defence);
    return true;
}

// A weighted draw and a shuffle, both with the game's generator.
I Espionage::weighted_pick(const std::vector<I>& weights) {
    I total = 0;
    for (const I w : weights) {
        total += w;
    }
    total &= 0xFFFFFFFFLL;
    if (total == 0) {
        return -1;
    }
    I r = rnd(total);
    std::size_t i = 0;
    while (r > weights[i]) {
        r -= weights[i];
        if (++i >= weights.size()) {
            return static_cast<I>(weights.size()) - 1;  // the model would read past the list
        }
    }
    return static_cast<I>(i);
}

void Espionage::shuffle(std::vector<I>& items) {
    const auto count = static_cast<I>(items.size());
    for (I i = 0; i < count; ++i) {
        const I j = rnd(count - i) + i - 1;
        std::swap(items[static_cast<std::size_t>(i)], items[static_cast<std::size_t>(j)]);
    }
}

// The empire a spy action is blamed on: a third one in contact with both, by a's treaty with it.
std::pair<bool, int> Espionage::pick_framed(int a, int v, I tech, int framed) {
    std::array<I, 7> count{};
    std::array<I, 7> pick{};
    pick.fill(-1);
    I found = 0;
    for (int c = n() - 1; c >= 0; --c) {
        if (c == a || c == v) {
            continue;
        }
        if (u8(c, kContact, a) == 0 || u8(c, kContact, v) == 0) {
            continue;
        }
        if (tech != -1 && u8(c, kTech + static_cast<int>(tech)) == 3) {
            continue;
        }
        const I k = u8(a, kTreaty, c);
        if (k > 6) {
            continue;  // the original writes beyond its 7-byte counters
        }
        ++count[static_cast<std::size_t>(k)];
        ++found;
        if (rnd(count[static_cast<std::size_t>(k)]) == 1) {
            pick[static_cast<std::size_t>(k)] = c;
        }
    }
    for (const int k : {6, 5, 4, 0, 1, 3, 2}) {
        if (pick[static_cast<std::size_t>(k)] != -1) {
            return {found > 0, static_cast<int>(pick[static_cast<std::size_t>(k)])};
        }
    }
    return {found > 0, framed};
}

// A spy steals one technology, drawn by research cost; with `flag` another empire may be blamed.
void Espionage::steal_tech(int a, int v, int flag) {
    I acc = 0;
    I got = -1;
    for (int t = 0; t < kApps; ++t) {
        if (u8(v, kTech + t) != 3 || !tech_.may_get(a, t)) {
            continue;
        }
        const I f = res_.app_field[static_cast<std::size_t>(t)];
        if (f == 0 || u8(a, kTargetField) == f) {
            continue;
        }
        const I c = s32(cost_at(f));
        if (c <= 0) {
            continue;
        }
        acc += c;
        if (rnd(acc) <= c) {
            got = t;
        }
    }
    if (got < 0) {
        return;
    }
    effect(EspEffectKind::gain_tech, {a, got});
    if (s_.gain_tech) {
        s_.gain_tech(a, static_cast<int>(got));
    }
    int framed = a;
    if (flag != 0) {
        framed = pick_framed(a, v, got, framed).second;
    }
    const I r15 = rnd(15);
    const I r5 = rnd(5);
    const I kind = (framed != a ? 1 : 0) + 1;
    dip_.relation_event(-r15 - r5, framed, v, kind, 0, got);
    OPENMOO2_LOG_DEBUG("sim", "espionage: empire {} steals technology {} from {} (blamed: {})", a, got, v, framed);
    const I shown = framed == a ? 0xFF : framed;
    effect(EspEffectKind::news, {1, a & 0xFF, a >> 8, 0, shown & 0xFF, v & 0xFF, got & 0xFF, got >> 8});
    effect(EspEffectKind::news, {2, v & 0xFF, v >> 8, 0, framed & 0xFF, framed >> 8, got & 0xFF, got >> 8});
}

// Sabotage destroys one building, drawn by building cost.
void Espionage::sabotage(int a, int v, int framed) {
    I acc = 0;
    int pc = -1;
    int pb = -1;
    const auto& col = s_.colonies;
    for (int ci = 0; ci < s_.colony_count; ++ci) {
        if (s8(col.u8(ci, kCOwner)) != v) {
            continue;
        }
        for (int b = 0; b < kBuildings; ++b) {
            if (b == 9 || col.u8(ci, kCBuildings + b) == 0) {
                continue;
            }
            const I wt = static_cast<std::uint32_t>(eco_.building_cost[static_cast<std::size_t>(b)]);
            acc += wt;
            if (rnd(acc) <= wt) {
                pc = ci;
                pb = b;
            }
        }
    }
    if (pc < 0) {
        return;
    }
    effect(EspEffectKind::destroy_building, {pc, pb});
    if (s_.destroy_building) {
        s_.destroy_building(pc, pb);
    }
    OPENMOO2_LOG_DEBUG("sim", "espionage: empire {} sabotages empire {}: building {} of colony {} (blamed: {})", a, v,
                       pb, pc, framed);
    const I planet = s16(col.u8(pc, kCPlanet) | (col.u8(pc, kCPlanet + 1) << 8));
    const I r15 = rnd(15);
    const I r5 = rnd(5);
    const I kind = (framed != a ? 1 : 0) + 3;
    dip_.relation_event(-r15 - r5, framed, v, kind, planet, pb);
    const I shown = framed == a ? 0xFF : framed;
    const I pl = col.u8(pc, kCPlanet);
    effect(EspEffectKind::news, {1, a & 0xFF, a >> 8, 1, shown & 0xFF, v & 0xFF, pl, pb});
    effect(EspEffectKind::news, {2, v & 0xFF, v >> 8, 1, framed & 0xFF, (framed >> 8) & 0xFF, pl, pb});
}

// The contest at one empire `me`: each foreign spy ring against its home spies, for the deed and then for being caught.
void Espionage::counter_intel(int me) {
    const I home = spies(me, me);
    const I defence_power = spy_power(home);
    I hits = 0;
    for (int o = n() - 1; o >= 0; --o) {
        if (o == me) {
            continue;
        }
        const I k = spies(o, me);
        const I power = spy_power(k);
        if (k == 0) {
            continue;
        }
        const I r1 = rnd(100);
        const I r2 = rnd(100);
        I x = r1 + s_.skills[static_cast<std::size_t>(2 * o)] + power -
              (r2 + s_.skills[static_cast<std::size_t>(2 * me + 1)] + defence_power);
        if (u8(o, kCtl) != 100 && u8(me, kCtl) == 100) {
            x += difficulty() - 2;
        }
        const I m = mode(o, me);
        OPENMOO2_LOG_TRACE("sim", "espionage: contest {} against {}: {} spies, mode {}, margin {}", o, me, k,
                           mode(o, me), x);
        if (m == 0) {
            if ((x >= 60 || r1 == 100) && (x >= 80 || r1 == 100)) {
                steal_tech(o, me, (x >= 90 || r1 == 100) ? 1 : 0);
            }
        } else if (m == 1) {
            if (x >= 70 || r1 == 100) {
                int framed = o;
                if (x >= 90 || r1 == 100) {
                    framed = pick_framed(o, me, -1, framed).second;
                }
                sabotage(o, me, framed);
            }
        }
        const I r3 = rnd(100);
        const I r4 = rnd(100);
        I y = r3 + s_.skills[static_cast<std::size_t>(2 * o)] + power -
              (r4 + s_.skills[static_cast<std::size_t>(2 * me + 1)] + defence_power + 20);
        if (mode(o, me) == kModeHide) {
            y += 20;
        }
        if (y >= 80 || r3 == 100) {
            ++hits;
        }
        if (y <= -80 || r4 == 100) {
            set_spies(o, me, k - 1);
            OPENMOO2_LOG_DEBUG("sim", "espionage: empire {} loses a spy to {} (now {})", o, me, spies(o, me));
            std::vector<I> msg{0x0A, 0, me & 0xFF, me >> 8};
            msg.resize(18, 0);
            effect(EspEffectKind::message, [&] {
                std::vector<I> v{o};
                v.insert(v.end(), msg.begin(), msg.end());
                return v;
            }());
        }
    }
    if (hits > 0) {
        const I left = std::max<I>(home - hits, 0);
        set_spies(me, me, left);
        const I lost = home - left;
        OPENMOO2_LOG_TRACE("sim", "espionage: empire {} loses {} home spies", me, lost);
        if (lost > 0) {
            std::vector<I> v{me, 0x0B, 0, lost & 0xFF, lost >> 8};
            v.resize(19, 0);
            effect(EspEffectKind::message, v);
        }
    }
}

// A spy-hunting leader catches one spy: a foreign one at the employer's, else one that defends a target.
void Espionage::leader_spy_event(int lid) {
    const int e = static_cast<int>(s8(s_.leaders.u8(lid, kLEmployer)));
    int x = -1;
    int y = -1;
    I acc1 = 0;
    I acc2 = 0;
    for (int s = n() - 1; s >= 0; --s) {
        if (s == e || u8(s, kElim) != 0) {
            continue;
        }
        I k = spies(s, e);
        if (k > 0) {
            acc1 += k;
            if (rnd(acc1) <= k) {
                x = s;
                y = e;
            }
        }
        if (acc1 != 0) {
            continue;
        }
        if (spies(e, s) <= 0) {
            continue;
        }
        k = spies(s, s);
        if (k <= 0) {
            continue;
        }
        acc2 += k;
        if (rnd(acc2) <= k) {
            x = s;
            y = s;
        }
    }
    if (x == -1) {
        return;
    }
    effect(EspEffectKind::message_leader, {e, 0x0F, x & 0xFF, y & 0xFF, lid & 0xFF, e & 0xFF});
    effect(EspEffectKind::message_leader, {x, 0x0F, x & 0xFF, y & 0xFF, lid & 0xFF, e & 0xFF});
    set_spies(x, y, spies(x, y) - 1);
    OPENMOO2_LOG_DEBUG("sim", "espionage: leader {} of empire {} catches a spy of {} against {}", lid, e, x, y);
}

// Each serving leader with the skill may act, by level.
void Espionage::leader_pass() {
    for (int lid = kLeaderCount - 1; lid >= 0; --lid) {
        const I e = s8(s_.leaders.u8(lid, kLEmployer));
        if (e == -1) {
            continue;
        }
        const I st = s_.leaders.u8(lid, kLStatus);
        if (st != 0 && st != 1) {
            continue;
        }
        I chance = 0;
        if ((s_.leaders.u8(lid, kLSkillChance) & 0x02) != 0) {
            chance = 3 * (leader_level(lid) + 1);
        } else if (r_.fix_spy_hunter && (s_.leaders.u8(lid, kLSkillChance) & 0x01) != 0) {
            chance = 2 * (leader_level(lid) + 1);  // the original asks for the better skill twice
        }
        if (chance == 0) {
            continue;
        }
        if (rnd(100) <= chance) {
            leader_spy_event(lid);
        }
    }
}

// The spy plan of a computer empire: whether to spy at all, how many stay home, and where the rest go.
void Espionage::ai_spies(int p) {
    if (u8(p, kElim) != 0 || difficulty() == 0) {
        return;
    }
    I total = 0;
    I max_h = 0;
    I max_a = 0;
    for (int c = n() - 1; c >= 0; --c) {
        const I q = spies(c, p);
        total += spies(p, c);
        set_spies(p, c, 0);
        if (q > 0 && c != p) {
            if (u8(c, kCtl) == 100) {
                max_h = std::max(max_h, q);
            } else {
                max_a = std::max(max_a, q);
            }
        }
    }
    const I ctl = u8(p, kCtl);
    const I pick = s8(u8(p, kPickSpy));
    // Without any spy yet, a draw by difficulty and the spy pick may start.
    if (total == 0 && s_.star_stat[static_cast<std::size_t>(p)] > 0 && s_.dip.core.options.stardate_x10 > 0x88D6) {
        const I diff = difficulty();
        bool start = false;
        if (diff == 4) {
            if (ctl != 0) {
                (void)rnd(8);
            }
            if (pick > 0) {
                (void)rnd(5);
            }
            start = true;
        } else if (diff == 3) {
            if (ctl == 0 && rnd(7) == 1) {
                start = true;
            } else if (rnd(0x19) == 1) {
                start = true;
            } else if (pick > 0 && rnd(6) == 1) {
                start = true;
            }
        } else if (diff == 2) {
            if (ctl == 0 && rnd(0xD) == 1) {
                start = true;
            } else if (pick > 0 && rnd(0xD) == 1) {
                start = true;
            }
        }
        if (start) {
            total = 1;
        }
    }
    if (total <= 0) {
        return;
    }
    // Home spies answer the foreign ones, if its attack value allows it.
    I home = 0;
    if (s_.skills[static_cast<std::size_t>(2 * p)] >= 0) {
        const I cap = difficulty() > 2 ? max_h : std::max(max_h, max_a);
        home = total >= cap ? cap : total;
    } else {
        home = total;
    }
    home = std::min<I>(home, kMaxSpies);
    set_spies(p, p, home);
    if (home >= total) {
        return;
    }
    // The others are weighted by what there is to steal, against the target's defence and spies.
    I rest = total - home;
    // The original cuts every step to 32 bits: a defence above 100 makes a negative weight, and the cut a huge one.
    const bool whole = r_.fix_spy_targets;
    const auto cut = [whole](I v) { return whole ? v : u32(v); };
    std::vector<I> weights(static_cast<std::size_t>(n()), 0);
    for (int c = n() - 1; c >= 0; --c) {
        if (c == p || u8(p, kContact, c) == 0 || u8(p, kNoContactCd, c) != 0) {
            continue;
        }
        const I q = spies(c, c);
        I tot = 0;
        for (int t = 0; t < kApps; ++t) {
            if (u8(c, kTech + t) == 3 && tech_.may_get(p, t)) {
                const I f = res_.app_field[static_cast<std::size_t>(t)];
                if (f != 0) {
                    tot = u32(tot + (cost_at(f) & 0xFFFFFFFFLL));
                }
            }
        }
        if (tot == 0) {
            continue;
        }
        if (q > 0) {
            I others = 0;
            for (int j = n() - 1; j >= 0; --j) {
                if (j != c) {
                    others += spies(j, c);
                }
            }
            if (s16(others) > 0) {
                tot = cut(cut((s16(others) + rest) * tot) / rest);
            }
            const I known = s_.skills[static_cast<std::size_t>(2 * c + 1)];
            const I dv = whole ? std::min<I>(known, 100) : known;
            tot = cut(cut((100 - dv) * tot) / 100);
            if (dv >= 0x19) {
                tot = cut(cut((0x7D - dv) * tot) / 100);
            }
            tot = tot / q;
        }
        if (rest > q) {
            tot = cut(tot * (rest - q));
        }
        tot = cut(tot + 1);
        weights[static_cast<std::size_t>(c)] = tot;
    }
    // The draw takes 32 bits. Larger whole numbers are halved together, so each keeps its share.
    constexpr I kMostToDraw = 0xFFFFFFFFLL;
    while (whole && std::accumulate(weights.begin(), weights.end(), I{0}) > kMostToDraw) {
        for (I& w : weights) {
            w = (w + 1) / 2;
        }
    }
    while (rest > 0) {
        const I t = weighted_pick(weights);
        if (t == -1) {
            if (home + rest < kMaxSpies) {
                set_spies(p, p, home + rest);
            } else {
                set_spies(p, p, kMaxSpies);
            }
            rest = 0;
            break;
        }
        if (rest <= kMaxSpies) {
            set_spies(p, static_cast<int>(t), rest);
            rest = 0;
        } else {
            set_spies(p, static_cast<int>(t), kMaxSpies);
            rest -= kMaxSpies;
            if (r_.fix_spy_groups) {
                weights[static_cast<std::size_t>(t)] =
                    0;  // full: another group would take the place of this one (#1738)
            }
        }
        if (u8(p, kPers) == 3 && rnd(8) == 1) {
            set_mode(p, static_cast<int>(t), 1);
        } else {
            set_mode(p, static_cast<int>(t), 0);
        }
    }
    OPENMOO2_LOG_TRACE("sim", "espionage: spy plan of empire {}: {} spies, {} at home", p, total, home);
}

// The espionage step of a turn: leaders, the values, every computer empire's plan, then the contests.
bool Espionage::turn() {
    leader_pass();
    std::vector<I> order;
    OPENMOO2_LOG_TRACE("sim", "espionage: turn step for {} empires", n());
    for (int c = n(); c > 0; --c) {
        const int p = c - 1;
        if (u8(p, kElim) != 0) {
            continue;
        }
        order.push_back(p);
        I a = 0;
        I de = 0;
        if (!skills_of(p, a, de)) {
            return false;
        }
        s_.skills[static_cast<std::size_t>(2 * p)] = a;
        s_.skills[static_cast<std::size_t>(2 * p + 1)] = de;
    }
    shuffle(order);
    for (auto i = static_cast<std::ptrdiff_t>(order.size()) - 1; i >= 0; --i) {
        const int p = static_cast<int>(order[static_cast<std::size_t>(i)]);
        if (u8(p, kCtl) != 100) {
            ai_spies(p);
        }
    }
    shuffle(order);
    for (auto i = static_cast<std::ptrdiff_t>(order.size()) - 1; i >= 0; --i) {
        counter_intel(static_cast<int>(order[static_cast<std::size_t>(i)]));
    }
    return true;
}

}  // namespace openmoo2::sim
