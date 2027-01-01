// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The file of a run through a campaign (`.omrun`, #2103, docs/design/campaign.md section 24): the state at the entrance
// of every station the player has reached, and the author's files the run was begun with. So the story goes on between
// two maps, where there is no game to save, and can be begun again from an earlier station. Bytes in, value out; which
// file of a folder is written is the program's (app/campaign_runs).
//
// Layout, little-endian: 16 bytes of magic, version major and minor (16 bits each), then sections: a tag of four
// letters, a length (32 bits), the bytes. META (who plays, where he stands) first, CAMP (the stations), CDEF (the
// files, pack_files), card (what the card tells of each map, card.hpp; only when there is any), last SUMS: the SHA-256
// of all before it. A tag with a capital first letter that the reader does not know refuses the file, another one is
// kept.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/campaign/run.hpp"
#include "openmoo2/core/data_language.hpp"
#include "openmoo2/core/expected.hpp"

namespace openmoo2::campaign {

inline constexpr std::string_view kRunMagic{"OPENMOO2-RUN\r\n\x1A\0", 16};
// The minor version is 1 only in a file that holds what came later (the bag of #2488, the number of the campaign's file
// of #465), 2 only in one with ships or designs in a bag (#2525), and 3 only in one with a ship that nobody builds
// (#2860), so that an older program calls such a file the work of a newer one and not damaged.
inline constexpr std::uint16_t kRunFormatMajor = 1, kRunFormatMinor = 3;
inline constexpr std::string_view kRunSuffix = ".omrun";
inline constexpr std::size_t kMaxRunFile = std::size_t{16} * 1024 * 1024;

// The names of the map before a station, in the characters of the game: the story between two maps may name them, and
// the game of that map is not in this file.
struct NamesBehind {
    struct Empire {
        std::string ruler{}, race{};
        std::uint8_t race_number = 0;
        friend bool operator==(const Empire&, const Empire&) = default;
    };
    struct Star {
        std::uint16_t number = 0;
        std::string name{};
        friend bool operator==(const Star&, const Star&) = default;
    };
    std::vector<Empire> empires{};  // by their number in the game
    std::vector<Star> stars{};      // only those that are places of that map
    // The language of the data in whose signs they are (#2149); nothing = nobody knows, and they stay as they are.
    std::optional<DataLanguage> letters{};
    [[nodiscard]] bool empty() const noexcept { return empires.empty() && stars.empty(); }
    friend bool operator==(const NamesBehind&, const NamesBehind&) = default;
};
inline constexpr std::size_t kMostEmpiresBehind = 16, kMostStarsBehind = 1000;

struct Entrance {
    Run run{};  // as the station was entered
    NamesBehind behind{};
    friend bool operator==(const Entrance&, const Entrance&) = default;
};

struct RunFile {
    // Who plays, in the characters of the game.
    std::string ruler{};
    int banner = 0;
    std::string race_name{};  // of an own race
    // The language of the data in whose signs these two names are, as NamesBehind::letters. In the file one line of
    // META says it for them and for every station; a program from before it leaves the line out when it writes the file
    // again, and then nobody knows any more.
    std::optional<DataLanguage> letters{};
    bool finished = false;              // the player has read the ending he stands at
    bool result_unread = false;         // the map before this station has ended and its result was not read to the end
    bool played = false;                // he has ended a turn of the map he stands at
    std::size_t current = 0;            // the entrance where he stands
    std::vector<Entrance> entrances{};  // in the order he reached them, also those of other ways; never empty in a file
    std::vector<std::uint8_t> files{};  // pack_files() of the campaign
    std::vector<std::pair<std::array<char, 4>, std::vector<std::uint8_t>>> unknown{};
    [[nodiscard]] const Run& last() const { return entrances.at(current).run; }
    friend bool operator==(const RunFile&, const RunFile&) = default;
};

struct RunFileError {
    bool newer = false;  // a newer program wrote it; else it is damaged
    std::string text{};  // for the log
};

// `check_sum`: off only for the fuzz target, so it reaches what stands behind the check number.
[[nodiscard]] std::vector<std::uint8_t> write_run_file(const RunFile& file);
// The same, never larger than kMaxRunFile: where a run stands is worth more than the oldest of the stations it can
// begin again from, so those go first, no more than needed. The one it stands at stays.
struct FittingRunFile {
    std::vector<std::uint8_t> bytes{};
    std::size_t forgotten = 0;  // so many of the oldest stations are not in it: forget_oldest() makes the run the same
};
[[nodiscard]] FittingRunFile write_fitting_run_file(const RunFile& file);
void forget_oldest(RunFile& file, std::size_t count);
[[nodiscard]] Expected<RunFile, RunFileError> read_run_file(std::span<const std::uint8_t> bytes, bool check_sum = true);

// Whether two states belong to one run: the same files, the same start, the same number (Run::again).
[[nodiscard]] bool same_run(const Run& a, const Run& b);
// Whether two runs stand at the same station and came there on the same way; the attempt at it may be another one.
[[nodiscard]] bool same_visit(const Run& a, const Run& b);
// Whether everything behind `a` is behind `b`, too: the same maps with the same results and the same choices.
[[nodiscard]] bool on_the_way(const Run& a, const Run& b);
// Something is behind the player that a new start does not give back: a map or a choice.
[[nodiscard]] bool has_history(const Run& run) noexcept;

// The names of the map before `run`: those of any station on its way behind the same map. Who goes on from the file has
// no map open that could tell them, so the first station behind the map knows them for all (#2361).
[[nodiscard]] NamesBehind names_behind(const RunFile& file, const Run& run);

// Takes an entrance into the file, each visit once: a later attempt takes the place of an earlier one. Nothing that is
// there goes, so a state on another way costs none. One without names gets those the file has. Returns its place.
std::size_t take_entrance(RunFile& file, Entrance entrance);
// A new run beside this one that begins at the entrance `at`, with the stations on the way to it. `again` = its number.
[[nodiscard]] RunFile begin_again(const RunFile& file, std::size_t at, std::uint32_t again);

}  // namespace openmoo2::campaign
