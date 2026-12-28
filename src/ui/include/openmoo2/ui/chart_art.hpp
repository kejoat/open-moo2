// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The pictures of the campaign's chart (#1948): the frame of a card, pipes with their heads, plates for words, lamps
// and small scenes of space, all put together at run time from the player's own pictures, in the colours of the main
// screen. A picture that is missing leaves its place empty; the chart draws plain parts then.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

#include "openmoo2/editor/chart.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/star_map.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

class Assets;

// Columns or rows of a picture that stand side by side: a part of its own size, or one that is repeated to fill.
struct PictureSpan {
    std::int32_t from = 0, to = 0;
    bool fills = false;
};
// Draws a picture in another size out of such parts, straight in its own palette numbers; `hollow` leaves the middle.
void draw_parts(Surface& surface, const PixelImage& picture, std::span<const PictureSpan> across,
                std::span<const PictureSpan> down, render::Rect to, const render::Rect& clip, bool hollow = false);

struct ChartArt {
    static constexpr std::size_t kPlanets = 6, kShips = 3, kGrounds = 2;
    // Two of each: calm (blue), and for a defeat (red).
    std::array<PixelImage, 2> card{};   // the frame of a portrait: plain, lit
    std::array<PixelImage, 2> plate{};  // for a word: its left and middle part
    std::array<PixelImage, 2> plate_end{};
    std::array<PixelImage, 2> head_right{}, head_down{};  // of a line
    PixelImage scan{};                                    // the ground with lines
    PixelImage pipe{};                                    // the frame the pipes come from
    std::array<PixelImage, 3> lamps{};                    // red, yellow, green
    std::array<PixelImage, 5> signs{};                    // map, scene, choice, good and bad ending
    PixelImage window{};                                  // the frame of a picture in the panel
    // For the small scenes.
    std::array<std::array<PixelImage, 2>, kPlanets> planets{};  // small, large
    std::array<PixelImage, kShips> ships{};                     // small to large
    std::array<PixelImage, kGrounds> grounds{};                 // the surface of a planet, half as large
    std::array<PixelImage, kGrounds> rooms{};
    std::array<PixelImage, 13> faces{};  // the portraits, in the colours of the main screen
    PixelImage sun{}, red_sun{};
};
// `colours` = the palette of the main screen; `faces` with `face_colours`: the portraits of the editor.
[[nodiscard]] std::shared_ptr<const ChartArt> load_chart_art(Assets& assets, const formats::Vga6Palette& colours,
                                                             const StarMapArt& stars, std::span<const PixelImage> faces,
                                                             const formats::Vga6Palette& face_colours);

// A small scene for a station; `number` chooses among several of a kind, `race` is the people that is seen.
[[nodiscard]] PixelImage station_picture(const ChartArt& art, const StarMapArt& stars, editor::StationKind kind,
                                         bool victory, std::size_t number, int race, render::Size size);

}  // namespace openmoo2::ui
