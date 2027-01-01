// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Galaxy records of the simulation state (ADR 0005: plain records with the original's fields and capacities; layout
// and meaning: docs/re/formats/save.md). Only what the read-only galaxy map needs so far (#61); the save layer fills
// them (save/game_state.hpp). No I/O here.
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {

inline constexpr std::size_t kMaxStars = 72;   // star table slots of the original
inline constexpr std::size_t kMaxNebulae = 4;  // nebula slots of the original
inline constexpr std::uint8_t kNebulaKinds = 12;

// Spectral class as the original stores it (star +0x16). Black holes are stars of class 6.
enum class StarClass : std::uint8_t { blue = 0, white = 1, yellow = 2, orange = 3, red = 4, brown = 5, black_hole = 6 };
inline constexpr std::uint8_t kStarClasses = 7;
inline constexpr std::uint8_t kStarSizes = 3;  // star +0x13: 0 large, 1 medium, 2 small

inline constexpr std::uint8_t kNoOwner = 0xFF;

// One star of the map.
struct Star {
    std::string name{};
    std::uint16_t x = 0;  // galaxy coordinates (30 units per parsec)
    std::uint16_t y = 0;
    std::uint8_t size = 0;
    StarClass spectral = StarClass::blue;
    std::uint8_t owner = kNoOwner;  // star +0x14 as saved; the original recomputes it for the viewer (sim/player_view)
    EmpireMask explored_by = 0;     // star +0x33: bit n set = empire n has explored the star
    std::uint8_t wormhole = 0xFF;   // star +0x29: the star at the other end of a wormhole, 0xFF = none
    PerEmpire<std::uint8_t> colonies{};  // colonies of empire n at the star (from the colony table)
    // Star +0x54: the star where empire n's new ships of this star go, 0xFFFF (or no star's number) = they stay.
    PerEmpire<std::uint16_t> relocation{};
    bool outposts_only = false;          // every colony at the star is an outpost (and there is one)
    PerEmpire<std::uint8_t> outposts{};  // of `colonies`, those that are outposts
    // Star +0x67 + n: the empire to which empire n has promised the star (docs/re/diplomacy-actions.md), none = no
    // empire.
    PerEmpire<std::uint8_t> promised_to = for_each_empire(kNoOwner);
    EmpireMask gate_first_empires = 0;   // star +0x3F: bit n = empire n has the first kind of gate there
    EmpireMask gate_second_empires = 0;  // star +0x40: the same for the second kind
};

// A nebula: picture kind 0..11, placed with its top-left corner at (x, y) in galaxy coordinates.
struct Nebula {
    std::uint16_t x = 0;
    std::uint16_t y = 0;
    std::uint8_t kind = 0;
};

// The map: stars and size.
struct Galaxy {
    std::uint16_t width = 0;   // extent in galaxy coordinates (the original's map size: 506 x 400 for 20 stars,
    std::uint16_t height = 0;  // 759 x 600 for 36, 1012 x 800 for 54, 1518 x 1200 for 72)
    std::vector<Star> stars{};
    std::vector<Nebula> nebulae{};
};

// Has the galaxy the wide shape of a Remake game (`opt.galaxy.shape_*`, #432)? The original's maps are 1.27 times as
// wide as high, the wide ones 1.80, 2.54 and 2.87 times (#1683), those made until 2026-12-27 1.82, 2.48 and 3.87 times
// (#1083).
[[nodiscard]] constexpr bool wide_galaxy(std::int32_t width, std::int32_t height) noexcept {
    return width * 10 > height * 15;
}

using PlayerId = std::uint16_t;

// What the galaxy map needs of an empire: its colour number (0..7, the text colours of its star names), the
// empires it has met (player +0x584 + n; an empire always knows itself) and what decides which foreign fleets it sees
// (docs/re/galaxy-map.md "Fleets").
struct Empire {
    std::uint8_t colour = 0;
    EmpireMask known = 0;  // bit n set = knows empire n
    // The three scanner state bytes (player +0x1CC, +0x18B, +0x1B7): the value 3 raises the base scan range of
    // 2 parsecs to 4, 6 and 9 (the last one that is 3 wins).
    std::array<std::uint8_t, 3> scanner_state{};
    bool racial_stealth = false;  // player +0x8BB == 1: the empire's ships carry a stealth value of 500
    bool all_seeing = false;      // player +0x8BA != 0: the viewer sees every fleet
    bool galactic_lore =
        false;  // player +0xE75 != 0: set by hiring an officer with one of the two skills of leaders.md
    std::uint16_t fuel_range = 0;  // player +0x324: how far its ships can go from a colony, in parsecs
    EmpireMask allies = 0;         // bit n set = allied with empire n (player +0x627 + n is 2)

    // The pick or the lore officer (sees_all.hpp); only the fleet detection asks for the pick alone.
    [[nodiscard]] constexpr bool sees_everything() const noexcept { return all_seeing || galactic_lore; }
};

inline constexpr std::size_t kSpecialBytes = 5;  // ship special bit fields (installed, damaged): bit n = special n

// A ship that is in orbit (mode 0), in transit (1) or ordered to move (2); other modes (free slots, queued ships)
// are not kept, except those that are `gone`. docs/re/formats/save.md "Ship record".
struct Ship {
    std::uint8_t owner = 0;
    std::uint8_t mode = 0;
    // Star number while in orbit; 500 + destination star in transit; 1000 + destination star when ordered to move.
    std::uint16_t star_or_trip = 0;
    std::uint16_t x = 0;  // galaxy coordinates
    std::uint16_t y = 0;
    std::uint8_t trip_turns_left = 0;  // turns until arrival while in transit (ship +0x6D)
    // Between two stars, and its owner, one of several people at the computer, can still give it another goal.
    bool open_goal = false;
    // Its owner, one of several people at the computer, has scrapped or unloaded it in this turn: only the others see
    // it, where they do not see each other's orders (ViewOptions::orders_of_others_hidden, #1617).
    bool gone = false;
    std::uint8_t hull = 0;     // hull class
    std::uint8_t kind = 0;     // ship +0x11: 0 ordinary, 1 colony ship, 2 transport, 4 outpost
    std::string name{};        // ship name (monster fleets are labelled with it)
    std::uint8_t parsecs = 0;  // a turn, of the design: 0 = it stands still (decides how monsters are seen)
    bool raids = false;        // of a raid of a campaign (#2928): seen by whoever has explored its star, too
    std::array<std::uint8_t, kSpecialBytes> specials{};  // installed (ship +0x17)
    std::array<std::uint8_t, kSpecialBytes> damaged{};   // damaged (ship +0x76)
    std::uint16_t slot = 0xFFFF;                         // its place in the ship table of the game
};

// How many ships of one owner are at one position (modes 0..2), by kind: the fleet tooltip of the star system popup
// (docs/re/star-system-popup.md "Hover texts").
struct FleetCounts {
    std::array<std::uint16_t, 6> by_hull{};  // ordinary ships by hull class (classes above 5 count as 5)
    std::uint16_t colony_ships = 0;          // ship kind 1
    std::uint16_t outpost_ships = 0;         // ship kind 4
    std::uint16_t transports = 0;            // ship kind 2
    friend bool operator==(const FleetCounts&, const FleetCounts&) = default;
};

// A colony as the scanner rule needs it: where it is and which of the range buildings it has.
struct ColonySite {
    std::uint8_t owner = 0;
    std::uint16_t star = 0;
    std::uint8_t range_bonus = 0;  // sum of the range of its buildings (ids 40, 8 and 41 add 2, 4 and 6)
    bool outpost = false;          // colony byte +6 is set (the star-system popup draws these smaller)
};

// What the map screens read of a game.
struct GameState {
    Galaxy galaxy{};
    std::vector<Empire> empires{};       // by empire index
    EmpireLayout layout{};               // the meaning of the ships' owner codes
    std::vector<Ship> ships{};           // in ship table order (slots in mode 0, 1 or 2)
    std::vector<ColonySite> colonies{};  // colonies in colony table order
    std::uint32_t stardate_x10 = 0;      // 35000 = stardate 3500.0
    PlayerId current_player = 0;         // the player whose turn it is (the human in single-player games)
    bool hyperspace_flux = false;        // the event that stops the ships is running
};

}  // namespace openmoo2::sim
