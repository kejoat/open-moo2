// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A record of the turn summary (docs/re/turn-reports.md section 4, issue #225): what the turn tells an empire. Numbers
// only, the texts come from the player's data when the record is shown.
#include <array>
#include <cstddef>
#include <cstdint>

namespace openmoo2::sim {

inline constexpr std::size_t kMessageRecordBytes = 18;
using MessageRecord = std::array<std::uint8_t, kMessageRecordBytes>;
inline constexpr int kMessageFields = 8;  // bytes 2..9 carry values, the rest of the record is always 0

// The kinds the original creates; 1, 2, 5, 12 and 13 have a text in the player's data, but no routine of 1.31 sends
// them.
enum class MessageKind : std::uint8_t {
    colony = 0,  // see ColonyNote
    treasury = 4,
    ship_scrapped = 6,
    colony_lost = 7,
    flux = 8,
    warp_beast = 9,
    spy_lost = 10,
    defending_spies_lost = 11,
    retreat_losses = 14,
    spy_caught = 15,
    anomaly = 16,
    treaty = 17,
    monster_born = 18,
    monster_left = 19,
    artifacts = 20,
    joke = 21,  // one fixed stardate, when the computer's date is 1 April
    leader_dismissed = 22,
    election_war = 23,  // Remake only (#2326): byte 2 = the empire at war with the reader, who refused to be elected
};

enum class ColonyNote : std::uint8_t {  // byte 3 of a record of kind `colony`; byte 2 is the planet (see
                                        // colony_message)
    scrapped = 0,
    produced = 1,
    annihilated = 2,
    assimilated = 3,
    starvation = 4,
    settlers = 5,
    plague = 6,
    boom = 7,
    comet = 8,
    rising = 9,
    no_room = 10,
    pop_replaced = 11,
};

// Why settlers who reached their goal are gone although no blockade stopped them (byte 7 of ColonyNote::settlers).
enum class SettlersLost : std::uint8_t { no, star_closed, colony_gone };

// A message record of the turn summary: kind, priority and field bytes.
struct Message {
    int kind = 0;                         // byte 0
    int priority = 0;                     // byte 1
    std::array<int, kMessageFields> f{};  // bytes 2..9, unsigned
    friend bool operator==(const Message&, const Message&) = default;

    // Reads of the fields by their byte number in the record.
    [[nodiscard]] constexpr int u8(int byte) const { return f[static_cast<std::size_t>(byte - 2)]; }
    [[nodiscard]] constexpr int i8(int byte) const { return static_cast<std::int8_t>(u8(byte)); }
    [[nodiscard]] constexpr int i16(int byte) const {
        return static_cast<std::int16_t>(u8(byte) | (u8(byte + 1) << 8));
    }
    // Writes of a byte and a word, chainable.
    constexpr Message& b(int byte, int value) {
        f[static_cast<std::size_t>(byte - 2)] = value & 0xFF;
        return *this;
    }
    constexpr Message& w(int byte, int value) { return b(byte, value).b(byte + 1, value >> 8); }
};

// An empty message of a kind, and a colony message of a note about a planet.
[[nodiscard]] constexpr Message make_message(MessageKind kind) {
    Message m;
    m.kind = static_cast<int>(kind);
    return m;
}
// Byte 2 is the planet. Bit 0 of byte 8 is the original's mark of a finished refit (#933); the bits above it hold the
// planet's part above a byte, which `push_message` keeps only in a game with more planet slots than the original
// (#475).
inline constexpr int kColonyExtra = 8;
inline constexpr int kRefitMark = 1;
[[nodiscard]] constexpr Message colony_message(ColonyNote note, int planet) {
    return make_message(MessageKind::colony)
        .b(2, planet)
        .b(3, static_cast<int>(note))
        .b(kColonyExtra, (planet >> 8) << 1);
}
// The planet of a colony message from its bytes 2 and 8, and the same message with the mark of a refit.
[[nodiscard]] constexpr int colony_message_planet(int low, int extra) {
    return low | ((extra >> 1) << 8);
}
[[nodiscard]] constexpr Message refit_message(Message m) {
    return m.b(kColonyExtra, m.u8(kColonyExtra) | kRefitMark);
}

}  // namespace openmoo2::sim
