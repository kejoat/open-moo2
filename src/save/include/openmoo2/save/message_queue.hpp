// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The message queue of the turn summary in a save (docs/re/formats/save.md "Message queue"): 100 records shared by the
// human empires, each with its own part. Only reads.
#include <vector>

#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/summary_messages.hpp"

namespace openmoo2::save {

// The records of one empire in the order of the list; empty when the file ends before the queue or its counters point
// outside the 100 records.
[[nodiscard]] std::vector<sim::MessageRecord> queued_messages(const SaveFile& save, int empire);

}  // namespace openmoo2::save
