// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The list that two programs compare before a network game (S51, docs/design/network-messages.md section 5): everybody
// needs the same program, rules, mods and campaign. One function compares, both sides call it, so both read the same.
// Language, screen, comforts and looks of the program are never in it, and nothing that tells about the computer: no
// folder, no name of a file, no name of a person.
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"

namespace openmoo2::app {

struct Session;
struct ModShelf;

// A mod or a campaign: what it calls itself, and the number of its file.
struct ListedPart {
    std::string id{};
    std::string version{};
    std::string sha256{};  // of the file; empty = the folder of an author, with which nobody can play in a network
    friend bool operator==(const ListedPart&, const ListedPart&) = default;
};

struct GameList {
    std::string version{}, build{};       // of the program
    std::string ruleset{}, rules_hash{};  // its rule tables, before any mod
    std::vector<ListedPart> mods{};       // switched on
    std::optional<ListedPart> campaign{};
    // SHA-256 over the values from the player's data files that count in battles and journeys (sizes of the explosions,
    // cells of the nebulae); empty = they cannot be read.
    std::string data_number{};
    // Only in the list of the computer that decides: the rules of its game, which hold for all.
    std::vector<std::string> options{};  // the switches that are on
    std::string game_rules_hash{};       // the tables with the numbers mods have changed
    friend bool operator==(const GameList&, const GameList&) = default;
};

// This program's list. `mods`: listed_mods(); `hosts`: with the rules of the running game.
[[nodiscard]] GameList make_game_list(const Session& session, std::vector<ListedPart> mods, bool hosts);
// The same for the computer that decides before its new game is made (#2877): the rules that are chosen for it.
[[nodiscard]] GameList make_list_of_new_game(const Session& session, std::vector<ListedPart> mods);
// The switched-on mods of the player's folder.
[[nodiscard]] std::vector<ListedPart> listed_mods(const ModShelf& shelf);
// GameList::data_number of the open data.
[[nodiscard]] std::string counted_data_number(const Session& session);

struct ListDifference {
    enum class What : std::uint8_t {
        program,        // version or build
        rules,          // the tables
        switches,       // one the guest's program does not know
        needed_switch,  // one that has to be on in every network game and is off in this one
        mod_missing,    // the guest has not switched it on
        mod_extra,      // the guest has switched on one the host has not
        mod_other,      // the same mod, another version or file
        mod_folder,     // no file, only an author's folder
        campaign,
        data,  // the only one with which one can play
    };
    What what = What::program;
    std::string id{};  // of the mod, campaign or switch
    std::string host{}, guest{};
    [[nodiscard]] bool refuses() const noexcept { return what != What::data; }
    friend bool operator==(const ListDifference&, const ListDifference&) = default;
};
// "1.0.0 build 3f2a91c04d" as the sentence below names a program, and the difference made of two of them.
[[nodiscard]] std::string program_words(std::string_view version, std::string_view build);
[[nodiscard]] ListDifference program_difference(std::string host, std::string guest);
// What differs, in the order of the list; empty = the two can play together.
[[nodiscard]] std::vector<ListDifference> compare_lists(const GameList& host, const GameList& guest);
[[nodiscard]] bool can_play_together(std::span<const ListDifference> differences) noexcept;
// One sentence for the player, UTF-8.
[[nodiscard]] std::string difference_text(const ListDifference& difference, Language language);

// The switches without which people at several computers would not have the game of one computer
// (docs/design/network-steps.md section 2, rows 1, 3 and 8).
[[nodiscard]] std::span<const std::string_view> needed_switches() noexcept;

}  // namespace openmoo2::app
