// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The styles of the galaxy map's layer "areas of the empires" (#698, docs/design/map-areas.md). The settings file, the
// settings page and the tests read this one table.
#include <array>
#include <string_view>

namespace openmoo2 {

enum class MapAreaStyle : unsigned char { off, soft };

struct MapAreaStyleChoice {
    MapAreaStyle style;
    std::string_view word;  // in the settings file
    std::string_view english;
    std::string_view german;
};

// In the order of the enumeration.
inline constexpr std::array<MapAreaStyleChoice, 2> kMapAreaStyles{{
    {MapAreaStyle::off, "off", "Off", "Aus"},
    {MapAreaStyle::soft, "soft", "Soft areas", "Weiche Gebiete"},
}};

inline constexpr std::string_view kMapAreasEnglish = "Areas of the empires";
inline constexpr std::string_view kMapAreasGerman = "Gebiete der Reiche";
inline constexpr std::string_view kMapAreasHelpEnglish =
    "Galaxy map: the area around the stars of every empire, as far as you know them, in its colour.";
inline constexpr std::string_view kMapAreasHelpGerman =
    "Sternenkarte: das Gebiet um die Sterne jedes Reichs, soweit du sie kennst, in seiner Farbe.";

}  // namespace openmoo2
