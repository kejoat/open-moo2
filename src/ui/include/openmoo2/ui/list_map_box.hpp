// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The small star map in the bottom bar of the colonies list (docs/re/colonies-list.md "Star map box"): every star of
// the galaxy as a 3 x 3 picture in its owner's colour, and the line to the colony carried colonists would go to.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/sim/colonies_list_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

inline constexpr render::Rect kListMapBox{380, 349, 128, 91};
inline constexpr render::Point kListMapNameAt{444, 431};  // centre column and top of the star name
inline constexpr auto kListMapPictures = static_cast<std::size_t>(sim::kPictureNumbers);  // ListMapStar::picture
inline constexpr std::size_t kListMapFrames = 8;
inline constexpr std::size_t kMapStarFrames = 6;  // of the pictures for the galaxy map

// Star pictures of the small map, by picture and frame.
struct ListMapArt {
    std::array<std::array<std::shared_ptr<const render::Sprite>, kListMapFrames>, kListMapPictures> stars{};
};
// The colonies list has pictures for its own palette, a dialog over the galaxy map those of the map.
enum class ListMapLook : std::uint8_t { colonies_list, galaxy_map };
// `new_colours`: the screen's palette in a game with more than eight empires, for their stars; null = none.
[[nodiscard]] Expected<ListMapArt, std::string> load_list_map_art(Assets& assets,
                                                                  ListMapLook look = ListMapLook::colonies_list,
                                                                  const formats::Vga6Palette* new_colours = nullptr);

// The middle of a star's picture. `box` = where the map lies (another dialog uses the same routine).
[[nodiscard]] render::Point list_map_star_at(const sim::ColoniesListView& view, std::size_t star,
                                             render::Rect box = kListMapBox);
// The star's mouse field; its scale differs a little from the picture's, as in the original.
[[nodiscard]] render::Rect list_map_star_field(const sim::ColoniesListView& view, std::size_t star,
                                               render::Rect box = kListMapBox, std::int32_t size = 5);
[[nodiscard]] std::optional<std::size_t> list_map_star_under(const sim::ColoniesListView& view, render::Point at);

// `scanned` = the star the box names (-1 none); it runs through its frames, `pass` counts them. `right`: the box stands
// this much further right (a wide canvas); the functions above know the original's place only. `frames` = the frame of
// every other star, when they do not stand still.
void draw_list_map(Surface& surface, const ListMapArt& art, const sim::ColoniesListView& view, std::int32_t scanned,
                   std::uint32_t pass, std::int32_t right = 0, render::Rect box = kListMapBox,
                   std::span<const std::uint8_t> frames = {});

// The moving line between two stars of the box; it stands `right` and `down` as the box does.
void draw_list_map_line(Surface& surface, const sim::ColoniesListView& view, std::size_t from, std::size_t to,
                        std::uint32_t pass, std::int32_t right = 0, std::int32_t down = 0);

}  // namespace openmoo2::ui
