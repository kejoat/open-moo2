#pragma once
// Galaxy records of the simulation state (ADR 0005: plain records with the original's fields and capacities; layout
// and meaning: docs/re/formats/save.md). Only what the read-only galaxy map needs so far (#61); the save layer fills
// them (save/game_state.hpp). No I/O here.
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace openmoo2::sim {

inline constexpr std::size_t kMaxStars = 72;   // star table slots of the original
inline constexpr std::size_t kMaxNebulae = 4;  // nebula slots of the original
inline constexpr std::uint8_t kNebulaKinds = 12;

// Spectral class as the original stores it (star +0x16). Black holes are stars of class 6.
enum class StarClass : std::uint8_t { blue = 0, white = 1, yellow = 2, orange = 3, red = 4, brown = 5, black_hole = 6 };
inline constexpr std::uint8_t kStarClasses = 7;
inline constexpr std::uint8_t kStarSizes = 3;  // star +0x13: 0 large, 1 medium, 2 small

inline constexpr std::uint8_t kNoOwner = 0xFF;
inline constexpr std::size_t kMaxPlayers = 8;

struct Star {
    std::string name{};
    std::uint16_t x = 0;  // galaxy coordinates (30 units per parsec)
    std::uint16_t y = 0;
    std::uint8_t size = 0;
    StarClass spectral = StarClass::blue;
    std::uint8_t owner = kNoOwner;  // star +0x14 as saved; the original recomputes it for the viewer (sim/player_view)
    std::uint8_t explored_by = 0;   // star +0x33: bit n set = empire n has explored the star
    std::array<std::uint8_t, kMaxPlayers> colonies{};  // colonies of empire n at the star (from the colony table)
};

// A nebula: picture kind 0..11, placed with its top-left corner at (x, y) in galaxy coordinates.
struct Nebula {
    std::uint16_t x = 0;
    std::uint16_t y = 0;
    std::uint8_t kind = 0;
};

struct Galaxy {
    std::uint16_t width = 0;   // extent in galaxy coordinates (the original's map size: 506 x 400 for 20 stars,
    std::uint16_t height = 0;  // 759 x 600 for 36, 1012 x 800 for 54, 1518 x 1200 for 72)
    std::vector<Star> stars{};
    std::vector<Nebula> nebulae{};
};

using PlayerId = std::uint16_t;

// What the galaxy map needs of an empire: its colour number (0..7, the text colours of its star names) and the
// empires it has met (player +0x584 + n; an empire always knows itself).
struct Empire {
    std::uint8_t colour = 0;
    std::uint8_t known = 0;  // bit n set = knows empire n
};

struct GameState {
    Galaxy galaxy{};
    std::vector<Empire> empires{};   // by empire index
    std::uint16_t stardate_x10 = 0;  // 35000 = stardate 3500.0
    PlayerId current_player = 0;     // the player whose turn it is (the human in single-player games)
};

}  // namespace openmoo2::sim
