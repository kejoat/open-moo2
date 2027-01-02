// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The save games of the player (#236, docs/design/save-games.md): the folder they live in, the ten slots of the
// original's lists (SAVE1 .. SAVE10, slot 10 = auto-save), writing the running game to a slot and loading another game
// into the session. No screens here: the GAME menu (app/src/game_menu.cpp) and quick saves are built on these calls.
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/links.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

inline constexpr int kSaveSlots = 10;           // the original's, and all that Classic knows
inline constexpr int kMostSaveSlots = 99;       // of the Remake (#2975): SAVE11 and on, as they are needed
inline constexpr int kFreeSlots = 10;           // so many empty ones it offers behind those in use
inline constexpr std::size_t kNameLength = 36;  // the description field of a save without its NUL
inline constexpr int kAutoSaveSlot = 10;

// What a slot holds.
enum class SlotState : std::uint8_t {
    empty,    // no file
    ready,    // loads
    damaged,  // a file that is no readable save; `problem` says why
    network,  // a game played over a network or a line: only the list for several people opens it
};

// A file's time in the player's time zone.
struct SaveTime {
    int year = 0;
    int month = 0;  // 1 .. 12
    int day = 0;
    int hour = 0;
    int minute = 0;
    friend bool operator==(const SaveTime&, const SaveTime&) = default;
};

// When it was written, in the player's time zone; nothing when the file does not say it.
[[nodiscard]] std::optional<SaveTime> file_time(const std::filesystem::path& file);

// Why a file of a list is no save for this program.
enum class SaveTrouble : std::uint8_t {
    damaged,        // damaged, cut off or no save at all
    held,           // it or its sidecar is there and cannot be read now: another program has it for itself
    other_version,  // a whole file of another version of the original
    too_long,       // its sidecar's path is too long to open here (#2094)
};

// One line of a load or save list.
struct SaveSlot {
    int number = 0;  // 1 .. 10, in the Remake 1 .. 99; in the list of other files their place
    SlotState state = SlotState::empty;
    std::filesystem::path file{};  // empty for an empty slot
    std::string name{};            // the name the player gave it, in the codes of the game's fonts
    std::string owner{};           // ruler and race of the player, in the same codes
    std::string ruler{}, race{};   // each alone: a window may call the race otherwise, the ruler never (#2503)
    std::uint8_t race_picture = 0;
    std::uint32_t stardate_x10 = 0;
    int date_shift = 0;  // what the map of its campaign adds to it when it is shown
    std::optional<SaveTime> time{};
    std::uint8_t game_mode = 0;  // 0 one player, 1 at one computer, 2 and 3 network and modem
    bool remake = false;         // the Remake's own format (else an original save)
    bool mods = false;           // it goes by numbers (#158) or scripts (#2801) of mods
    bool campaign = false;       // a map of a campaign
    std::string problem{};       // `damaged`: the technical reason, for the log only (#1057)
    SaveTrouble trouble = SaveTrouble::damaged;
    bool newer = false;  // damaged only for this program: a newer one wrote it
    // Not loadable here either (`damaged`, with its name and date): it needs a mod or rule set this program does not
    // have (#936). The sentence for the player, by Language; empty = it needs none.
    std::array<std::string, 2> needs{};
    bool kept = false;        // on the page "kept" (kept_games.hpp)
    std::string map_words{};  // there, of a campaign: "map 2, <title>", in the codes of the fonts (#1688)
};

// The sentence for a file of a newer OpenMOO2, in the player's language (UTF-8).
[[nodiscard]] std::string newer_save_text(const Session& session, const std::filesystem::path& file);

// The sentence for an original save of `size` bytes, which no other save has (#993), as above.
[[nodiscard]] std::string other_size_text(const Session& session, const std::filesystem::path& file,
                                          std::uint64_t size);

// The sentence for a damaged file whose records name others that do not exist (#689), as above.
[[nodiscard]] std::string broken_link_text(const Session& session, const std::filesystem::path& file,
                                           const save::BrokenLink& link);

// The sentence for the human at the computer about his colonies that lost colonists at loading (Session::surplus_gone),
// in the codes of the game's fonts; empty = nothing to tell him now. What it tells is taken off the list.
[[nodiscard]] std::string surplus_text(Session& session);

// The sentence for a save that another program holds, or whose sidecar it holds (#1111), as above.
[[nodiscard]] std::string held_save_text(const Session& session, const std::filesystem::path& file);

// The sentence for a file that turned out to be no usable save, or is gone, as above.
[[nodiscard]] std::string damaged_save_text(const Session& session, const std::filesystem::path& file);

