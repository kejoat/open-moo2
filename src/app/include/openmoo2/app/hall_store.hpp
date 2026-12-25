// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The hall of fame on the disk (HOF.M2), read and written by the rule for the files of the player (#1113,
// docs/design/held-files.md): a table another program holds is neither missing nor damaged, and a damaged one is kept
// beside the new one.
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <vector>

#include "openmoo2/sim/hall_of_fame.hpp"

namespace openmoo2::app {

// The table as a screen needs it, and what stands in its file.
struct LoadedHall {
    sim::HallOfFame hall{};
    std::optional<std::vector<std::uint8_t>> known{};  // the file's bytes, when they were understood
    bool unread = false;                               // the file is there, but another program holds it
};

// A score for the table, as HallOfFame::insert takes it.
struct HallScore {
    sim::HallEntry entry{};
    bool cheated = false;
};

// A missing file gives `when_missing` (Classic's filled table) or an empty one, a damaged one an empty table and a line
// in the log, so neither keeps the player from the end of the game. An empty path: an empty table.
[[nodiscard]] LoadedHall load_hall(const std::filesystem::path& file,
                                   const std::optional<sim::HallOfFame>& when_missing = std::nullopt);
// Writes the table, which has the scores already; when it could not be read before, it is read again and the scores are
// entered then. False = not saved, and the file is as it was; the log says why.
[[nodiscard]] bool save_hall(const std::filesystem::path& file, LoadedHall loaded, std::span<const HallScore> scores);

}  // namespace openmoo2::app
