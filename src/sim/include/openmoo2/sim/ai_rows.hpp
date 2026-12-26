// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Where an empire has its row or entry in the tables of the computer players (docs/design/more-empires.md, #434): the
// only place that knows how long a row is. With 8 empires every place is the original's. A table kept as bytes
// multiplies the place by the size of its entries. scripts/ci/check_empire_codes.py keeps other strides out of src/sim.
#include <cstddef>
#include <cstdint>

#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {

inline constexpr int kAiTurns = 10;  // the tables by arrival turn know the turns 0..9
// Bytes per empire of the refit list: the number of ships, then six bytes for each ship of the table (0xBBA with 500).
[[nodiscard]] constexpr std::size_t refit_block(int ship_slots) noexcept {
    return 2 + 6 * static_cast<std::size_t>(ship_slots);
}

// The rows of one set of tables; `slots` comes from the game's layout.
struct AiRows {
    int slots = kLayout8.slots;

    // Entry of empire `e` in row `row` of a table [row][empire]; `row` may be a pair of stars (a * stars + b).
    [[nodiscard]] constexpr std::size_t at(std::int64_t row, int e) const noexcept {
        return static_cast<std::size_t>(row * slots + e);
    }
    // Tables [star][empire][turn] and [star][empire][foe][turn].
    [[nodiscard]] constexpr std::size_t turn(int star, int e, int t) const noexcept {
        return static_cast<std::size_t>((std::int64_t{star} * slots + e) * kAiTurns + t);
    }
    [[nodiscard]] constexpr std::size_t foe_turn(int star, int e, int foe, int t) const noexcept {
        return static_cast<std::size_t>(((std::int64_t{star} * slots + e) * slots + foe) * kAiTurns + t);
    }

    // ---- the record per star: the number of planets, then six counters per empire (0x31 bytes with 8 empires) ----
    static constexpr int kCounters = 6;
    [[nodiscard]] constexpr int star_record() const noexcept { return 1 + slots * kCounters; }
    [[nodiscard]] constexpr std::size_t star(int s) const noexcept {
        return static_cast<std::size_t>(std::int64_t{s} * star_record());
    }
    [[nodiscard]] constexpr std::size_t counter(int s, int e, int k) const noexcept {
        return static_cast<std::size_t>(std::int64_t{s} * star_record() + 1 + e * kCounters + k);
    }

    // ---- the record per empire: the original's 0x3A bytes, then what it says about the empires from 8 on ----
    static constexpr int kInfo = 0x3A, kInfoKnown = 0x0E, kInfoStrength = 0x1A;
    [[nodiscard]] constexpr int info_record() const noexcept { return kInfo + (slots - kLayout8.slots) * 5; }
    [[nodiscard]] constexpr std::size_t info(int e, int off) const noexcept {
        return static_cast<std::size_t>(e * info_record() + off);
    }
    // Offsets in the record: whether `other` is known (a byte), the strength against `foe` (32 bits).
    [[nodiscard]] static constexpr int known(int other) noexcept {
        return other < kLayout8.slots ? kInfoKnown + other : kInfo + (other - kLayout8.slots) * 5 + 4;
    }
    [[nodiscard]] static constexpr int strength(int foe) noexcept {
        return foe < kLayout8.slots ? kInfoStrength + 4 * foe : kInfo + (foe - kLayout8.slots) * 5;
    }

    // The bits of all empires in a mask.
    [[nodiscard]] constexpr int all() const noexcept { return (1 << slots) - 1; }
    friend bool operator==(const AiRows&, const AiRows&) = default;
};

}  // namespace openmoo2::sim