// What is wrong with a `damaged` slot and what helps, without the name of the file but for `held`; as above (#1057).
[[nodiscard]] std::string unreadable_save_text(const Session& session, const SaveSlot& slot);
// For a save that is whole and whose companion's path is too long to open (#2150), with what the player can do.
[[nodiscard]] std::string companion_too_long_text(const Session& session, const std::filesystem::path& save);
// What quick load and --load say about a save that was not read for another reason than its content; empty = it is
// damaged.
[[nodiscard]] std::string refused_load_text(const Session& session, const std::filesystem::path& save,
                                            save::SaveErrorCode code);

// Which list of the load dialog.
enum class SaveListKind : std::uint8_t {
    own,         // the ten slots of the save folder: the only list the program writes to
    own_second,  // a slot that holds a save of both formats: the older one
    others,      // quick saves, auto-saves of every turn and further files, newest first, ten to a list
    kept,        // the games that stood in the way of a save (kept_games.hpp), Remake only
    original,    // the saves of the original game: loading only
};

// The ten lines of one list.
struct SaveList {
    SaveListKind kind = SaveListKind::own;
    std::filesystem::path dir{};
    std::array<SaveSlot, kSaveSlots> slots{};
    [[nodiscard]] bool empty() const noexcept;  // no slot has a file
};

// The folder for the player's saves: --save-dir, else `save_dir` of the settings, else the per-user default
// (default_saves_dir). A run by a machine (run_by_machine) has no default: without an explicit folder the result is
// empty and nothing is read or written.
[[nodiscard]] std::filesystem::path save_folder(const Options& options, const ComfortSettings& settings);
// Whether a folder is there or the first save can make it.
[[nodiscard]] bool folder_can_be_there(const std::filesystem::path& folder);
// The sentence for the start of the Remake when the folder of the saves is not there and cannot be made either: a stick
// or a network drive that is not connected, also behind a link. Empty = there is nothing to say; a folder
// that only waits for the first save is made then, with all steps to it. UTF-8, in the player's language.
[[nodiscard]] std::string lost_save_folder_text(const std::filesystem::path& folder, Language language);
// The same for any folder of the saves that is there and does not say what is in it: the lists would be empty without a
// word.
[[nodiscard]] std::string unread_save_folder_text(const std::filesystem::path& folder, Language language);
// For the start, too: the folder's path is too long for this Windows, so nothing can be saved there (#2150). Else
// empty.
[[nodiscard]] std::string long_save_folder_text(const std::filesystem::path& folder, Language language);
// What the player can do about a path that is too long: one sentence, for Windows with the switch for long paths.
[[nodiscard]] std::string long_path_advice(Language language);
// The folders that may hold saves of the original game: the data folder when it is an installed game, else the folder
// the data was imported from. Never written to.
[[nodiscard]] std::vector<std::filesystem::path> original_save_folders(const std::filesystem::path& data_dir);
// Why the program must not write saves into `dir`: it belongs to the original game. Empty = it may.
[[nodiscard]] std::string save_folder_problem(const std::filesystem::path& dir);
// Why the command 'close' of an input script, which saves the game, is refused (#576): the run has no --save-dir, or it
// saves into the player's own folder. Empty = it may.
[[nodiscard]] std::string script_close_problem(const Options& options);

// What the file holds; never an error, `state` and `problem` tell what is wrong.
// `names`: the language its names are shown in (names_shown), nothing = as they stand there.
// `whole` (when given) gets the save itself, nothing when it cannot be read.
[[nodiscard]] SaveSlot read_save_slot(const std::filesystem::path& file, int number,
                                      std::optional<DataLanguage> names = std::nullopt,
                                      std::optional<save::LoadedSave>* whole = nullptr);
// The same slot read once more when it was held (SaveTrouble::held) as the list was made; any other stays as it is.
// "Try again in a moment" (held_save_text) is a click on the same row.
[[nodiscard]] SaveSlot look_again(SaveSlot slot, std::optional<DataLanguage> names = std::nullopt);
// The files of the ten slots of a folder. Each may hold a save of both formats: `first` is the newer one, at the same
// time that of the mode. `original_only`: the original's own folder. On a case-sensitive disk a name can be there twice
// (SAVE1.GAM, save1.gam): the one written last stands in the slot, and the lists show the other one too (#2237).
struct SlotFiles {
    int number = 0;
    std::filesystem::path first{};
    std::filesystem::path second{};
};
[[nodiscard]] std::array<SlotFiles, kSaveSlots> slot_files(const std::filesystem::path& dir, bool original_only,
                                                           bool classic = false);
