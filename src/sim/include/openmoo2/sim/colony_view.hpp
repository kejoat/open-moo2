// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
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
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/galaxy.hpp"

namespace openmoo2::sim {

inline constexpr std::uint16_t kNoColony = 0xFFFF;
inline constexpr std::size_t kOrbitSlots = 5;
inline constexpr std::size_t kMaxColonyPops = 42;  // the save's pop record area (+0x0C .. +0xB3)
inline constexpr std::size_t kProductionKinds = 4;
inline constexpr std::uint8_t kJobCount = 3;    // farmer, worker, scientist
inline constexpr std::uint8_t kRaceCount = 13;  // pictures per race are indexed race * 13 + n

// The special inhabitants: natives farm only, androids keep the job they were built for.
enum class PopKind : std::uint8_t { ordinary, native, android };

// One inhabitant. `race` is the race of the owning empire of that pop (picture choice), `job` 0 farmer, 1 worker, 2
// scientist.
struct PopSight {
    std::uint8_t race = 0;
    std::uint8_t job = 0;
    bool employed = true;     // an unemployed pop is not shown in a row and changes the panel frame
    bool conquered = false;   // shown with the conquered-pop picture
    std::uint8_t empire = 0;  // the pop's empire number (0 .. 9)
    PopKind kind = PopKind::ordinary;
};

// One production readout as the colony record keeps it (the icon row is worked out from these,
// docs/re/colony-screen.md).
struct ProductionRow {
    std::uint16_t total = 0;  // gross output of the kind
    std::uint8_t spent = 0;   // upkeep byte of the kind (food eaten, industry upkeep, BC upkeep)
    std::int16_t net = 0;     // signed: <= 0 = left over after the upkeep (minus its size), > 0 = food shipped in
};

// The data of the colony screen.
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
    // Taken off the industry before production[1].total was stored, as the pollution (Economy::replicators and
    // Economy::industry_to_tax): the tooltip adds them up again (#1701).
    std::uint8_t replicated = 0;           // colony +0x114: food made from industry
    std::int32_t replicator_industry = 0;  // industry for one food of it (economy.building_replicator)
    std::int16_t industry_taxed = 0;       // colony +0x127: industry the tax rate turned into money
    // Nothing is made here, and the record keeps the pollution of the turn before: a blackout at the star, or nobody
    // lives here.
    bool at_rest = false;
    // fix.popup.colony_numbers: the icon rows are split by the whole net value; off, by its low byte as in 1.31
    // (#2254).
    bool whole_net = false;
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
    // Planet info (hover box, docs/re/star-system-popup.md "Hover").
    std::uint8_t gravity = 1;         // 0 low, 1 normal, 2 heavy
    std::uint8_t richness = 0;        // 0 ultra poor .. 4 ultra rich
    std::uint8_t special = 0;         // planet special byte (0 none, 11 hidden in the box)
    std::uint8_t population = 0;      // colony pops (colony byte +10)
    std::uint8_t max_population = 0;  // base rule (size x climate); fill_viewer_populations: the viewer's
    std::string owner_race{};         // race name of the colony's owner
    // Ids of the colony's special buildings, in the fixed order the hover box lists them (kSpecialBuildingOrder).
    std::vector<std::uint8_t> special_buildings{};
};

// The building ids the star system hover box lists (when the colony has them), in this order.
inline constexpr std::array<std::uint8_t, 7> kSpecialBuildingOrder{41, 40, 8, 26, 27, 42, 47};

// Maximum population of a planet by the base rule: (min(100, climate percent) x size base + 50) / 100, the climate
// percents 25 x6, 40, 60, 80, 100 for toxic .. gaia and the size bases 5 .. 25 (docs/re/rule-tables.md). Trait and
// technology bonuses are not included.
[[nodiscard]] constexpr std::uint8_t base_max_population(std::uint8_t planet_type, std::uint8_t size) noexcept {
    constexpr std::uint8_t kPercent[10] = {25, 25, 25, 25, 25, 25, 40, 60, 80, 100};
    const unsigned percent = kPercent[planet_type < 10 ? planet_type : 9];
    const unsigned base = 5U + 5U * (size < 5 ? size : 4U);
    return static_cast<std::uint8_t>((percent * base + 50U) / 100U);
}

// One fleet of the bottom strip: the original shows one icon per empire (or monster owner) with a fleet in orbit.
struct SystemFleet {
    std::uint8_t owner = 0;    // 0..14: the strip slot
    std::uint8_t picture = 0;  // icon picture number (docs/re/galaxy-map.md "Pictures"): BUFFER0 entry 273 + picture
    FleetCounts counts{};      // the tooltip's ship counts
    std::string head_name{};   // first ship's name: the tooltip of a monster fleet (owner 8 and up)
};

// The data of the star system popup.
struct StarSystemView {
    std::uint16_t star = 0;
    std::string name{};
    std::uint8_t star_class = 0;     // spectral class 0..6 (sun picture, description text)
    bool explored = false;           // the viewer explored the star: the planets are shown, else a description
    bool monster_guard = false;      // an explored black hole with a guard: the panel of the guard is shown instead
    bool owner_known = false;        // the viewer has met an empire that owns a colony here: the name is shown
    std::uint32_t stardate_x10 = 0;  // orbit angles depend on it
    std::array<SystemSlot, kOrbitSlots> slots{};
    // Fleets the viewer sees orbiting the star, in the galaxy map's fleet list order (fill_system_fleets).
    std::vector<SystemFleet> fleets{};
    // The viewer sees what is built on colonies only with a colony or a ship at the star, or as an all_seeing player.
    bool all_seeing = false;
    PlayerId viewer = 0;
    bool gate_first = false;   // star byte +0x3F: first gate icon (picture 33)
    bool gate_second = false;  // star byte +0x40: second gate icon (picture 21)
    // Hover texts (docs/re/star-system-popup.md "Hover texts"): the star bytes +0x3F / +0x40 hold one bit per empire
    // (the owners the gate tooltips name); the empire records give the names and the colour of the text.
    EmpireMask gate_first_empires = 0;
    EmpireMask gate_second_empires = 0;
    std::uint8_t viewer_colour = 0;      // empire colour number of the viewer (the gate tooltips' text colour)
    std::vector<std::string> leaders{};  // by empire: leader name
    std::vector<std::string> races{};    // by empire: race name
    // The star's wormhole (star byte +0x29, 0xFF none): the line at the bottom right of the system display names the
    // other end when the viewer explored it (docs/re/star-system-popup.md "Star special line").
    bool wormhole = false;
    bool wormhole_end_explored = false;
    std::string wormhole_end_name{};
};

// Whether the viewer sees the special buildings of the colonies at the star: with a colony or a visible fleet of his
// own there, or as an all-seeing player. Needs the fleets of the view (fill_system_fleets).
[[nodiscard]] constexpr bool sees_buildings(const StarSystemView& view) noexcept {
    for (const SystemSlot& slot : view.slots) {
        if (slot.present && slot.own) {
            return true;
        }
    }
    for (const SystemFleet& fleet : view.fleets) {
        if (fleet.owner == view.viewer) {
            return true;
        }
    }
    return view.all_seeing;
}

}  // namespace openmoo2::sim
