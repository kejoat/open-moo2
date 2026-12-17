// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Diplomacy: the human player's actions on the audience scene (docs/re/diplomacy-actions.md, issue #190): the bonds of
// a new trade or research treaty, the AI's reaction to something the human ended, and the payment of an accepted
// counter-offer. The rules of the proposals themselves (answer, treaty changes, penalties) are in diplomacy.cpp and
// diplomacy_talk.cpp; the command layer (commands_diplomacy.cpp) wires them in the original's order.
#include <utility>

#include "diplomacy_math.hpp"
#include "openmoo2/sim/diplomacy.hpp"

namespace openmoo2::sim {

using namespace dipmath;
using I = Diplomacy::I;
using namespace dip;

void Diplomacy::add_treaty_bond(int a, int b) {
    set8(a, kBond, b, u8(a, kBond, b) + bond_unit(a, b));
    set8(b, kBond, a, u8(b, kBond, a) + bond_unit(b, a));
}

void Diplomacy::write_offer_queue(int a, int b) {
    for (const auto& [x, y] : {std::pair{a, b}, std::pair{b, a}}) {
        set8(x, 0x75F, y, s_.offer_treaty);
        set8(x, 0x767, y, s_.offer_tech);
        set16(x, 0x777, y, s_.offer_bc);
        set16(x, 0x7B7, y, s_.offer_star);
    }
}

int Diplomacy::break_reaction(int kind, int human, int ai) {
    // Both draws are made before anything is tested, as the original does.
    const I trend = power_trend(ai, human);
    I value = rnd(200) - trend;
    value -= war_partners(ai, human) * 50;
    const bool tribute = kind == 9 || kind == 10;
    const I roll = rnd(tribute ? 150 : 100);
    const I limit = table(r_.break_peace_pct, u8(ai, kPers));
    const bool angry = roll <= limit && s16(value) > (tribute ? 0x4B : 100);
    const int fourth = u8(ai, kPers) == 4 ? 1 : 0;
    // The original writes the "retaliation" message first and then always overwrites it with the plain one.
    switch (kind) {
        case 1:
        case 2:
            if (angry) {
                declare_war(human, ai);
            }
            set8(human, 0x727, ai, 1);
            set8(ai, 0x727, human, 1);
            return 0x99 + fourth;
        case 7:
        case 8:
            if (angry && (u8(ai, kTreaty, human) == 1 || u8(ai, kTreaty, human) == 2)) {
                break_treaty(human, ai);
            }
            return kind == 7 ? 0x9C : 0x9E;
        default:
            if (angry) {
                declare_war(human, ai);
            }
            return 0xAB + fourth;
    }
}

bool Diplomacy::apply_counter_offer(int human, int ai, const AudienceReply& reply) {
    switch (reply.out_kind) {
        case 1:
            set32(human, kTreasury, 0, i32(human, kTreasury) - reply.out_bc);
            set32(ai, kTreasury, 0, i32(ai, kTreasury) + reply.out_bc);
            return true;
        case 2:
            return false;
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