// The Remake's slots behind the ten that hold a file, by their number (#2975).
[[nodiscard]] std::vector<SlotFiles> more_slot_files(const std::filesystem::path& dir);
[[nodiscard]] bool stands_in_slot(std::span<const SlotFiles> slots, const std::filesystem::path& file);
// The number of the slot a file name stands for, in either format and any letter case; 0 = it is another name.
[[nodiscard]] int slot_number(const std::filesystem::path& file);
// Whether a name is that of one of the ten slots, in either format.
[[nodiscard]] bool is_slot_file(const std::filesystem::path& file);
// The slots the Remake offers for saving: the ten; when all of them are taken, or one behind them is, as many as reach
// kFreeSlots past the last one in use.
[[nodiscard]] std::vector<SaveSlot> slots_for_saving(const Session& session);
// The ten slots of the player's own folder, the first of list_saves().
[[nodiscard]] SaveList own_slots(const Session& session);
// Slot 10 of them alone; no other file is read.
[[nodiscard]] SaveSlot auto_save_slot(const Session& session);
// The lists of the session, the own one first (always there); the others only when they hold a file.
[[nodiscard]] std::vector<SaveList> list_saves(const Session& session);

// The name a save gets when the player types none: ruler, race, number of colonies, as the original builds it.
[[nodiscard]] std::string default_save_name(Session& session);
// Writes the running game to slot 1 .. 10 (the Remake: 1 .. kMostSaveSlots) of the save folder under `name` (empty =
// default_save_name) in the format of its mode; creates the folder. The file is replaced only after the new one is
// complete. Returns the error text. `confirmed`: the player has said yes to kept_question.
[[nodiscard]] std::string save_to_slot(Session& session, int number, std::string_view name, bool confirmed = false);
// After save_to_slot did not work: the question whether to write all the same, UTF-8, when another game stands there
// that would be lost (kept-games.md "When it cannot be kept"). Empty = nothing to ask; so always for a game of
// Classic.
[[nodiscard]] std::string kept_question(const Session& session, int number);

// The auto-save of the original (slot 10, before a turn end and when the player leaves): the folder it goes to, empty
// = none. Writing is save_to_slot's.
[[nodiscard]] std::filesystem::path auto_save_folder(const Session& session);
// In the Remake it goes to a second place when slot 10 cannot be written over (kClosedSaveName). `spared`: the save
// that is loaded next stays as it is; when it is slot 10 itself, the game goes to the second place.
[[nodiscard]] std::string write_auto_save(const Session& session, const std::filesystem::path& spared = {});
// The first one, as soon as a new game is made (#990, Classic): without a name and with the generator as the set-up
// left it (`setup_end`), before it goes back to the galaxy seed. The slot's game of before is kept.
[[nodiscard]] std::string write_new_game_save(const Session& session, std::uint32_t setup_end);

// What the player reads when one of these two did not work, one or two whole sentences in his language (UTF-8); the
// reason they return is for the log (#1084). A question may follow.
[[nodiscard]] std::string slot_not_saved_text(const Session& session, int number);
[[nodiscard]] std::string auto_not_saved_text(const Session& session);
// The same for any other file of a game, e.g. the quick save.
[[nodiscard]] std::string file_not_saved_text(const Session& session, const std::filesystem::path& file);
// Why the Remake does not write over a save of the original at `name`; as above.
[[nodiscard]] std::string original_save_text(const Session& session, const std::string& name);
// The same for the save of every turn (#1110).
[[nodiscard]] std::string turn_not_saved_text(const Session& session);

// The window is closed (#603): the game goes to slot 10, and when that cannot be written to a second place beside it,
// the file kClosedSaveName. The lists show it, and "Continue" of the Remake takes it while it is newer than slot 10
// (continue_slot). Returns why neither could be written, empty = one is.
inline constexpr std::string_view kClosedSaveName = "CLOSED";
[[nodiscard]] std::string write_closing_save(const Session& session);

