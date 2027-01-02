// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What stands in the way of a save (#556, #1122, docs/design/kept-games.md): it is kept as KEPT1, KEPT2 and so on in
// the folder of the saves, for up to ten games. Of each game the end of every way he has played stays, up to five: the
// orders in the saves tell the ways apart. Everybody who writes a save asks a Keeping first.
#include <chrono>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/app/own_files.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"

namespace openmoo2::app {

struct Session;

inline constexpr std::string_view kKeptName = "KEPT";
// As many as a page of the load list has rows; a game has about a quarter of a megabyte.
inline constexpr std::size_t kKeptGames = 10;
// Ways of one game: dead ends, the one he plays now, a few tries.
inline constexpr std::size_t kStatesOfGame = 5;
// A game younger than this goes first when all places are taken: who tries out new races leaves many of them.
inline constexpr int kYoungTurns = 10;
// The end of the name of a copy behind the whole name: SAVE10.omsave.backup. Versions before #1122 kept other games so;
// now it is for what has no place among the kept games: a file that is no save, a state of another game that lies on
// the way to a kept one, the eleventh game.
inline constexpr std::string_view kBackupSuffix = ".backup";

// What tells the game of a save from another one, and how far it is.
[[nodiscard]] GameIdentity game_identity(const save::SaveFile& save, const save::Sidecar* sidecar);
[[nodiscard]] GameProgress game_progress(const save::SaveFile& save, const save::Sidecar* sidecar);
// The start of a hash of it: what stands for the game where no name of it may stand.
[[nodiscard]] std::string game_mark(const GameIdentity& game);
// Of a save the session writes; in a campaign the run of the session tells.
[[nodiscard]] GameIdentity game_of(const Session& session, const save::SaveFile& written);
[[nodiscard]] GameProgress running_progress(const Session& session, const save::SaveFile& written);

// Who wants to write.
enum class SaveWriter : std::uint8_t {
    automatic,  // slot 10, every turn, closing, leaving, the quick save: nobody is asked
    player,     // a slot he clicked
    confirmed,  // the same after his YES: what cannot be kept goes
};

struct SavedState;  // kept_games.cpp

// What the map of a saved campaign adds to the dates it shows (date_shift), without reading the campaign's files.
[[nodiscard]] int shift_of_save(const save::Sidecar* sidecar);

// One writing. make_way before, written after it has worked.
class Keeping {
public:
    Keeping(const Session& session, SaveWriter who, const save::SaveFile& game);
    // Whether `file` may be written over now: nothing in it is worth keeping, or it is kept and read back. Else the
    // reason stands in OwnFiles::in_the_way.
    [[nodiscard]] bool make_way(const std::filesystem::path& file);
    // The new save stands there: the kept files whose place is needed go. One that is held goes the next time.
    void written();
    // The running game itself becomes a kept one in `dir`, before its rules change (#1094): the last state with the old
    // rules is the end of a way of its own (kRulesOrder). Returns the file; empty = `problem` says why there is none.
    // Then call written(): what has no place any more goes.
    [[nodiscard]] std::filesystem::path keep_running(const std::filesystem::path& dir, const save::SaveFile& game,
                                                     std::string& problem);

private:
    // A kept file that goes. `backup`: into one, for it is the eleventh game.
    struct Superseded {
        std::filesystem::path file{};
        std::filesystem::file_time_type stamp{};
        bool backup = false;
    };
    [[nodiscard]] bool keep(const SavedState& coming, const save::SaveContent& content, const SavedState* running);
    void make_room(const std::vector<SavedState>& all, const SavedState& coming, std::vector<Superseded>& goes) const;
    // The new save is later than the state of its own game that made room for it. When their times say otherwise, the
    // clock was put back in between, and that is remembered for Continue (#2904).
    void note_replaced();

