// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The halls of fame on the disk, read and written by the rule for the files of the player (#1113,
// docs/design/held-files.md): a table another program holds is neither missing nor damaged, and a damaged one is kept
// beside the new one.
//
// Each mode has its own (#1313, S145): Classic the original's HOF.M2, which older versions used for both, the Remake a
// file beside it. The Remake's begins once as a copy of the HOF.M2 that is there then, or empty when there is none.
// That is done by whoever comes first: the Remake when it reads its table, Classic before it writes its own. The
// Remake's file says that it is done; when it could not be made, the next one tries again.
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "openmoo2/sim/hall_of_fame.hpp"

namespace openmoo2::app {

// The table as a screen needs it, and what stands in its file.
struct LoadedHall {
    sim::HallOfFame hall{};
    std::optional<std::vector<std::uint8_t>> known{};  // the file's bytes, when they were understood
    bool unread = false;                               // the file is there, but another program holds it
    std::filesystem::path held{};                      // which one: the Remake's own, or HOF.M2 while it is copied
    std::filesystem::path damaged{};                   // the file that is there and is no table; the same two
};

// A score for the table, as HallOfFame::insert takes it.
struct HallScore {
    sim::HallEntry entry{};
    bool cheated = false;
};

// The names of the two files, and the one of a mode in the player's folder.
inline constexpr std::string_view kClassicHallName = "HOF.M2";
inline constexpr std::string_view kRemakeHallName = "HOF-REMAKE.M2";
[[nodiscard]] std::filesystem::path hall_file_in(const std::filesystem::path& folder, bool classic);

// Whether the original fills the table when somebody looks at it: there is no file, or a damaged one. Not when another
// program holds it.
[[nodiscard]] bool wants_first_hall(const std::filesystem::path& file);
// Classic: writes that table as it stands when wants_first_hall says so; a damaged one is kept beside it. The Remake's
// file is made first; when that fails nothing is written, or the ten made-up entries would come into the Remake's
// table.
void write_first_hall(const std::filesystem::path& file, const sim::HallOfFame& hall);

// A missing file gives `when_missing` (Classic's filled table) or an empty one, a damaged one an empty table and a line
// in the log, so neither keeps the player from the end of the game. An empty path: an empty table. A missing file of
// the Remake is made (above).
[[nodiscard]] LoadedHall load_hall(const std::filesystem::path& file,
                                   const std::optional<sim::HallOfFame>& when_missing = std::nullopt);
// Writes the table, which has the scores already; when it could not be read before, it is read again and the scores are
// entered then. False = not saved, and the file is as it was; the log says why.
[[nodiscard]] bool save_hall(const std::filesystem::path& file, LoadedHall loaded, std::span<const HallScore> scores);

}  // namespace openmoo2::app
