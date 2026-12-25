// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The save files the session wrote or loaded for the running game, with their content (#580). While a file and its
// sidecar hold exactly these bytes, the program knows whose game it is and does not take it apart before writing over
// it (keep_other_game, save_slots.hpp).
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/save/save_with_sidecar.hpp"

namespace openmoo2::app {

// What stays the same from the first turn of a game to its last: where the stars stand and who its empires are.
struct GameIdentity {
    std::vector<std::pair<std::uint16_t, std::uint16_t>> stars{};
    std::vector<std::pair<std::string, std::string>> empires{};  // ruler's and race's name
    friend bool operator==(const GameIdentity&, const GameIdentity&) = default;
};

struct OwnFile {
    save::SaveContent content{};  // the bytes of the file and of its sidecar
    GameIdentity game{};          // the game they hold
    std::uint16_t stardate = 0;   // and its date, x 10
};

struct OwnFiles {
    std::map<std::filesystem::path, OwnFile> files{};
    std::uint32_t full_checks = 0;   // old files taken apart to see whose game they hold
    std::filesystem::path unkept{};  // holds another game of which no backup could be made, so it was not written over
};

}  // namespace openmoo2::app
