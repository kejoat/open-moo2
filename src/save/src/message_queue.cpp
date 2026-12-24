// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The original's queue of turn messages behind the ship table: 100 records shared by the empires.
#include "openmoo2/save/message_queue.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <numeric>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/turn_reports.hpp"

namespace openmoo2::save {
namespace {

constexpr std::size_t kPlayerEliminated = 0x24;  // player byte: not 0 = out of the game

// One byte behind the ship table by file offset; reads past the end give 0 and writes are dropped.
std::uint8_t tail_byte(const SaveFile& save, std::size_t offset) {
    const std::size_t i = offset - kTailOffset;
    return i < save.tail.size() ? save.tail[i] : std::uint8_t{0};
}

void set_tail_byte(SaveFile& save, std::size_t offset, std::uint8_t value) {
    const std::size_t i = offset - kTailOffset;
    if (i < save.tail.size()) {
        save.tail[i] = value;
    }
}

// An empire's share of the queue: first record, how many it may hold, how many it holds.
struct Slots {
    int first = 0, capacity = 0, count = 0;
};

// A list that would leave the 100 records is cut to them: the numbers come from a file.
Slots slots_of(const SaveFile& save, int empire) {
    if (empire < 0 || empire >= static_cast<int>(kTailEmpires)) {
        return {};
    }
    const auto e = static_cast<std::size_t>(empire);
    Slots s;
    s.first = std::min<int>(tail_byte(save, kMessageFirstOffset + e), kMessageSlots);
    s.capacity = std::min<int>(tail_byte(save, kMessageCapacityOffset + e), kMessageSlots - s.first);
    s.count = std::min<int>(tail_byte(save, kMessageCountOffset + e), s.capacity);
    return s;
}

std::size_t record_offset(int slot) {
    return kMessageQueueOffset + static_cast<std::size_t>(slot) * static_cast<std::size_t>(sim::kMessageRecordBytes);
}

}  // namespace

std::vector<sim::MessageRecord> queued_messages(const SaveFile& save, int empire) {
    const Slots s = slots_of(save, empire);
    std::vector<sim::MessageRecord> out;
    for (int i = 0; i < s.count; ++i) {
        const std::size_t at = record_offset(s.first + i);
        sim::MessageRecord bytes{};
        for (std::size_t b = 0; b < bytes.size(); ++b) {
            bytes[b] = tail_byte(save, at + b);
        }
        out.push_back(bytes);
    }
    OPENMOO2_LOG_TRACE("save", "message queue of empire {}: {} of {} records from {}", empire, s.count, s.capacity,
                       s.first);
    return out;
}

void share_message_queue(SaveFile& save, const SaveFile& before) {
    const std::size_t empires = std::min<std::size_t>({before.player_count, before.players.size(), kTailEmpires});
    const auto lives = [&before](std::size_t e) { return before.players[e].raw[kPlayerEliminated] == 0; };
    int living = 0;
    for (std::size_t e = 0; e < empires; ++e) {
        living += lives(e) ? 1 : 0;
    }
    int k = 0;
    for (std::size_t e = 0; e < empires; ++e) {
        const int first = lives(e) ? kMessageSlots * k / living : 0;
        const int end = lives(e) ? kMessageSlots * (k + 1) / living : 0;
        set_tail_byte(save, kMessageFirstOffset + e, static_cast<std::uint8_t>(first));
        set_tail_byte(save, kMessageCapacityOffset + e, static_cast<std::uint8_t>(end - first));
        k += lives(e) ? 1 : 0;
    }
    OPENMOO2_LOG_TRACE("save", "message queue shared by {} of {} empires", living, empires);
}

void write_queued_messages(SaveFile& save, std::span<const std::pair<int, sim::Message>> messages) {
    std::array<std::vector<sim::Message>, kTailEmpires> lists;
    // Fill each empire's share; when full, a message of higher priority replaces the lowest.
    for (const auto& [empire, m] : messages) {
        const auto capacity = static_cast<std::size_t>(slots_of(save, empire).capacity);
        if (capacity == 0) {
            continue;
        }
        auto& list = lists[static_cast<std::size_t>(empire)];
        if (list.size() < capacity) {
            list.push_back(m);
            continue;
        }
        // The search runs from the last record to the second and starts with the first as the candidate.
        std::size_t lowest = 0;
        for (std::size_t i = list.size(); i-- > 1;) {
            if (list[i].priority < list[lowest].priority) {
                lowest = i;
            }
        }
        if (list[lowest].priority < m.priority) {
            list[lowest] = m;
        }
    }
    for (std::size_t e = 0; e < kTailEmpires; ++e) {
        const auto& list = lists[e];
        const Slots s = slots_of(save, static_cast<int>(e));
        for (std::size_t i = 0; i < list.size(); ++i) {
            const auto bytes = sim::message_bytes(list[i]);
            for (std::size_t b = 0; b < bytes.size(); ++b) {
                set_tail_byte(save, record_offset(s.first + static_cast<int>(i)) + b, bytes[b]);
            }
        }
        set_tail_byte(save, kMessageCountOffset + e, static_cast<std::uint8_t>(list.size()));
    }
    set_tail_byte(save, kMessagesShownOffset, 0);
    OPENMOO2_LOG_DEBUG("save", "message queue written: {} of {} messages kept",
                       std::accumulate(lists.begin(), lists.end(), std::size_t{0},
                                       [](std::size_t sum, const auto& list) { return sum + list.size(); }),
                       messages.size());
}

bool messages_shown(const SaveFile& save, int empire) {
    return empire >= 0 && empire < static_cast<int>(kTailEmpires) &&
           ((tail_byte(save, kMessagesShownOffset) >> empire) & 1) != 0;
}

void set_messages_shown(SaveFile& save, int empire) {
    OPENMOO2_LOG_TRACE("save", "messages of empire {} marked as shown", empire);
    if (empire >= 0 && empire < static_cast<int>(kTailEmpires)) {
        set_tail_byte(save, kMessagesShownOffset,
                      static_cast<std::uint8_t>(tail_byte(save, kMessagesShownOffset) | (1U << empire)));
    }
}

}  // namespace openmoo2::save
