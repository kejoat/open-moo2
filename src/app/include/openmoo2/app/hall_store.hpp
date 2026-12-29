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
//
// Whoever changes a table holds its folder meanwhile (core/folder_lock.hpp) and enters the score in the table that is
// there then, so of two games that end at the same time both scores stay (#2174).
#include <cstdint>
#include <filesystem>
#include <optional>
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

// The hall of fame while a game ends: each score goes into the file at the moment its page asks for it, not before.
// Without a file the table lives as long as this object.
class HallAtTheEnd {
public:
    explicit HallAtTheEnd(std::filesystem::path file, std::optional<sim::HallOfFame> when_missing = std::nullopt);

    // A score page opens. Without a file the original writes its made-up table at that moment (`when_missing`,
    // Classic).
    void page_opens();
    // Enters the score in the table as it is in the file now, and writes it. When that cannot be done the pages show
    // the score all the same, and it is tried again with the next one.
    sim::HallOfFame::Outcome enter(const HallScore& score);
    // The two halves of it, as Classic does it: the score gets its place, and the file has it only after save().
    sim::HallOfFame::Outcome place(const HallScore& score);
    sim::HallOfFame::Outcome save();
    // Tries once more what could not be written. False = not saved, and the file is as it was; the log says why.
    [[nodiscard]] bool finish();

    [[nodiscard]] const sim::HallOfFame& hall() const noexcept { return hall_; }  // for the page of the table
    [[nodiscard]] const std::filesystem::path& damaged() const noexcept { return damaged_; }  // that was no table
    // The file a score could not get into: the Remake's first score waits for the HOF.M2 it is copied from.
    [[nodiscard]] const std::filesystem::path& in_the_way() const noexcept { return in_the_way_; }

private:
    void enter_waiting(bool write);

    std::filesystem::path file_;
    std::optional<sim::HallOfFame> when_missing_;
    bool made_here_ = false;  // the file holds the made-up table, written by page_opens
    sim::HallOfFame hall_{};
    sim::HallOfFame::Outcome last_{};   // of the score entered last
    std::vector<HallScore> waiting_{};  // not in the file yet
    std::size_t shown_ = 0;             // so many of them stand in hall_
    std::filesystem::path damaged_{};
    std::filesystem::path in_the_way_{};
};

}  // namespace openmoo2::app
