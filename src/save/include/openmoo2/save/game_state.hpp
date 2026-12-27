// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// From a parsed save to the simulation records (ADR 0005, 0007), plus the named fields of the galaxy block after the
// ship table (spec: docs/re/formats/save.md, section "Galaxy block after the ship table", read statically from the
// original's load routine and checked against real saves, #61). Only reads: SaveFile keeps every byte, so writing a
// save back stays byte-identical.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/galaxy.hpp"
#include "openmoo2/sim/sees_all.hpp"

namespace openmoo2::save {

// File offsets of the galaxy block (inside SaveFile::tail, which starts at kTailOffset).
inline constexpr std::size_t kFleetPanelWidthOffset = 0x31B8A;   // u16, of the fleet panel shown last (box 2 of 5)
inline constexpr std::size_t kCurrentPlayerOffset = 0x31BE2;     // u16
inline constexpr std::size_t kWholeGalaxyScaleOffset = 0x31BE4;  // u16
inline constexpr std::size_t kZoomCapOffset = 0x31BE6;           // s16
inline constexpr std::size_t kGalaxyWidthOffset = 0x31BE9;       // u16
inline constexpr std::size_t kGalaxyHeightOffset = 0x31BEB;      // u16
inline constexpr std::size_t kNebulaOffset = 0x31BEF;            // 4 records of 5 bytes: u16 x, u16 y, u8 kind
inline constexpr std::size_t kNebulaRecordSize = 5;
inline constexpr std::size_t kNebulaCountOffset = 0x31C03;  // u8
inline constexpr std::size_t kViewScaleOffset = 0x32892;    // u16, then s16 x, s16 y of the last map view
inline constexpr std::size_t kGalaxyBlockEnd = 0x32898;     // a save must reach this offset

// Fields inside the records that the galaxy map's star names use (docs/re/galaxy-map.md, verified 2026-12-15).
inline constexpr std::size_t kStarExploredOffset = 0x33;    // star: bit n = empire n explored it
inline constexpr std::size_t kStarPromisedToOffset = 0x67;  // star, 8 bytes: the empire to which empire n promised it
inline constexpr std::size_t kPlayerKnownOffset = 0x584;    // player: byte n non-zero = knows empire n
inline constexpr std::size_t kPlayerColourOffset = 0x26;    // player: colour number 0..7 (race block +0x11)

// Fields the galaxy map's fleet icons use (docs/re/galaxy-map.md "Fleets", verified 2026-12-15, issue #108).
inline constexpr std::size_t kPlayerScannerStateOffsets[3] = {0x1CC, 0x18B, 0x1B7};  // value 3 = range 4, 6, 9
inline constexpr std::size_t kPlayerRacialStealthOffset = 0x8BB;                     // 1 = stealth value 500
inline constexpr std::size_t kPlayerAllSeeingOffset = sim::kSeesAllPickByte;         // non-zero = sees every fleet
inline constexpr std::size_t kColonyBuildingOffset = 0x136;                          // + building id, non-zero = built
inline constexpr std::size_t kShipHullOffset = 0x10;
inline constexpr std::size_t kShipKindOffset = 0x11;      // 0 ordinary, 1 colony ship, 2 transport, 4 outpost ship
inline constexpr std::size_t kShipParsecsOffset = 0x14;   // parsecs a turn, 0 = it does not move
inline constexpr std::size_t kShipSpecialsOffset = 0x17;  // 5 bytes, installed specials
inline constexpr std::size_t kShipDamagedSpecialsOffset = 0x76;  // 5 bytes, damaged specials

// Map size and nebulae of the block behind the stars.
struct NebulaRecord {
    std::uint16_t x = 0;
    std::uint16_t y = 0;
    std::uint8_t kind = 0;
};

struct GalaxyBlock {
    std::uint16_t current_player = 0;
    // Galaxy map scale in tenths: on-screen pixels = galaxy units * 10 / scale. The largest scale shows the whole
    // galaxy (10, 15, 20, 30 for 20, 36, 54, 72 stars); the zoom cap is the largest star sprite step (0..3).
    std::uint16_t whole_galaxy_scale = 0;
    std::int16_t zoom_cap = 0;
    std::uint16_t galaxy_width = 0;
    std::uint16_t galaxy_height = 0;
    std::array<NebulaRecord, sim::kMaxNebulae> nebulae{};
    std::uint8_t nebula_count = 0;
    // The map view at the time of saving. Not used when a save is loaded: the original then shows the whole galaxy
    // (scale = whole_galaxy_scale, view 0,0; verified 2026-12-13 by reloading a zoomed save).
    std::uint16_t view_scale = 0;
    std::int16_t view_x = 0;
    std::int16_t view_y = 0;
};

// What a small map adds to every position so that a wide galaxy (#432) stands in the middle of its box, which has the
// shape of the original's galaxies; (0, 0) for every other galaxy.
struct MapShift {
    std::int16_t x = 0;
    std::int16_t y = 0;
};
[[nodiscard]] MapShift small_map_shift(const GalaxyBlock& block) noexcept;

// Fails (too_short) when the file ends before the block, (count_out_of_range, "value V outside A..B" with the offset)
// for a map scale other than 10/15/20/30 (with more star slots than the original: outside 10..65), a zoom cap outside
// 0..3, a galaxy size outside 1..1518 x 1..1200, a nebula count above 4.
[[nodiscard]] Expected<GalaxyBlock, SaveError> read_galaxy_block(const SaveFile& save,
                                                                 std::string_view name = "<save>");

// Sets the saved map view to the whole galaxy, as the original has it after it loaded a file, whatever part the map
// showed when it was saved (verified 2026-12-13). A monster's place is worked out with this scale. A file that ends
// before the view stays as it is.
void show_whole_galaxy(SaveFile& save) noexcept;

// The width of the fleet panel shown last, as the original keeps it in its files: the next panel on the right side of
// the map stands by it, also the first one after a load (#1758). Nothing when the file holds no width of such a panel
// (198 or 217, 200 before any). A file that ends before stays as it is.
[[nodiscard]] std::optional<std::uint16_t> fleet_panel_width(const SaveFile& save) noexcept;
void set_fleet_panel_width(SaveFile& save, std::uint16_t width) noexcept;

// The simulation records the read-only game needs (stars, nebulae, galaxy size, stardate, current player). Values the
// original could not draw are errors that name the record, offset and value: a star outside the galaxy, star size
// above 2, spectral class above 6, nebula kind above 11, a current player past the player table. Links the map does
// not read (star -> planet -> colony, nebula position, colony high-water mark) only log one WARN per kind (module
// "save"), so a save with damage there still opens.
[[nodiscard]] Expected<sim::GameState, SaveError> to_game_state(const SaveFile& save, std::string_view name = "<save>");

// The reverse of to_game_state(): writes the simulation records back into `save` (star name, position, size, class,
// owner mark and explored mask, star and nebula counts and positions, galaxy extent, stardate, current player, each
// empire's colour and contacts). Everything the records do not hold stays as it is (map scale, zoom cap, saved view,
// links, colonies, ...), so to_game_state() followed by apply_game_state() on the same save changes no byte. Returns
// the error naming the record, field and value that does not fit (more stars, nebulae or empires than the tables
// hold, a star name above 14 characters, an empire the save does not have), or nothing; on an error `save` is
// unchanged.
[[nodiscard]] std::optional<SaveError> apply_game_state(SaveFile& save, const sim::GameState& state,
                                                        std::string_view name = "<save>");

}  // namespace openmoo2::save
