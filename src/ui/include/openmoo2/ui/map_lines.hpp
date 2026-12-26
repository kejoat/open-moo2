// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The colours of all lines of the galaxy map, in one place: what lies under them must not have the same colour (#698).
#include <array>

#include "openmoo2/formats/picture.hpp"
#include "openmoo2/render/pattern_line.hpp"

namespace openmoo2::ui {

// Pattern of the viewer's own movement lines and of every other green line (docs/re/galaxy-map.md "Movement lines"),
// and of the lines of fleets that are not the viewer's.
inline constexpr render::LinePattern kOwnLinePattern = {110, 111, 114, 116, 116, 114, 111, 110};
inline constexpr render::LinePattern kForeignLinePattern = {73, 74, 77, 79, 79, 77, 74, 73};
// Wormhole lines are solid, in palette index 4 (docs/re/galaxy-map.md "Wormhole lines"). That grey is about as dark as
// the areas of the empires, so the lines are lighter while these are shown (Remake).
inline constexpr render::LinePattern kWormholePattern = {4, 4, 4, 4, 4, 4, 4, 4};
inline constexpr render::LinePattern kWormholeOnAreasPattern = {8, 8, 8, 8, 8, 8, 8, 8};
inline constexpr render::LinePattern kRelocationPattern = {110, 111, 112, 112, 110, 111, 112, 112};
// The scanner range outline (Remake) is a solid line in the green of the own movement lines.
inline constexpr render::LinePattern kScanPattern = {111, 111, 111, 111, 111, 111, 111, 111};
// The outline of the ships' range (Remake) has the palette's nearest colour to this one.
inline constexpr formats::Vga6 kShipRangeColour{58, 46, 14};

// Every pattern a line over the areas of the empires can have. A new line of the map belongs in here.
inline constexpr std::array kLinesOnAreas{kOwnLinePattern, kForeignLinePattern, kWormholeOnAreasPattern,
                                          kRelocationPattern, kScanPattern};

}  // namespace openmoo2::ui
