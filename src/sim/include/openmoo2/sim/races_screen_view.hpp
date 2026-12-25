// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the diplomacy screen ("race relations", the RACES button of the map) shows (docs/re/diplomacy-screen.md): one
// panel per listed empire (the ones the viewer has met, then the eliminated ones; seven on a page) with the facts of
// its treaties, its mood, the viewer's spies at it and the ignore mark, plus the viewer's own spy values. Plain
// records with the original's field meanings; the save layer fills them. Read-only.
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/sim/galaxy.hpp"

namespace openmoo2::sim {

inline constexpr std::size_t kRacePanels = 7;  // the screen shows seven other empires at once

// One listed empire.
struct RaceRow {
    std::uint8_t empire = 0;
    std::uint8_t race = 0;           // 0..13: the portrait is picture 32 + race
    std::uint8_t colour = 0;         // 0..12: the empire's colour (the portrait frame)
    bool eliminated = false;         // listed although gone: no treaty lines, a cross over the portrait
    bool contact = false;            // the viewer has met it now
    std::string leader{};            // the empire's leader name, printed under the portrait
    std::int8_t attitude = 0;        // the viewer's record: how the empire feels, -100..100 (the colour slider)
    std::uint8_t treaty = 0;         // 0 none, 1 pact, 2 alliance, 3 peace, 4 limited war, 5 war, 6 total war
    bool trade = false;              // trade treaty
    std::int16_t trade_bc = 0;       // the BC per turn printed with it
    bool research = false;           // research treaty
    std::int16_t research_rp = 0;    // the RP per turn printed with it (negative: the viewer pays)
    std::int16_t tribute_paid = 0;   // the viewer's tribute arrangement with it (non-zero: the viewer pays)
    std::int16_t tribute_taken = 0;  // its tribute arrangement with the viewer (non-zero: the viewer receives)
    std::uint8_t spies = 0;          // the viewer's spies at it (0..63)
    std::uint8_t spy_mode = 0;       // 0 espionage, 1 sabotage, 2 hide
    bool ignored = false;            // the IGNORE mark
};

// Everything the RACES screen shows.
struct RacesView {
    PlayerId viewer = 0;
    std::uint8_t viewer_race = 0;
    std::vector<RaceRow> rows{};  // in empire order; more than kRacePanels only in a game for more than 8
    std::int16_t spy_attack = 0;  // the viewer's spy values (the bottom right line), points of a roll of 1 to 100
    std::int16_t spy_defence = 0;
    std::uint8_t spies_home = 0;  // the viewer's spies that are at no empire (0..63)
    std::uint8_t difficulty = 0;
    bool sees_all = false;  // the viewer's lore skill: every empire is listed, met or not
    friend bool operator==(const RacesView&, const RacesView&) = default;
};

}  // namespace openmoo2::sim
