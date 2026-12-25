// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The save files the session wrote or loaded for the running game, with their content (#580). While a file and its
// sidecar hold exactly these bytes, the program knows whose game it is and does not take it apart before writing over
// it (Keeping, kept_games.hpp).
#include <compare>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/save/save_with_sidecar.hpp"

namespace openmoo2::app {

// What stays the same from the first turn of a game to its last: where the stars stand and who its empires are. A
// campaign is one game over all its maps and attempts: only `campaign` counts there, the rest is empty.
struct GameIdentity {
    std::vector<std::pair<std::uint16_t, std::uint16_t>> stars{};
    std::vector<std::pair<std::string, std::string>> empires{};  // ruler's and race's name
    std::string campaign{};                                      // which one, and the number drawn at its start
    friend bool operator==(const GameIdentity&, const GameIdentity&) = default;
};

// How far a game is: in a campaign the maps behind the player and the attempt at this one come first.
struct GameProgress {
    std::int64_t maps = 0;
    std::int64_t attempt = 0;
    std::uint16_t stardate = 0;  // x 10
    friend auto operator<=>(const GameProgress&, const GameProgress&) = default;
};

struct OwnFile {
    save::SaveContent content{};  // the bytes of the file and of its sidecar
    GameIdentity game{};          // the game they hold
    GameProgress progress{};
};

// Why a file was not written over (Keeping::make_way).
struct InTheWay {
    enum class Why : std::uint8_t {
        nothing,       // it may be written over
        held,          // it or its sidecar cannot be read now: another program has it for itself
        no_copy,       // what stands there cannot be kept: no room, no right to write
        further_kept,  // another game, of which a further and a later state are kept: this one would go
    };
    Why why = Why::nothing;
    std::filesystem::path file{};
    bool same_game = false;           // a further state of the running game
    std::string ruler{};              // of the game there, UTF-8; empty = no save
    std::uint16_t stardate = 0;       // of the state there, x 10
    std::uint16_t kept_stardate = 0;  // of the further state
};

struct OwnFiles {
    std::map<std::filesystem::path, OwnFile> files{};
    std::uint32_t full_checks = 0;  // old files taken apart to see whose game they hold
    InTheWay in_the_way{};          // of the last writing
    bool second_place = false;      // the last automatic save went there, slot 10 was not free (kClosedSaveName)
    // When the state the running game was loaded from was written. What the session finds of this game, did not write
    // itself and is not older is another way of it (kept-games.md "Two ways of one game").
    std::optional<std::filesystem::file_time_type> loaded_at{};
    // Held for the whole patience: no automatic save waits for them again until they are free.
    std::set<std::filesystem::path> waited_for{};
    // As the game stood after loading, to see at the end whether anything was played or ordered (nothing_played).
    std::shared_ptr<const save::SaveFile> loaded_game{};
    std::shared_ptr<const save::Sidecar> loaded_settings{};
    std::filesystem::path loaded_from{};
    std::string declined{};  // the player said NO to this further state; remembered when he plays on
};

}  // namespace openmoo2::app
