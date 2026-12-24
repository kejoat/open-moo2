// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Internal: the values behind the ship table by their offset in a 1.31 file, also those with an entry or a bit per
// empire and the two lists shared by the empires. The original has room for 8 empires, 100 messages and 50 spy
// reports. In a game for 13 empires what goes beyond that lies in SaveFile::wide_tail, in the order below; the lists
// are longer in proportion (docs/design/more-empires.md, section 3). Reads outside the save give 0, writes are dropped.
#include <cstddef>
#include <cstdint>

#include "openmoo2/save/message_queue.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::save::detail {

inline constexpr std::size_t kMoreEmpires = kWidePlayerSlots - kTailEmpires;
inline constexpr std::size_t kMoreMessages = kWideMessageSlots - kMessageSlots;
inline constexpr std::size_t kMoreSpyReports = sim::kWideSpyReportSlots - sim::kSpyReportSlots;

// The masks (one byte each), the arrays (one byte per empire), then the lists' records.
inline constexpr std::size_t kWideMasks[] = {kReportsDoneOffset, kMessagesShownOffset, kNewsShownOffset};
inline constexpr std::size_t kWideArrays[] = {kInterestingOffset, kMessageFirstOffset, kMessageCapacityOffset,
                                              kMessageCountOffset};
inline constexpr std::size_t kWideArraysAt = std::size(kWideMasks);
inline constexpr std::size_t kWideMessagesAt = kWideArraysAt + std::size(kWideArrays) * kMoreEmpires;
inline constexpr std::size_t kWideSpyReportsAt = kWideMessagesAt + kMoreMessages * sim::kMessageRecordBytes;
inline constexpr std::size_t kWideTailSize = kWideSpyReportsAt + kMoreSpyReports * sim::kSpyReportBytes;
inline constexpr std::size_t kNoPlace = ~std::size_t{0};

[[nodiscard]] inline std::uint8_t byte_at(const Bytes& bytes, std::size_t i) noexcept {
    return i < bytes.size() ? bytes[i] : std::uint8_t{0};
}
inline void put_at(Bytes& bytes, std::size_t i, std::uint8_t value) noexcept {
    if (i < bytes.size()) {
        bytes[i] = value;
    }
}

// The place in wide_tail of a mask's byte for the empires 8 to 12, and of entry `e` (8 or more) of an array.
[[nodiscard]] constexpr std::size_t wide_mask_place(std::size_t offset) noexcept {
    for (std::size_t k = 0; k < std::size(kWideMasks); ++k) {
        if (kWideMasks[k] == offset) {
            return k;
        }
    }
    return kNoPlace;
}
[[nodiscard]] constexpr std::size_t wide_entry_place(std::size_t offset, std::size_t e) noexcept {
    for (std::size_t k = 0; k < std::size(kWideArrays); ++k) {
        if (kWideArrays[k] == offset && e >= kTailEmpires && e < kWidePlayerSlots) {
            return kWideArraysAt + k * kMoreEmpires + e - kTailEmpires;
        }
    }
    return kNoPlace;
}

// Empires with a place in the marks and arrays of this save.
[[nodiscard]] inline std::size_t tail_empires(const SaveFile& save) noexcept {
    return save.wide_tail.empty() ? kTailEmpires : kWidePlayerSlots;
}

// Entry `e` of the array at `offset`, one byte per empire.
[[nodiscard]] inline std::uint8_t tail_entry(const SaveFile& save, std::size_t offset, std::size_t e) noexcept {
    return e < kTailEmpires ? byte_at(save.tail, offset - kTailOffset + e)
                            : byte_at(save.wide_tail, wide_entry_place(offset, e));
}
inline void put_tail_entry(SaveFile& save, std::size_t offset, std::size_t e, std::uint8_t value) noexcept {
    if (e < kTailEmpires) {
        put_at(save.tail, offset - kTailOffset + e, value);
    } else {
        put_at(save.wide_tail, wide_entry_place(offset, e), value);
    }
}

// The mask at `offset`, one bit per empire.
[[nodiscard]] inline std::uint16_t tail_mask(const SaveFile& save, std::size_t offset) noexcept {
    return static_cast<std::uint16_t>(byte_at(save.tail, offset - kTailOffset) |
                                      (byte_at(save.wide_tail, wide_mask_place(offset)) << 8));
}
inline void put_tail_mask(SaveFile& save, std::size_t offset, unsigned bits) noexcept {
    put_at(save.tail, offset - kTailOffset, static_cast<std::uint8_t>(bits & 0xFFU));
    put_at(save.wide_tail, wide_mask_place(offset), static_cast<std::uint8_t>((bits >> 8U) & 0xFFU));
}

// The marks "no colonise question left", one bit per star: nine bytes in the original's file. A galaxy with more than
// 72 stars (only in Remake saves) has the marks of the others in the reserved block at the end, which nobody reads
// (#1007).
[[nodiscard]] inline std::size_t colonise_done_bytes(const SaveFile& save) noexcept {
    return save.stars.size() <= kStarSlots ? kColoniseDoneBytes : decltype(sim::TurnState::colonise_done){}.size();
}
[[nodiscard]] constexpr std::size_t colonise_done_place(std::size_t k) noexcept {
    return k < kColoniseDoneBytes ? kColoniseDoneOffset + k : kReservedOffset + k - kColoniseDoneBytes;
}

// Byte `b` of record `i` of a list: the first `kept` records are the original's, at `offset`; the others lie at
// `more_at` of wide_tail.
struct TailList {
    std::size_t offset = 0, kept = 0, record = 0, more_at = 0;
};
inline constexpr TailList kMessageList{kMessageQueueOffset, kMessageSlots, sim::kMessageRecordBytes, kWideMessagesAt};
inline constexpr TailList kSpyReportList{kSpyReportsOffset, sim::kSpyReportSlots, sim::kSpyReportBytes,
                                         kWideSpyReportsAt};

[[nodiscard]] inline std::uint8_t list_byte(const SaveFile& save, const TailList& l, std::size_t i,
                                            std::size_t b) noexcept {
    return i < l.kept ? byte_at(save.tail, l.offset - kTailOffset + i * l.record + b)
                      : byte_at(save.wide_tail, l.more_at + (i - l.kept) * l.record + b);
}
inline void put_list_byte(SaveFile& save, const TailList& l, std::size_t i, std::size_t b,
                          std::uint8_t value) noexcept {
    if (i < l.kept) {
        put_at(save.tail, l.offset - kTailOffset + i * l.record + b, value);
    } else {
        put_at(save.wide_tail, l.more_at + (i - l.kept) * l.record + b, value);
    }
}

}  // namespace openmoo2::save::detail
