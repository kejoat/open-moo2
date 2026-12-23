// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Ground fights (docs/re/combat.md section 7c). Follows original/tools/ground.py.
#include "openmoo2/sim/ground.hpp"

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim::ground {
namespace {

// A value cut to a signed byte or word, and the block's byte and word access.
[[nodiscard]] int s8v(int v) noexcept {
    return static_cast<std::int8_t>(static_cast<std::uint8_t>(v & 0xFF));
}
[[nodiscard]] int s16v(std::int64_t v) noexcept {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(static_cast<std::uint64_t>(v) & 0xFFFFU));
}
void set_word(Block& b, int off, std::int64_t v) noexcept {
    b[static_cast<std::size_t>(off)] = static_cast<std::uint8_t>(v & 0xFF);
    b[static_cast<std::size_t>(off) + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
}
[[nodiscard]] std::uint8_t by(const Block& b, int off) noexcept {
    return b[static_cast<std::size_t>(off)];
}
void set_byte(Block& b, int off, std::int64_t v) noexcept {
    b[static_cast<std::size_t>(off)] = static_cast<std::uint8_t>(v & 0xFF);
}

// A technology byte of the player record is 3 when the technology is known.
[[nodiscard]] bool known(const RecordTable& players, int player, int tech) {
    const int i = 0x117 + s16v(tech);
    return i >= 0 && i < players.record_size() && players.u8(player, i) == 3;
}

// Highest level k = top .. 1 whose technology (column 0 of `table`) is known, else 0.
template <std::size_t R>
[[nodiscard]] int best_level(const RecordTable& players, int player, const RuleMatrix<R, 3>& table) {
    for (std::size_t k = R - 1; k >= 1; --k) {
        if (known(players, player, table[k][0])) {
            return static_cast<int>(k);
        }
    }
    return 0;
}

// Moves on to the next troop class that still has members.
void settle_class(Block& s) {
    while (word(s, 0xA + 2 * by(s, 0x16)) == 0 && by(s, 0x16) < 4) {
        set_byte(s, 0x16, by(s, 0x16) + 1);
    }
    set_byte(s, 0x17, 0);
}

// One hit on the front troop; it falls after its class's number of hits.
void hit(Block& s) {
    set_byte(s, 0x17, by(s, 0x17) + 1);
    const int cls = by(s, 0x16);
    if (by(s, 0x17) == by(s, 0x12 + cls)) {
        set_byte(s, 0x19, cls);
        set_word(s, 0xA + 2 * cls, word(s, 0xA + 2 * cls) - 1);
        set_byte(s, 0x17, 0);
        if (word(s, 0xA + 2 * by(s, 0x16)) == 0) {
            while (word(s, 0xA + 2 * by(s, 0x16)) == 0 && by(s, 0x16) < 4) {
                set_byte(s, 0x16, by(s, 0x16) + 1);
            }
            set_byte(s, 0x17, 0);
        }
    } else {
        set_byte(s, 0x18, cls);
    }
}

}  // namespace

// Little-endian word of the block.
int word(const Block& b, int off) noexcept {
    return b[static_cast<std::size_t>(off)] | (b[static_cast<std::size_t>(off) + 1] << 8);
}

// The strength bytes of a player's troops from technology and race; other owners have fixed values.
Troop troop_block(const CombatRules& rules, const RecordTable& players, int level, int player, int flag) {
    Troop b{};
    const int p = s16v(player);
    if (layout_of(players).special(p)) {
        b[0] = 10;
        b[1] = 10;
        b[2] = 1;
        b[3] = 10;
        b[4] = 1;
        const auto& n = rules.ground_no_player;
        b[5] = static_cast<std::uint8_t>(n[0]);
        b[6] = static_cast<std::uint8_t>(n[1]);
        b[9] = static_cast<std::uint8_t>(n[2]);
        b[0xA] = static_cast<std::uint8_t>(n[3]);
        b[7] = static_cast<std::uint8_t>(n[4]);
        b[8] = static_cast<std::uint8_t>(n[5]);
        b[0xF] = static_cast<std::uint8_t>(level * 2 - 4);
        return b;
    }
    // Bonuses of single technologies.
    if (players.u8(p, 0x120) == 3) {
        b[0] = 10;
    }
    if (players.u8(p, 0x12F) == 3) {
        b[1] = 10;
        b[2] = 1;
    }
    if (players.u8(p, 0x1A7) == 3) {
        b[3] = 10;
        b[4] = 1;
    }
    // The best armour, rifle and shield.
    const auto at = [](const auto& m, int k, int c) {
        return m[static_cast<std::size_t>(k)][static_cast<std::size_t>(c)];
    };
    const int a = best_level(players, p, rules.ground_armour);
    b[5] = static_cast<std::uint8_t>(at(rules.ground_armour, a, 1));
    b[6] = static_cast<std::uint8_t>(at(rules.ground_armour, a, 2));
    const int r = best_level(players, p, rules.ground_rifle);
    b[9] = static_cast<std::uint8_t>(at(rules.ground_rifle, r, 1));
    b[0xA] = static_cast<std::uint8_t>(at(rules.ground_rifle, r, 2));
    const int s = known(players, p, rules.ground_shield[1][0]) ? 1 : 0;
    b[7] = static_cast<std::uint8_t>(at(rules.ground_shield, s, 1));
    b[8] = static_cast<std::uint8_t>(at(rules.ground_shield, s, 2));
    // Race traits and the difficulty offset.
    b[0xB] = static_cast<std::uint8_t>(players.u8(p, 0x8A7));
    if (players.u8(p, 0x8AA) != 0) {
        b[0xC] = 1;
    } else if (players.u8(p, 0x8A9) != 0) {
        b[0xD] = 0xF6;
    }
    if (players.u8(p, 0x8AC) != 0 && flag != 0) {
        b[0xE] = 10;
    }
    b[0xF] = static_cast<std::uint8_t>(players.u8(p, 0x28) == 0x64 ? 0 : level - 2);
    return b;
}

// Fills a side's strength and hits per troop class (q = the enemy's troops).
void side_setup(Block& s, const Troop& p, const Troop* q) {
    const auto P = [&p](int i) { return static_cast<int>(p[static_cast<std::size_t>(i)]); };
    const int base = (P(6) + P(0) + P(8) + P(0xA)) & 0xFFFF;
    const int t = (s8v(P(0xD)) + s8v(P(0xB)) + P(0xE) + s8v(P(0xF)) + (P(0x10) | (P(0x11) << 8))) & 0xFFFF;
    for (int i = 3; i >= 0; --i) {
        if (i == 3) {
            if (q != nullptr) {
                const auto& Q = *q;
                set_word(s, 2 + 2 * i, Q[6] + Q[0] + Q[8] + Q[0xA]);
            } else {
                set_word(s, 2 + 2 * i, 0);
            }
        } else {
            set_word(s, 2 + 2 * i, base);
        }
        set_word(s, 2 + 2 * i, word(s, 2 + 2 * i) + t);
        set_byte(s, 0x12 + i, P(0xC) + 1);
        if (i == 0) {
            set_word(s, 2, word(s, 2) + 10);
            set_byte(s, 0x12, by(s, 0x12) + 1);
            set_word(s, 2, word(s, 2) + P(1));
            set_byte(s, 0x12, by(s, 0x12) + P(2));
        } else if (i == 1) {
            set_word(s, 4, word(s, 4) + P(3));
            set_byte(s, 0x13, by(s, 0x13) + P(4));
        } else if (i == 2) {
            set_word(s, 6, word(s, 6) - 0xA);
        } else {
            set_word(s, 8, word(s, 8) - 0x14);
        }
    }
    set_byte(s, 0x16, 0);
    set_byte(s, 0x18, 0xFF);
    set_byte(s, 0x19, 0xFF);
    settle_class(s);
}

// Sets up the two sides of a fight.
std::pair<Block, Block> board_setup(const CombatRules& rules, const RecordTable& players, int level, int a_player,
                                    int a_count, int a_bonus, int b_player, int b_count, int b_bonus, int flag) {
    Block A{}, B{};
    const auto init = [](Block& x, int me, int other, int cnt) {
        set_word(x, 0x1A, 0xFFFF);
        set_word(x, 0x20, 0);
        set_word(x, 0, me);
        set_word(x, 0xC, cnt);
        set_word(x, 0x22, other);
    };
    init(A, a_player, b_player, a_count);
    init(B, b_player, a_player, b_count);
    const auto put = [](Block& x, const Troop& t) {
        for (std::size_t i = 0; i < t.size(); ++i) {
            x[0x24 + i] = t[i];
        }
    };
    const auto get = [](const Block& x) {
        Troop t{};
        for (std::size_t i = 0; i < t.size(); ++i) {
            t[i] = x[0x24 + i];
        }
        return t;
    };
    put(A, troop_block(rules, players, level, word(A, 0), flag));
    set_word(A, 0x34, a_bonus);
    put(B, troop_block(rules, players, level, word(A, 0x22), flag));
    set_word(B, 0x34, b_bonus);
    const Troop ta = get(A);
    const Troop tb = get(B);
    side_setup(A, ta, &tb);
    side_setup(B, tb, &ta);
    OPENMOO2_LOG_TRACE("sim",
                       "ground fight set up: player {} ({} troops, bonus {}) against player {} ({} troops, bonus {})",
                       a_player, a_count, a_bonus, b_player, b_count, b_bonus);
    return {A, B};
}

// One round: each side rolls 1..100 plus strength; the lower one (both on a tie) takes a hit.
void fight_round(Rng& rng, Block& a, Block& b) {
    const int sa = s16v(word(a, 2 + 2 * by(a, 0x16)) + static_cast<int>(rng.rnd(100)));
    const int sb = s16v(word(b, 2 + 2 * by(b, 0x16)) + static_cast<int>(rng.rnd(100)));
    set_byte(a, 0x18, 0xFF);
    set_byte(a, 0x19, 0xFF);
    if (sa <= sb) {
        hit(a);
    }
    set_byte(b, 0x18, 0xFF);
    set_byte(b, 0x19, 0xFF);
    if (sa >= sb) {
        hit(b);
    }
}

}  // namespace openmoo2::sim::ground
