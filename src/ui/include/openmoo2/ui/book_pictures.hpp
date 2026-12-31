// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Pictures of the encyclopedia that the player's data has for other uses: the globes of the battles for the kinds of
// planets (#2812) and the portraits of the race selection (#2814). They keep their own colours; the window brings them
// into the few it has free.
#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/formats/picture.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/encyclopedia_book.hpp"
#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::ui {

// One thing or several, each with the name below it. All share one palette part of at most 64 colours.
struct BookPicture {
    struct Part {
        PixelImage image{};
        std::string name{};  // font codes; empty = none
    };
    std::vector<Part> parts{};
    formats::PalettePart palette{};
};

// A picture with the 256 colours it is drawn in.
struct ColouredPicture {
    PixelImage image{};
    formats::Vga6Palette colours{};
    std::string name{};
};
// Brings pictures into one palette part from colour kTurningColours on: the most used shades, each dot in the nearest.
[[nodiscard]] BookPicture in_shared_colours(std::span<const ColouredPicture> pictures);

// The portrait of race `race` (0..12) as the race selection shows it.
[[nodiscard]] Expected<std::shared_ptr<const BookPicture>, std::string> load_race_picture(Assets& assets,
                                                                                          std::size_t race);
// One globe for each name: the climates in the order of the rule tables, or one planet in all its sizes.
[[nodiscard]] Expected<std::shared_ptr<const BookPicture>, std::string> load_planet_pictures(
    Assets& assets, BookShows what, std::span<const std::string> names);

// The places of `count` things in rows, as even as they come: rows with one more stand in the middle, or first when
// they cannot. Gives the number of things in every row.
[[nodiscard]] std::vector<std::size_t> even_rows(std::size_t count, std::size_t rows);

}  // namespace openmoo2::ui
