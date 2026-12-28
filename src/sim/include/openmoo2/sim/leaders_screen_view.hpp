// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the leaders screen shows (docs/re/leaders-screen.md): the viewer's ship officers and colony leaders (the first
// four of each kind in record order whose employer is the viewer and that are hired or offered), with the facts of
// their panels, plus the stars of the small star map and the star line of the colony page. Plain records with the
// original's field meanings; the save layer fills them (after an order of the visit it fills them again).
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/sim/colony_view.hpp"
#include "openmoo2/sim/fleets_view.hpp"
#include "openmoo2/sim/galaxy.hpp"
#include "openmoo2/sim/planets_list_view.hpp"

namespace openmoo2::sim {

inline constexpr std::size_t kLeaderPanels = 4;  // the screen lists at most four leaders of the shown kind
inline constexpr std::int16_t kNoLeaderStar = -1;

// One skill line of a panel: the index into the skill table (leaders.skill) and the value the screen prints.
struct LeaderSkillLine {
    std::uint8_t skill = 0;
    std::int32_t value = 0;
    friend bool operator==(const LeaderSkillLine&, const LeaderSkillLine&) = default;
};

// What a leader brings along when hired now (#704): the technologies of the record without those the empire can never
// have, and the government that leader 0x2F brings instead.
struct LeaderGift {
    std::uint8_t tech = 0;
    bool known = false;  // the empire has it already: nothing is gained
    friend bool operator==(const LeaderGift&, const LeaderGift&) = default;
};
struct LeaderGifts {
    std::vector<LeaderGift> techs{};
    std::optional<std::uint8_t> government{};
    [[nodiscard]] bool empty() const noexcept { return techs.empty() && !government; }
    friend bool operator==(const LeaderGifts&, const LeaderGifts&) = default;
};

// One listed leader.
struct LeaderRow {
    std::uint8_t record = 0;  // leader record number 0..66
    std::uint8_t status = 0;  // 0 hired and idle (the officer pool), 1 at work, 2 on the move on the screen, 4 offered
    std::int8_t timer = 0;    // record byte +0x37: turns of the offer's age, or turns left on the way
    std::uint8_t level = 0;   // 0..5
    std::int32_t cost = 0;    // hire cost in BC
    std::int32_t upkeep = 0;  // BC per turn
    std::string name{};       // the record's name text
    std::string title{};      // the record's title text, may be empty (printed after the name in questions)
    std::string place{};      // status 1: the ship's or the star's name
    std::int16_t place_index = -1;  // status 1: the ship slot or the star
    std::string refit_at{};         // the star where the officer's ship is being refitted, empty otherwise
    // Turns to every post: by star for a colony leader, by ship slot for a ship officer (0 = there at once).
    std::vector<std::int8_t> travel{};
    std::vector<LeaderSkillLine> skills{};  // in the printing order: the kind's own skills first, then the common ones
    LeaderGifts gifts{};                    // of a leader on offer; only the Remake shows them on the screen
    bool no_place = false;                  // on offer and all places taken: a game with a mod's numbers (#2117)
};

// The colony leader at a star (the star line of the colony page) and the star map entry of the star.
struct LeadersStar {
    PlanetsMapStar map{};
    std::string leader{};         // the viewer's colony leader at the star (its record's name), empty none
    std::int32_t leader_eta = 0;  // turns until it arrives (0 = there)
};

// The leader that offers to join after a turn, for the hire popup.
struct LeaderOfferView {
    LeaderRow row{};
    std::size_t kind = 0;                      // 0 ship officer, 1 colony leader
    std::int32_t treasury = 0;                 // BC
    std::vector<std::uint8_t> gifts{};         // technology numbers of the record the leader brings along
    std::optional<std::uint8_t> government{};  // the next government the leader brings along (record 0x2F only)
};

// The data of the leaders screen.
struct LeadersView {
    PlayerId viewer = 0;
    std::array<std::vector<LeaderRow>, 2> rows{};  // 0 ship officers, 1 colony leaders
    // Every leader record of the viewer, listed or not (a fifth one moves up when one of the first four leaves).
    std::vector<std::uint8_t> records{};
    std::int32_t treasury = 0;                  // BC
    std::array<bool, 2> offer_waiting{};        // a leader of the kind is offered: HIRE is available
    std::int16_t capital_star = kNoLeaderStar;  // the star the colony page opens on (the capital's)
    std::vector<LeadersStar> stars{};
    // The system displays of the colony page: one per star the viewer has a colony at, and the capital's star.
    std::vector<StarSystemView> systems{};
    // Star table index per star of `stars`: true when the viewer has a colony there (the map click shows only those).
    std::vector<bool> has_colony{};
    // The ship page: the fleet icons of the small map and the ships of each (the same view as the fleets screen's).
    FleetsView fleets{};
    std::int32_t map_scale = 15;
};

}  // namespace openmoo2::sim