    const Session& session_;
    SaveWriter who_;
    bool classic_;  // the game, not the program: a game of the Remake loses no state in Classic either
    GameIdentity running_;
    GameProgress now_;
    std::vector<Superseded> superseded_{};
    std::filesystem::path target_{};  // what make_way was asked about
    std::filesystem::path kept_{};    // where the state of the running game that stood there is kept
};

// The word of the journal's line at a change of the rules: "35120 rules 4f2a91c0 +2 -1", the new rules as the start of
// a hash, then how many go on and off (#1094). It is no order: nobody reads it back but the kept games.
inline constexpr std::string_view kRulesOrder = "rules";
// More than five for each of ten games: a file that is held may stay for a while.
inline constexpr int kMostNumbers = 99;
// The name the next kept game gets in `dir`; empty = no number is free.
[[nodiscard]] std::filesystem::path next_kept_file(const std::filesystem::path& dir);

// A copy of a file with its companion beside it with kBackupSuffix, then `.backup-2` and so on up to ten; then the
// oldest but the first makes room, never `spared`. False = it cannot be made.
[[nodiscard]] bool keep_as_backup(const std::filesystem::path& file, const std::filesystem::path& spared = {});
// Whether both name the same file; an empty one names none.
[[nodiscard]] bool same_file(const std::filesystem::path& a, const std::filesystem::path& b);

// A file of the session with this content: a save that was just written or loaded without a fault.
[[nodiscard]] OwnFile own_file(const save::SaveContent& content, GameIdentity game, GameProgress progress);
// Whether a file holds, byte for byte, what the session has written there or loaded from there (#580).
[[nodiscard]] bool still_holds(const Session& session, const std::filesystem::path& file);

// Whether a name is that of a kept game: KEPT and a number, in either format.
[[nodiscard]] bool is_kept_game(const std::filesystem::path& file);
// The files of the page "kept": the kept games, then the backups of older versions; each the one played last first.
[[nodiscard]] std::vector<std::filesystem::path> kept_files(const std::filesystem::path& dir);

// See WrittenAt (own_files.hpp).
[[nodiscard]] WrittenAt written_at(const std::filesystem::path& file,
                                   std::filesystem::file_time_type now = std::filesystem::file_time_type::clock::now());
// less = `a` is surely the older one; unordered = nobody knows, for one of the two clocks was wrong.
[[nodiscard]] std::partial_ordering written_order(const WrittenAt& a, const WrittenAt& b);

// Of the states of the game in `chosen` that are further than it, the one written last: among the kept games, the
// saves of every turn, slot 10, CLOSED and RESCUED beside it. None = there is none, or the player has said NO.
struct FurtherState {
    std::filesystem::path file{};
    GameProgress progress{};
    GameProgress chosen{};  // of the save in question
    std::filesystem::path chosen_file{};
    bool campaign = false;
    bool other_branch = false;  // of the campaign, seen from the save in question
};
[[nodiscard]] std::optional<FurtherState> further_state(const Session& session, const std::filesystem::path& chosen,
                                                        std::string_view answers = {});
// What was written after the save Continue would load by itself (`chosen`, empty = there is none), or may have been,
// and is not on the way to it (#1179): of its game every save, of another game only what the program saves by itself.
// First what is surely newer, then what may be; of each the one written last. `answers`: what the player has said since
// he clicked Continue (no_to), beside what is remembered.
struct NewerState {
    enum class Kind : std::uint8_t {
        after_error,  // an error ended the program then (kErrorSaveName)
        further,      // of the same game, and further
        same_game,    // of the same game, on another way
        other_game,
        alone,  // `chosen` is empty or cannot be read
    };
    Kind kind = Kind::alone;
    FurtherState state{};  // `chosen`: only when it can be read
    bool same = false;     // of the same game as `chosen`
    bool last = false;     // surely written after everything else that is there
    // UTF-8: the ruler, of several people their number. The second one empty = nothing is known of `chosen`.
    std::string ruler{}, chosen_ruler{};
};
struct NewerStates {
    std::optional<NewerState> newest{};
    // An automatic save written later still, or perhaps, that cannot be loaded. One that is only `held` just now goes
    // first.
    std::filesystem::path unreadable{};
    bool held = false;
};
[[nodiscard]] NewerStates newer_states(const Session& session, const std::filesystem::path& chosen,
                                       std::string_view answers = {});
// What a NO to `file` covers when `chosen` is to be opened: this state and those of its game in the folder that are
// surely older than it, each by its time. A state written later is a new question.
[[nodiscard]] std::string no_to(const std::filesystem::path& file, const std::filesystem::path& chosen);
// The same for a damaged file the player was told about.
[[nodiscard]] std::string seen_damaged(const std::filesystem::path& file);
// An answer about any other file, as long as its time stays: `what` names the question, one word without a colon.
[[nodiscard]] std::string answer_about(std::string_view what, const std::filesystem::path& file);
[[nodiscard]] bool answered_about(const Session& session, std::string_view answers, std::string_view what,
                                  const std::filesystem::path& file);
// Whether nothing is lost with the game in `file` beside the one in `further`: the same game, and it lies on the way
// there (docs/design/kept-games.md "On the way").
[[nodiscard]] bool on_the_way_to(const std::filesystem::path& file, const std::filesystem::path& further);
// What is settled once `file` was named or opened by Continue: that state, and what is surely older than it or lies on
// the way to it. Not a further state of its game: that stays a question of its own. Without `named` only the files that
// cannot be read and are surely older: the next question names `file`.
[[nodiscard]] std::string settled_by(const Session& session, const std::filesystem::path& file, bool named = true);
// The same for a save that was loaded; empty = its time is right, so the next save is later than all of that anyway.
[[nodiscard]] std::string seen_by_loading(const Session& session, const std::filesystem::path& file);
// The answers of one Continue together, none of them left out.
[[nodiscard]] std::string add_answers(std::string_view answers, std::string_view more);
// The remembered answers with these: one entry for each game, the last kKeptGames, a hundred times each. Entries about
// runs have places of their own. Never longer than the settings file takes (kMostDeclinedText).
[[nodiscard]] std::string with_declined(std::string_view remembered, std::string_view answers);

}  // namespace openmoo2::app
