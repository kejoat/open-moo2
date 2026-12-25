// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Which tiles of a battle's bottom panel a picture has room for, and where they stand (#1015, S120,
// docs/design/widescreen.md "The panel's tiles"). The player's lists (core/battle_panel.hpp) say what is wanted; the
// first arrangement that fits is taken. The rule knows only the width of the picture: no window, no language, no font.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "openmoo2/core/battle_panel.hpp"

namespace openmoo2::ui {

// One tile: a ship's picture, or a frame with one or more tabs.
struct BattleTilePlace {
    std::vector<BattleContent> tabs{};
    bool own = true;
    bool numbers = false;   // the weapons stand with damage, volley and chance to hit
    std::int32_t from = 0;  // first column of the picture
    std::int32_t to = 0;    // behind the last one
    [[nodiscard]] std::int32_t width() const noexcept { return to - from; }
    [[nodiscard]] bool has(BattleContent what) const noexcept;
    friend bool operator==(const BattleTilePlace&, const BattleTilePlace&) = default;
};

struct BattleTilePlan {
    std::vector<BattleTilePlace> tiles{};  // from left to right; empty = the original's panel
    std::int32_t buttons = 0;              // first column of the buttons' place
    std::int32_t map = 0;                  // and of the small map's
    [[nodiscard]] const BattleTilePlace* find(bool own, BattleContent what) const noexcept;
    friend bool operator==(const BattleTilePlan&, const BattleTilePlan&) = default;
};

inline constexpr std::int32_t kTileCap = 10;           // columns of the panel's rounded end at each side
inline constexpr std::int32_t kTileGap = 6;            // metal between two tiles
inline constexpr std::int32_t kTileButtonsWide = 130;  // the place of the buttons
inline constexpr std::int32_t kTileMapWide = 134;      // the place of the small map
inline constexpr std::int32_t kTileShipWide = 96;      // a ship's picture
inline constexpr std::int32_t kTileTabsBeside = 8;     // columns of a tile beside the strip of its tabs
inline constexpr std::int32_t kTileHeadsWide = 125;    // the heads over the numbers, right of the tabs
inline constexpr std::int32_t kTabOpenPad = 9, kTabClosedPad = 3, kTabBetween = 1;

// Columns of a tab's word, the longer one of both languages: written out, and short.
struct TabWordWidth {
    std::int32_t full = 0;
    std::int32_t brief = 0;
};
[[nodiscard]] TabWordWidth tab_word_width(BattleContent what) noexcept;

// `width`: columns of the picture. `numbers`: the weapons may have their numbers.
[[nodiscard]] BattleTilePlan plan_battle_tiles(std::int32_t width, const BattlePanelTiles& wanted, bool numbers);
// Whether the player wants this content as a tile and the plan has room for a tab only.
[[nodiscard]] bool tab_for_want_of_room(const BattleTilePlan& plan, bool own, const BattleTile& wanted) noexcept;

// The tabs the player has opened, the last one first, for each side. A tile shows the first of them that it has; so
// the choice stays when the window changes and tiles join or part.
class BattleOpenTabs {
public:
    [[nodiscard]] BattleContent open(const BattleTilePlace& tile) const;
    void click(bool own, BattleContent what);
    // The next content of a side that is not seen now, in the order of its tabs; false when all are.
    bool next(const BattleTilePlan& plan, bool own);

private:
    std::array<std::vector<BattleContent>, 2> clicked_{};
};

inline constexpr std::size_t kBattleWindowRows = 8;  // lines of a tile

// A list that may have more entries than its tile has lines: entry `first` + r stands on line r. Where more follow, the
// last line tells how many; where some stand above, the first line does (#1125).
[[nodiscard]] std::size_t battle_list_scrolled(std::size_t entries, std::size_t first, std::int32_t rows) noexcept;
// The entry on a line; none on a line that tells how many are not seen, or is empty.
[[nodiscard]] std::optional<std::size_t> battle_list_entry(std::size_t entries, std::size_t first,
                                                           std::size_t row) noexcept;
// How far a list is scrolled while the turn of one ship lasts: the next ship's begins at the top.
struct BattleListScroll {
    int ship = -1;
    std::size_t first = 0;
    [[nodiscard]] std::size_t at(int current) const noexcept { return ship == current ? first : 0; }
    void turn(int current, std::size_t entries, std::int32_t rows) noexcept {
        first = battle_list_scrolled(entries, at(current), rows);
        ship = current;
    }
};

}  // namespace openmoo2::ui
