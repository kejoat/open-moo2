// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the player wants to see in a battle's bottom panel on a wide picture (#1015, S120): for each side its tiles in
// their order, every one with a place of its own, as a tab of the next tile towards the
// edge, or hidden. Remake only. What a
// picture has room for says ui/battle_tiles.hpp.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace openmoo2 {

// What a tile can show.
enum class BattleContent : std::uint8_t { ship, weapons, crew, systems, specials, initiative };
inline constexpr std::size_t kBattleContentCount = 6;

enum class TileState : std::uint8_t { tile, tab, hidden };

struct BattleTile {
    BattleContent what = BattleContent::ship;
    TileState as = TileState::tile;
    friend bool operator==(const BattleTile&, const BattleTile&) = default;
};

// Both lists in the order on the screen, from left to right: the own ship stands at the left edge, the target at the
// right one.
struct BattlePanelTiles {
    std::array<BattleTile, 6> own{{{BattleContent::ship, TileState::tile},
                                   {BattleContent::weapons, TileState::tile},
                                   {BattleContent::crew, TileState::tile},
                                   {BattleContent::systems, TileState::tab},
                                   {BattleContent::specials, TileState::tile},
                                   {BattleContent::initiative, TileState::tile}}};
    std::array<BattleTile, 4> target{{{BattleContent::crew, TileState::tile},
                                      {BattleContent::weapons, TileState::tile},
                                      {BattleContent::systems, TileState::tile},
                                      {BattleContent::ship, TileState::tile}}};
    friend bool operator==(const BattlePanelTiles&, const BattlePanelTiles&) = default;
};

// The next state of a tile: own tile, tab, hidden (or the other way round). A ship's picture is never a tab, and the
// own side keeps at least one tile beside it.
[[nodiscard]] TileState next_tile_state(std::span<const BattleTile> side, std::size_t at, bool own, int direction = 1);
// Moves a tile one place earlier (-1) or later (+1); false at the ends.
bool move_tile(std::span<BattleTile> side, std::size_t at, int direction);
// Repairs what a hand-edited file may say: a ship as a tab, an own side without any tile.
void mend_tiles(BattlePanelTiles& tiles) noexcept;

// One side as a line of the settings file: "ship, weapons, crew, systems tab, specials hidden".
[[nodiscard]] std::string tiles_text(std::span<const BattleTile> side);
// The other way: a tile that is not named is hidden. False (and nothing changed) for an unknown or doubled word.
[[nodiscard]] bool read_tiles(std::string_view text, std::span<BattleTile> side);

}  // namespace openmoo2