// An error has ended the program (#1179, last_save.hpp): the game goes to a file of its own beside the slots, so no
// other save is touched. What stands there already is kept as everywhere (kept_games.hpp).
inline constexpr std::string_view kErrorSaveName = "RESCUED";
[[nodiscard]] std::filesystem::path error_save_path(const Session& session);  // empty = there is no folder
// Returns why it could not be written, empty = it is.
[[nodiscard]] std::string write_error_save(const Session& session);
// A game of the Remake, in Classic too: whether it stands as it was loaded, and its file is still there. Then leaving
// writes nothing: a look at an old save takes the place of none.
[[nodiscard]] bool nothing_played(const Session& session);
// Some screens write into the game when they are only opened: a page to remember, a colony worked out anew. That is no
// playing (#1684). Whoever changes the game so asks before whether it was untouched, and says afterwards that it still
// is.
[[nodiscard]] bool only_looked(const Session& session);
void note_look(Session& session);
// Whether a screen gives this order by itself because it was opened: a visit of the leaders without a step, the design
// the build screen of Classic makes. Every other order is the player's and counts as playing, also when nothing in the
// game changes: the journal may be the only place that knows it (whose design it is, design_fill.cpp).
[[nodiscard]] bool given_by_opening(const sim::Command& command);
// Called when a load is through.
void remember_loaded_state(Session& session, const std::filesystem::path& file);
// What "Continue" loads: `slot` (slot 10 of the lists), in the Remake the second place when that is newer. An older
// game is never opened without a word (#1114).
struct ContinueGame {
    SaveSlot slot{};                       // the game to load; not `ready` = there is none, or none just now (`held`)
    std::optional<SaveSlot> instead_of{};  // a newer file that cannot be loaded: the player is asked about `slot`
};
[[nodiscard]] ContinueGame continue_slot(const Session& session, SaveSlot slot);
// That question, UTF-8.
[[nodiscard]] std::string older_game_question(const Session& session, const ContinueGame& found);
// The question about what was written after the save Continue would load by itself (newer_states), UTF-8.
[[nodiscard]] std::string newer_state_question(const Session& session, const NewerState& newer,
                                               const std::filesystem::path& chosen);
// The question whether to go on with a further state of the game that Continue would load (kept_games.hpp), UTF-8.
[[nodiscard]] std::string further_state_question(const Session& session, const FurtherState& further);

// The session knows that `file` holds `content`, a save of `game` (#580): a Keeping does not take it apart while file
// and sidecar hold exactly that.
void remember_own_file(const Session& session, const std::filesystem::path& file, const save::SaveContent& content,
                       GameIdentity game, GameProgress progress);

// The save of every turn (settings `auto_save_every_turn` and `autosave_slots`): `game` goes to AUTOSAVE of `dir`, up
// to `slots` older ones are kept. It is written to AUTOSAVE0 first, then the older ones make room, then it takes its
// place; so a failure costs none of them, and whenever the program ends every file is a whole game (#1110). Returns the
// error text for the log, empty = written.
[[nodiscard]] std::string write_turn_save(const Session& session, const std::filesystem::path& dir, int slots,
                                          const save::SaveFile& game);
// Its middle step: AUTOSAVE becomes AUTOSAVE2, AUTOSAVE2 becomes AUTOSAVE3 and so on, up to the first place without a
// file; when all are taken the last one is replaced (after a Keeping). Sidecars move along. False when a file had to
// stay: nothing after it has moved.
bool shift_auto_saves(const Session& session, const std::filesystem::path& dir, int slots);

// The file of the quick save: in `--auto-save-dir`, else in the save folder of the session; empty without a folder.
[[nodiscard]] std::filesystem::path quick_save_path(const Options& options, const Session& session);
// Writes the running game to `path` (the format of its mode). Returns the error text, empty on success.
[[nodiscard]] std::string write_quick_save(const Session& session, const std::filesystem::path& path);
// The running game as a kept one (kept_games.hpp), before its rules change (#1094): its file, or a sentence for the
// player why there is none; the log has the technical reason (#2239). Nothing of the player is written over.
[[nodiscard]] Expected<std::filesystem::path, std::string> keep_before_rules(const Session& session);
// The same before a player of a network game is removed (S206).
[[nodiscard]] Expected<std::filesystem::path, std::string> keep_before_removal(const Session& session);
// Loads `path` as the session's game and returns its galaxy map: nothing of the running game goes on (journal,
// notices, council, end of game). `at_one_computer`: from the list for several people, so a network game goes on with
// everybody at this computer. When that fails the running game is unchanged and the error names the file.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> load_into_session(const Options& options,
                                                                                   Session& session,
                                                                                   const std::filesystem::path& path,
                                                                                   bool at_one_computer = false);

// A loaded game: its map and, for an imported save, the rule window over it.
struct LoadedGame {
    std::unique_ptr<ui::Screen> map{};
    std::unique_ptr<ui::Screen> rules_window{};  // an imported original save: opens over the map (#203)
    [[nodiscard]] ui::Transition transition() && {
        return ui::Transition::restart(std::move(map), std::move(rules_window));
    }
};
// load_into_session for the menus: with the rule choice of an imported save and as a transition that closes every
// screen of the running game.
[[nodiscard]] Expected<LoadedGame, std::string> load_game(const Options& options, Session& session,
                                                          const std::filesystem::path& file,
                                                          bool at_one_computer = false);

}  // namespace openmoo2::app
