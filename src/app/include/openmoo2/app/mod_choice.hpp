// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The mods of the player (#158, docs/design/mods.md; Remake only): the folder with their files, which of them are
// switched on and in which order, what they make of the rules of a new game, and the window Mods. The folder is looked
// at when the window opens and when a game with a switched-on mod begins, never otherwise, and never in Classic. A
// running game holds its numbers itself (save::Sidecar::rule_changes) and never comes here.
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/app/game_list.hpp"
#include "openmoo2/app/options.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/mods/mod.hpp"
#include "openmoo2/mods/order.hpp"
#include "openmoo2/package/problem.hpp"
#include "openmoo2/ui/mods_screen.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

struct Session;

// --mods-dir, else `mods` in the player's folder beside that of the saves; a run by a machine has none of its own.
[[nodiscard]] std::filesystem::path mods_folder(const Options& options);

// One entry of the remembered choice (ComfortSettings::mods): "example.busy-yards:1a2b3c4d", with a minus in front when
// the mod is only listed there and switched off. The digits are the first ones of the file's number, "folder" for the
// folder of an author.
struct ModWish {
    std::string id{};
    std::string digits{};
    bool on = false;
    [[nodiscard]] static std::optional<ModWish> read(std::string_view text);
    [[nodiscard]] std::string text() const;
};

// A file of the folder.
struct ModFile {
    std::filesystem::path path{};
    std::string name{};  // of the file, for a mod without a title
    mods::ReadMod read{};
    std::string sha256{};  // of the file, also of one with a mistake; empty = a folder, or see heads
    // Only looked into and not read to its end (ModLook::heads): enough for a list. Before it is switched on it is
    // read.
    bool heads = false;
    std::string remembered{};                // the digits of the choice, while its own number is not known
    std::vector<std::string> passed_over{};  // names in a folder that are no files of a mod
    bool folder = false;
    bool wanted = false;     // the player has switched it on, also when it cannot be read now
    std::string known_as{};  // the remembered id of a folder whose mod.json cannot be read
    // No file, but a remembered mod that was not found while something in the folder could not be read: these digits.
    // It keeps its place and its switch, for nobody knows that it is gone.
    std::string missed{};
    [[nodiscard]] const std::string& id() const noexcept { return read.head.id.empty() ? known_as : read.head.id; }
    [[nodiscard]] std::string digits() const;  // as in ModWish
};

// What is there, in the order of the list, and what of it counts.
struct ModShelf {
    std::filesystem::path folder{};
    package::Said not_all{};   // why not everything in it was seen; empty = it was
    bool folder_held = false;  // it could not be read, which may be otherwise in a moment
    std::vector<ModFile> files{};
    bool fixed = false;                     // chosen with --mod for this run
    std::vector<bool> on{};                 // by file: switched on, and it can be read
    std::vector<ModWish> gone{};            // switched on, but not in the folder any more; not told yet
    std::vector<ModWish> unseen{};          // switched off and not found, but a damaged file may be it: only remembered
    std::vector<ModWish> changed{};         // switched on, but the folder has another file of it: told until he decides
    std::vector<std::size_t> order{};       // files that count for a new game, the first one first
    std::vector<package::Said> left_out{};  // by file: why it does not count although it is on
    std::vector<mods::Contest> contests{};  // places are those in `files`
    package::Said fault{};                  // why no game can begin with all of them together, and whose number it is
    NewGameMods game{};                     // what a new game gets
};
// Looks into the folder; empty in Classic, which does not open it. Tests count the looks. What was read of a file is
// kept as long as its size and time stay. `patience` = the wait for held files, one for all of them.
enum class ModLook : std::uint8_t {
    whole,  // every file is read to its end
    on,     // only mods that are switched on, the others are not in the shelf: for whoever wants what counts now
    heads,  // of the others only the heads (ModFile::heads): 200 large mods would stop the program for seconds
};
[[nodiscard]] ModShelf look_at_mods(const Options& options, const Session& session, ModLook look = ModLook::whole,
                                    std::shared_ptr<Patience> patience = nullptr);
// What was read of the mods is kept between two looks, their pictures only up to so many bytes (256 MiB; tests take
// less). Another start of the program in the same run forgets all of it: the player may have imported other data.
[[nodiscard]] std::uint64_t& most_kept_picture_bytes() noexcept;
[[nodiscard]] std::uint64_t kept_picture_bytes();
void forget_read_mods();
// How many files of mods were read anew so far, for tests.
[[nodiscard]] int mods_read() noexcept;
[[nodiscard]] int mod_folder_looks() noexcept;

// Before a new game: session.new_game_mods gets what the switched-on mods change. Gives the sentences the player reads
// about those that do not count, in his language; empty = nothing to tell. Without a switched-on mod the folder is not
// looked at.
std::string take_mods(const Options& options, Session& session);
// The switched-on mods that count, as a network game compares them (#2878): Session::mods_on. Without one the folder is
// not looked at.
[[nodiscard]] std::vector<ListedPart> switched_on_mods(const Options& options, const Session& session);
// The switches they set (#2942), for a page before the Rules window. Without one that is on the folder is not looked
// at.
[[nodiscard]] std::vector<sim::ModLine> switched_on_switches(const Options& options, const Session& session);
// "Busy Yards 1.0.0, Other 2.1.0": the mods of the game that is being set up, for the window with its rules.
[[nodiscard]] std::string new_game_mod_names(const Session& session);

// The rows of the window for this shelf.
[[nodiscard]] std::vector<ui::ModRow> mod_rows(const ModShelf& shelf, const Session& session);
// What its switches and arrows do with the shelf; every change is remembered at once.
[[nodiscard]] ui::ModsScreen::Actions mod_actions(Session& session, const std::shared_ptr<ModShelf>& shelf);
// Makes the folder the window sends the player to, but not in the place of one that is away while mods are remembered.
void make_mods_folder(const ModShelf& shelf, const Session& session);
// What the window says when the program was started with --no-mods, UTF-8.
[[nodiscard]] std::string no_mods_text(Language language);
// The window Mods, from the main menu or the menu of a running game.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_mods(const Options& options, Session& session);

}  // namespace openmoo2::app
