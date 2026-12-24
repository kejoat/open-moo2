// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The original's queue of turn messages behind the ship table: 100 records shared by the empires, 163 in a game for 13.
#include "openmoo2/save/message_queue.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <numeric>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/turn_reports.hpp"
#include "tail_values.hpp"

namespace openmoo2::save {
namespace {

constexpr std::size_t kPlayerEliminated = 0x24;  // player byte: not 0 = out of the game

// Records of the queue: 100, more in a game for 13 empires.
int queue_slots(const SaveFile& save) {
    return save.wide_tail.empty() ? kMessageSlots : kWideMessageSlots;
}

// Whether the number has a place in the queue's marks.
bool has_share(const SaveFile& save, int empire) {
    return empire >= 0 && empire < static_cast<int>(detail::tail_empires(save));
}

// An empire's share of the queue: first record, how many it may hold, how many it holds.
struct Slots {
    int first = 0, capacity = 0, count = 0;
};

// A list that would leave the records is cut to them: the numbers come from a file.
Slots slots_of(const SaveFile& save, int empire) {
    if (!has_share(save, empire)) {
        return {};
    }
    const auto e = static_cast<std::size_t>(empire);
    const int slots = queue_slots(save);
    Slots s;
    s.first = std::min<int>(detail::tail_entry(save, kMessageFirstOffset, e), slots);
    s.capacity = std::min<int>(detail::tail_entry(save, kMessageCapacityOffset, e), slots - s.first);
    s.count = std::min<int>(detail::tail_entry(save, kMessageCountOffset, e), s.capacity);
    return s;
}

}  // namespace

std::vector<sim::MessageRecord> queued_messages(const SaveFile& save, int empire) {
    const Slots s = slots_of(save, empire);
    std::vector<sim::MessageRecord> out;
    for (int i = 0; i < s.count; ++i) {
        sim::MessageRecord bytes{};
        for (std::size_t b = 0; b < bytes.size(); ++b) {
            bytes[b] = detail::list_byte(save, detail::kMessageList, static_cast<std::size_t>(s.first + i), b);
        }
        out.push_back(bytes);
    }
    OPENMOO2_LOG_TRACE("save", "message queue of empire {}: {} of {} records from {}", empire, s.count, s.capacity,
                       s.first);
    return out;
}

void share_message_queue(SaveFile& save, const SaveFile& before) {
    const std::size_t empires =
        std::min<std::size_t>({before.player_count, before.players.size(), detail::tail_empires(save)});
    const auto lives = [&before](std::size_t e) { return before.players[e].raw[kPlayerEliminated] == 0; };
    int living = 0;
    for (std::size_t e = 0; e < empires; ++e) {
        living += lives(e) ? 1 : 0;
    }
    const int slots = queue_slots(save);
    int k = 0;
    for (std::size_t e = 0; e < empires; ++e) {
        const int first = lives(e) ? slots * k / living : 0;
        const int end = lives(e) ? slots * (k + 1) / living : 0;
        detail::put_tail_entry(save, kMessageFirstOffset, e, static_cast<std::uint8_t>(first));
        detail::put_tail_entry(save, kMessageCapacityOffset, e, static_cast<std::uint8_t>(end - first));
        k += lives(e) ? 1 : 0;
    }
    OPENMOO2_LOG_TRACE("save", "message queue shared by {} of {} empires", living, empires);
}

void write_queued_messages(SaveFile& save, std::span<const std::pair<int, sim::Message>> messages) {
    std::array<std::vector<sim::Message>, kWidePlayerSlots> lists;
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
    for (std::size_t e = 0; e < detail::tail_empires(save); ++e) {
        const auto& list = lists[e];
        const Slots s = slots_of(save, static_cast<int>(e));
        for (std::size_t i = 0; i < list.size(); ++i) {
            const auto bytes = sim::message_bytes(list[i]);
            for (std::size_t b = 0; b < bytes.size(); ++b) {
                detail::put_list_byte(save, detail::kMessageList, static_cast<std::size_t>(s.first) + i, b, bytes[b]);
            }
        }
        detail::put_tail_entry(save, kMessageCountOffset, e, static_cast<std::uint8_t>(list.size()));
    }
    detail::put_tail_mask(save, kMessagesShownOffset, 0);
    OPENMOO2_LOG_DEBUG("save", "message queue written: {} of {} messages kept",
                       std::accumulate(lists.begin(), lists.end(), std::size_t{0},
                                       [](std::size_t sum, const auto& list) { return sum + list.size(); }),
                       messages.size());
}

bool messages_shown(const SaveFile& save, int empire) {
    return has_share(save, empire) && ((detail::tail_mask(save, kMessagesShownOffset) >> empire) & 1) != 0;
}

void set_messages_shown(SaveFile& save, int empire) {
    OPENMOO2_LOG_TRACE("save", "messages of empire {} marked as shown", empire);
    if (has_share(save, empire)) {
        detail::put_tail_mask(save, kMessagesShownOffset,
                              detail::tail_mask(save, kMessagesShownOffset) | (1U << empire));
    }
}

}  // namespace openmoo2::save
