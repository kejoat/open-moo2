// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/save/message_queue.hpp"

#include <algorithm>
#include <cstddef>

namespace openmoo2::save {
namespace {

constexpr std::size_t kRecords = 100;
constexpr std::size_t kEmpires = 8;
constexpr std::size_t kQueueOffset = 0x3211E;
// Three lists of one byte per empire: the first record, the capacity, the number of records.
constexpr std::size_t kCounterOffset = kQueueOffset + kRecords * sim::kMessageRecordBytes;
constexpr std::size_t kEndOffset = kCounterOffset + 3 * kEmpires;

}  // namespace

std::vector<sim::MessageRecord> queued_messages(const SaveFile& save, int empire) {
    std::vector<sim::MessageRecord> out;
    if (empire < 0 || empire >= static_cast<int>(kEmpires) || save.original_end() < kEndOffset) {
        return out;
    }
    const auto byte = [&](std::size_t at) { return static_cast<std::uint8_t>(save.tail[at - kTailOffset]); };
    const auto slot = static_cast<std::size_t>(empire);
    const std::size_t first = byte(kCounterOffset + slot);
    const std::size_t count = byte(kCounterOffset + 2 * kEmpires + slot);
    if (first + count > kRecords) {
        return out;
    }
    for (std::size_t k = 0; k < count; ++k) {
        sim::MessageRecord record{};
        for (std::size_t b = 0; b < record.size(); ++b) {
            record[b] = byte(kQueueOffset + (first + k) * record.size() + b);
        }
        out.push_back(record);
    }
    return out;
}

}  // namespace openmoo2::save
