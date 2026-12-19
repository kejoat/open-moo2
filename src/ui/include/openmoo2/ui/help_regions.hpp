// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The original's help pages on a right click (docs/re/formats/lbx-text.md "Help records"): every screen has a list of
// places with the number of a help record; the first place that holds the pointer counts.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

struct HelpRegion {
    std::uint16_t record = 0;
    std::int16_t x1 = 0, y1 = 0, x2 = 0, y2 = 0;  // inclusive corners
};

[[nodiscard]] std::optional<std::size_t> help_record_at(std::span<const HelpRegion> regions, render::Point at) noexcept;

// The places of the colonies list (docs/re/colonies-list.md "Right click"); the last one is the whole screen.
inline constexpr std::array<HelpRegion, 22> kColoniesListHelp{
    {{514, 619, 15, 627, 34},   {515, 8, 1, 95, 343},      {516, 97, 1, 235, 343},    {517, 237, 1, 375, 343},
     {518, 377, 1, 514, 343},   {519, 516, 1, 594, 343},   {520, 596, 1, 616, 343},   {521, 620, 39, 627, 312},
     {522, 620, 317, 629, 337}, {523, 9, 349, 91, 439},    {524, 101, 349, 371, 439}, {525, 381, 349, 510, 439},
     {526, 520, 349, 631, 439}, {500, 537, 447, 612, 469}, {527, 92, 450, 138, 466},  {528, 140, 450, 217, 466},
     {529, 219, 450, 260, 466}, {530, 262, 450, 324, 466}, {531, 326, 450, 392, 466}, {532, 394, 450, 479, 466},
     {533, 481, 450, 512, 466}, {513, 1, 1, 638, 478}}};

// A help page (one page, with its picture when it has one) as a box over the current screen; any click or key closes
// it.
[[nodiscard]] Expected<std::unique_ptr<Screen>, std::string> open_help_page(Assets& assets, std::size_t record);

}  // namespace openmoo2::ui
