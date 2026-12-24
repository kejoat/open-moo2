// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The player's tiles of a battle's panel (core/battle_panel.hpp): changing them, and their line in the settings file.
#include "openmoo2/core/battle_panel.hpp"

#include <algorithm>
#include <utility>
#include <vector>

namespace openmoo2 {
namespace {

constexpr std::array<std::string_view, kBattleContentCount> kWords{"ship",    "weapons",  "crew",
                                                                   "systems", "specials", "initiative"};
constexpr std::string_view kBlank = " \t\r";

std::string_view trimmed(std::string_view text) {
    const std::size_t from = text.find_first_not_of(kBlank);
    return from == std::string_view::npos ? std::string_view{}
                                          : text.substr(from, text.find_last_not_of(kBlank) + 1 - from);
}

// "crew tab" as a tile; nothing for words that are none.
std::optional<BattleTile> tile_of(std::string_view text) {
    std::string low{text};
    std::ranges::transform(low, low.begin(),
                           [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c; });
    const std::size_t blank = low.find_first_of(kBlank);
    const auto word = std::ranges::find(kWords, std::string_view{low}.substr(0, blank));
    if (word == kWords.end()) {
        return std::nullopt;
    }
    BattleTile out{static_cast<BattleContent>(word - kWords.begin()), TileState::tile};
    const std::string_view state = blank == std::string::npos ? "" : trimmed(std::string_view{low}.substr(blank));
    if (state == "tab") {
        out.as = TileState::tab;
    } else if (state == "hidden") {
        out.as = TileState::hidden;
    } else if (!state.empty() && state != "tile") {
        return std::nullopt;
    }
    return out;
}

// Whether something else than a ship's picture and tile `but` is shown.
bool others_shown(std::span<const BattleTile> side, std::size_t but) {
    for (std::size_t k = 0; k < side.size(); ++k) {
        if (k != but && side[k].what != BattleContent::ship && side[k].as != TileState::hidden) {
            return true;
        }
    }
    return false;
}

}  // namespace

TileState next_tile_state(std::span<const BattleTile> side, std::size_t at, bool own, int direction) {
    constexpr int kStates = 3;
    int state = static_cast<int>(side[at].as);
    for (int k = 0; k < kStates; ++k) {
        state = (state + (direction < 0 ? kStates - 1 : 1)) % kStates;
        const auto next = static_cast<TileState>(state);
        const bool ship = side[at].what == BattleContent::ship;
        if ((ship && next == TileState::tab) ||
            (own && !ship && next == TileState::hidden && !others_shown(side, at))) {
            continue;
        }
        return next;
    }
    return side[at].as;
}

bool move_tile(std::span<BattleTile> side, std::size_t at, int direction) {
    if (at >= side.size() || (direction < 0 ? at == 0 : at + 1 == side.size())) {
        return false;
    }
    std::swap(side[at], side[direction < 0 ? at - 1 : at + 1]);
    return true;
}

void mend_tiles(BattlePanelTiles& tiles) noexcept {
    const auto ship = [](BattleTile& t) {
        if (t.what == BattleContent::ship && t.as == TileState::tab) {
            t.as = TileState::tile;
        }
    };
    std::ranges::for_each(tiles.own, ship);
    std::ranges::for_each(tiles.target, ship);
    if (!others_shown(tiles.own, tiles.own.size())) {
        const auto weapons = std::ranges::find(tiles.own, BattleContent::weapons, &BattleTile::what);
        if (weapons != tiles.own.end()) {
            weapons->as = TileState::tile;
        }
    }
}

std::string tiles_text(std::span<const BattleTile> side) {
    std::string out;
    for (const BattleTile& t : side) {
        out += (out.empty() ? "" : ", ") + std::string{kWords[static_cast<std::size_t>(t.what)]};
        out += t.as == TileState::tab ? " tab" : t.as == TileState::hidden ? " hidden" : "";
    }
    return out;
}

bool read_tiles(std::string_view text, std::span<BattleTile> side) {
    std::vector<BattleTile> read;
    while (!trimmed(text).empty()) {
        const std::size_t comma = text.find(',');
        const auto tile = tile_of(trimmed(text.substr(0, comma)));
        if (!tile || std::ranges::find(side, tile->what, &BattleTile::what) == side.end() ||
            std::ranges::find(read, tile->what, &BattleTile::what) != read.end()) {
            return false;
        }
        read.push_back(*tile);
        text = comma == std::string_view::npos ? std::string_view{} : text.substr(comma + 1);
    }
    for (const BattleTile& t : side) {
        if (std::ranges::find(read, t.what, &BattleTile::what) == read.end()) {
            read.push_back({t.what, TileState::hidden});
        }
    }
    std::ranges::copy(read, side.begin());
    return true;
}

}  // namespace openmoo2
