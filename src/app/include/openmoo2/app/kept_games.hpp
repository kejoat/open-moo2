// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What stands in the way of a save (#556, #1122, docs/design/kept-games.md): it is kept as KEPT1, KEPT2 and so on in
// the folder of the saves, for up to ten games. A kept state goes only when a later one of the same game has got at
// least as far. Everybody who writes a save asks a Keeping first.
#include <compare>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/app/own_files.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"

namespace openmoo2::app {

struct Session;

inline constexpr std::string_view kKeptName = "KEPT";
// As many as a page of the load list has rows; a game has about a quarter of a megabyte.
inline constexpr std::size_t kKeptGames = 10;
// Of one game: dead ends, the way he plays now and what he left last. More are only looks at old saves.
inline constexpr std::size_t kStatesOfGame = 5;
// A game younger than this goes first when all places are taken: who tries out new races leaves many of them.
inline constexpr int kYoungTurns = 10;
// The end of the name of a copy behind the whole name: SAVE10.omsave.backup. Versions before #1122 kept other games so,
// and a file that is no save is still kept so.
inline constexpr std::string_view kBackupSuffix = ".backup";

// What tells the game of a save from another one, and how far it is.
[[nodiscard]] GameIdentity game_identity(const save::SaveFile& save, const save::Sidecar* sidecar);
[[nodiscard]] GameProgress game_progress(const save::SaveFile& save, const save::Sidecar* sidecar);
// Of a save the session writes; in a campaign the run of the session tells.
[[nodiscard]] GameIdentity game_of(const Session& session, const save::SaveFile& written);
[[nodiscard]] GameProgress running_progress(const Session& session, const save::SaveFile& written);

// Who wants to write.
enum class SaveWriter : std::uint8_t {
    automatic,  // slot 10, every turn, closing, leaving, the quick save: nobody is asked
    player,     // a slot he clicked
    confirmed,  // the same after his YES: what cannot be kept goes
};

// One writing. make_way before, written after it has worked.
class Keeping {
public:
    Keeping(const Session& session, SaveWriter who, const save::SaveFile& game);
    // Whether `file` may be written over now: nothing in it is worth keeping, or it is kept and read back. Else the
    // reason stands in OwnFiles::in_the_way.
    [[nodiscard]] bool make_way(const std::filesystem::path& file);
    // The new save stands there: the kept files whose place is needed go. One that is held goes the next time.
    void written();

private:
    [[nodiscard]] bool keep(const std::filesystem::path& file, const save::SaveContent& content,
                            const GameIdentity& game, const GameProgress& progress);

    const Session& session_;
    SaveWriter who_;
    bool classic_;
    GameIdentity running_;
    GameProgress now_;
    std::vector<std::pair<std::filesystem::path, std::filesystem::file_time_type>> superseded_{};
};

// A copy of a file that is no save, beside it with kBackupSuffix, then `.backup-2` and so on; an older one is never
// written over. False = it cannot be made.
[[nodiscard]] bool keep_unknown_file(const std::filesystem::path& file);

// Whether a name is that of a kept game: KEPT and a number, in either format.
[[nodiscard]] bool is_kept_game(const std::filesystem::path& file);
// The files of the page "kept": the kept games, then the backups of older versions; each the one played last first.
[[nodiscard]] std::vector<std::filesystem::path> kept_files(const std::filesystem::path& dir);

// Of the states of the game in `chosen` that are further than it, the one written last: among the kept games, the
// saves of every turn, slot 10 and CLOSED beside it. None = there is none, or the player said NO to one of that time or
// a later one and played on.
struct FurtherState {
    std::filesystem::path file{};
    GameProgress progress{};
    GameProgress chosen{};  // of the save in question
    bool campaign = false;
    std::string mark{};  // what a NO remembers (declined_mark)
};
[[nodiscard]] std::optional<FurtherState> further_state(const Session& session, const std::filesystem::path& chosen);
// The remembered NOs with this one: one for each game, the last kKeptGames.
[[nodiscard]] std::string with_declined(std::string_view remembered, std::string_view mark);

}  // namespace openmoo2::app
