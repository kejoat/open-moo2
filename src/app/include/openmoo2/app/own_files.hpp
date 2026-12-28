// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The save files the session wrote or loaded for the running game, with the size and the SHA-256 of their content
// (#580). While a file and its sidecar hold exactly these bytes, the program knows whose game it is and does not take
// it apart before writing over it (Keeping, kept_games.hpp).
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

#include "openmoo2/core/sha256.hpp"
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

// When a save was written, as far as its file tells it. The one rule for all that asks which of two saves is the newer
// one: docs/design/kept-games.md "Which one is newer". No time of a file is ever changed for it (#1853).
struct WrittenAt {
    // `ahead`: a time that has not come yet; `behind`: from before there was a save of the Remake. A clock was wrong.
    enum class Clock : std::uint8_t { right, ahead, behind };
    std::filesystem::file_time_type time{};
    Clock clock = Clock::right;
};

// How far a game is: in a campaign the maps behind the player and the attempt at this one come first.
struct GameProgress {
    std::int64_t maps = 0;
    std::int64_t attempt = 0;
    std::uint32_t stardate = 0;  // x 10
    bool in_turn = false;        // a turn waits in the middle (#439): further than the same date without it
    int date_shift = 0;          // only for the words: what the map adds to the date; the same map has the same
    friend auto operator<=>(const GameProgress&, const GameProgress&) = default;
};

// What tells one content of a file from every other: the bytes themselves would stay in memory once for each file, and
// a save of a long game has many megabytes (#1954).
struct ContentMark {
    std::uint64_t size = 0;
    Sha256Digest digest{};
    bool own_sum = false;  // the digest is the one a Remake save ends with: about everything before it
    friend bool operator==(const ContentMark&, const ContentMark&) = default;
};
struct OwnFile {
    ContentMark save{};
    std::optional<ContentMark> sidecar{};
    GameIdentity game{};  // the game they hold
    GameProgress progress{};
};

// Why a file was not written over (Keeping::make_way).
struct InTheWay {
    enum class Why : std::uint8_t {
        nothing,  // it may be written over
        held,     // it or its sidecar cannot be read now: another program has it for itself
        no_copy,  // what stands there cannot be kept: no room, no right to write
    };
    Why why = Why::nothing;
    std::filesystem::path file{};
    bool same_game = false;      // a further state of the running game
    std::string ruler{};         // of the game there, UTF-8; empty = no save
    std::uint32_t stardate = 0;  // of the state there, x 10
    int date_shift = 0;          // GameProgress::date_shift
};

struct OwnFiles {
    std::map<std::filesystem::path, OwnFile> files{};
    std::uint32_t full_checks = 0;  // old files taken apart to see whose game they hold
    InTheWay in_the_way{};          // of the last writing
    bool second_place = false;      // the last automatic save went there, slot 10 was not free (kClosedSaveName)
    // When the state the running game was loaded from was written. What the session finds of this game, did not write
    // itself and is not surely older is another way of it (kept-games.md "Two ways of one game").
    std::optional<WrittenAt> loaded_at{};
    // Held for the whole patience: no automatic save waits for them again until they are free.
    std::set<std::filesystem::path> waited_for{};
    // As the game stood after loading, to see at the end whether anything was played or ordered (nothing_played).
    std::shared_ptr<const save::SaveFile> loaded_game{};
    std::shared_ptr<const save::Sidecar> loaded_settings{};  // of its recording only the digest (settings_mark)
    std::filesystem::path loaded_from{};
    // The game after screens that were only looked at since (note_look), and how many lines its journal had then.
    std::shared_ptr<const save::SaveFile> looked_at{};
    std::size_t looked_journal = 0;
    // The save that is loaded next (#1605): as long as it stands here nothing is written over it and it never goes.
    std::filesystem::path spared{};
    std::string declined{};  // what he has answered at Continue (no_to); remembered when he plays on
};

}  // namespace openmoo2::app
