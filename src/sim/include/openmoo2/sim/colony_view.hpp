#pragma once
// What one player sees of a colony and of the planets of a star (ADR 0005: the UI reads views, never the raw state).
// Plain records with the original's field meanings (docs/re/colony-screen.md, docs/re/formats/save.md); the save layer
// fills them. Read-only: nothing here changes the game.
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/sim/building_rules.hpp"
#include "openmoo2/sim/galaxy.hpp"

namespace openmoo2::sim {

inline constexpr std::uint16_t kNoColony = 0xFFFF;
inline constexpr std::size_t kOrbitSlots = 5;
inline constexpr std::size_t kMaxColonyPops = 42;  // the save's pop record area (+0x0C .. +0xB3)
inline constexpr std::size_t kProductionKinds = 4;
inline constexpr std::uint8_t kJobCount = 3;    // farmer, worker, scientist
inline constexpr std::uint8_t kRaceCount = 13;  // pictures per race are indexed race * 13 + n

// One inhabitant. `race` is the race of the owning empire of that pop (picture choice), `job` 0 farmer, 1 worker, 2
// scientist.
struct PopSight {
    std::uint8_t race = 0;
    std::uint8_t job = 0;
    bool employed = true;    // an unemployed pop is not shown in a row and changes the panel frame
    bool conquered = false;  // shown with the conquered-pop picture
};

// One production readout as the colony record keeps it (the icon row is worked out from these,
// docs/re/colony-screen.md).
struct ProductionRow {
    std::uint16_t total = 0;  // gross output of the kind
    std::uint8_t spent = 0;   // upkeep byte of the kind (food eaten, industry upkeep, BC upkeep)
    std::int16_t net = 0;     // signed: <= 0 = left over after the upkeep (minus its size), > 0 = food shipped in
};

struct ColonyView {
    PlayerId viewer = 0;
    std::uint16_t colony = 0;  // colony index: also the seed of the screen's decoration
    PlayerId owner = 0;
    std::uint8_t star = 0;
    std::uint8_t orbit = 0;
    std::uint8_t planet_type = 0;  // 0..9: picks the backdrop
    std::uint8_t scenery = 0;      // 0..2
    std::uint8_t population = 0;
    std::uint8_t owner_race = 0;
    std::uint8_t government = 0;
    bool officer_assigned = false;  // a leader is assigned to the star (the LEADERS button is hidden then)
    std::array<bool, kBuildingFlagCount> buildings{};  // flag per building id 0..48
    std::vector<PopSight> pops{};
    // Indexed by kind: 0 food, 1 industry, 2 research, 3 BC.
    std::array<ProductionRow, kProductionKinds> production{};
    std::int16_t pollution = 0;  // colony +0x08: shown as pollution icons at the end of the industry row
};

// One orbit slot of a star as the star system popup lists it (docs/re/star-system-popup.md).
struct SystemSlot {
    bool present = false;          // a planet circles in this orbit
    std::uint8_t planet_type = 0;  // climate 0..9 (the colony's effective type for a colony that is not an outpost)
    std::uint8_t kind = 3;         // 1 asteroid field, 2 gas giant, 3 planet
    std::uint8_t size = 0;         // 0 tiny .. 4 huge
    std::uint16_t colony = kNoColony;
    PlayerId owner = 0;
    std::uint8_t owner_colour = 0;  // empire colour 0..7 of the owner (markers)
    bool own = false;               // a colony of the viewer: its icon opens the colony screen
    bool outpost = false;           // the colony is an outpost (colony byte +6 non-zero): a different marker
};

struct StarSystemView {
    std::uint16_t star = 0;
    std::string name{};
    std::uint8_t star_class = 0;     // spectral class 0..6 (sun picture, description text)
    bool explored = false;           // the viewer explored the star: the planets are shown, else a description
    bool owner_known = false;        // the viewer has met an empire that owns a colony here: the name is shown
    std::uint32_t stardate_x10 = 0;  // orbit angles depend on it
    std::array<SystemSlot, kOrbitSlots> slots{};
};

}  // namespace openmoo2::sim
