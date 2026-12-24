// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The message queue of a save, which the turn summary lists (docs/re/turn-reports.md section 4): 100
// records shared by the empires, each with its first record, capacity and count, and a bit per empire once its summary
// was shown.
#include <cstddef>
#include <span>
#include <utility>
#include <vector>

#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/summary_messages.hpp"
#include "openmoo2/sim/turn_message.hpp"

namespace openmoo2::save {

inline constexpr std::size_t kMessageQueueOffset = 0x3211E;     // 100 x 18 bytes
inline constexpr std::size_t kMessageFirstOffset = 0x32826;     // u8 x 8
inline constexpr std::size_t kMessageCapacityOffset = 0x3282E;  // u8 x 8
inline constexpr std::size_t kMessageCountOffset = 0x32836;     // u8 x 8
inline constexpr std::size_t kMessagesShownOffset = 0x3283E;    // u8: bit per empire
inline constexpr std::size_t kNewsShownOffset = 0x3283F;        // u8
inline constexpr int kMessageSlots = 100;
inline constexpr int kWideMessageSlots = 163;  // of a game for 13 empires, in proportion

[[nodiscard]] std::vector<sim::MessageRecord> queued_messages(const SaveFile& save, int empire);

// Divides the 100 records among the empires that live in `before`, the game at the start of the turn: the k-th of n
// gets the records from 100 k / n to 100 (k + 1) / n, an eliminated one none (0xEEB3A, turn step 2).
void share_message_queue(SaveFile& save, const SaveFile& before);

// What a turn end does with the queue: every empire's list starts empty and takes the turn's records in order (a full
// list gives up its lowest priority when the new record's is higher), the summary counts as not shown.
void write_queued_messages(SaveFile& save, std::span<const std::pair<int, sim::Message>> messages);

// Whether the empire has seen its messages.
[[nodiscard]] bool messages_shown(const SaveFile& save, int empire);
void set_messages_shown(SaveFile& save, int empire);

}  // namespace openmoo2::save
