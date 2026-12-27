// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/planet_note.hpp"

#include <algorithm>
#include <array>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/ui/picture_remap.hpp"
#include "openmoo2/ui/planet_words.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kPlanetArchive = "CMBTPLNT.LBX";
constexpr std::string_view kFrameArchive = "COLONY2.LBX";
constexpr std::size_t kFrameEntry = 51;
constexpr std::size_t kSizes = 5;
constexpr std::uint8_t kBackColour = 0xE9;

// E string numbers of the lines.
constexpr std::size_t kFmtColony = 0x49, kFmtSizeClimate = 0x4D, kFmtMineral = 0x6F, kFmtGravity = 0x53,
                      kFmtFood = 0x5E, kFmtIndustry = 0x5F, kFmtResearch = 0x60, kFmtMorale = 0x70,
                      kFmtPopulation = 0x71, kFmtSpecial = 0x50;
constexpr std::string_view kLeft =
    "\x1a"
    "0";
constexpr std::string_view kRight =
    "\x1a"
    "1";

// Picture number of a planet: climate and size.
std::size_t planet_entry(const sim::PlanetFacts& p) {
    return static_cast<std::size_t>(p.climate) * kSizes + p.size;
}

}  // namespace

// The note's frame and the pictures of the listed planets.
Expected<PlanetNoteArt, std::string> load_planet_note_art(Assets& assets, const sim::ColoniesListView& view) {
    PlanetNoteArt art;
    auto frame = assets.sprite(kFrameArchive, kFrameEntry, 0);
    if (!frame) {
        return Unexpected<std::string>{frame.error()};
    }
    art.frame = *frame;
    for (const sim::ColoniesListRow& row : view.rows) {
        const std::size_t entry = planet_entry(row.planet);
        if (art.planets.contains(entry)) {
            continue;
        }
        auto picture = assets.picture(kPlanetArchive, entry);
        auto sprite = assets.sprite(kPlanetArchive, entry, 0);
        if (!picture || !sprite) {
            return Unexpected<std::string>{!picture ? picture.error() : sprite.error()};
        }
        art.planets[entry] = {.palette = (*picture)->palette, .picture = *sprite};
    }
    return art;
}

// The note's text about one colony's planet.
std::string planet_note_text(const formats::StringTable& strings, const sim::ColoniesListRow& row,
                             const std::string& race_name, bool half_food) {
    const auto e = [&](std::size_t number) {
        auto s = strings.at(number);
        return s ? std::string{*s} : std::string{};
    };
    const auto word = [&](const auto& numbers, std::size_t index) {
        return e(numbers[std::min<std::size_t>(index, numbers.size() - 1)]);
    };
    const std::string size = word(kPlanetSizeWords, row.planet.size);
    const std::string climate = word(kPlanetClimateWords, row.planet.climate);
    const std::string mineral = word(kPlanetMineralWords, row.planet.mineral);
    const std::string gravity = word(kPlanetGravityWords, row.planet.gravity);
    std::string out = format_game_text(
        e(kFmtColony), std::array<FormatArg, 3>{kLeft, std::string_view{row.planet_name}, std::string_view{race_name}});
    out += format_game_text(e(kFmtSizeClimate),
                            std::array<FormatArg, 3>{kLeft, std::string_view{size}, std::string_view{climate}});
    out += format_game_text(e(kFmtMineral), std::array<FormatArg, 2>{kLeft, std::string_view{mineral}});
    out += format_game_text(e(kFmtGravity), std::array<FormatArg, 2>{kLeft, std::string_view{gravity}});
    const auto value = [&](std::size_t format, std::int32_t number) {
        out += format_game_text(e(format), std::array<FormatArg, 3>{kLeft, kRight, number});
    };
    value(kFmtFood, row.summary.food_x2 / 2);
    // A race may grow half a unit more or less, as in the facts box of a planet (#847, #1705).
    if (half_food && row.summary.food_x2 % 2 != 0) {
        if (const std::size_t digit = out.find_last_of("0123456789"); digit != std::string::npos) {
            out.insert(digit + 1, ".5");
        }
    }
    value(kFmtIndustry, row.summary.industry);
    value(kFmtResearch, row.summary.research);
    value(kFmtMorale, row.morale * 5);
    out += format_game_text(e(kFmtPopulation),
                            std::array<FormatArg, 4>{kLeft, kRight, static_cast<std::int32_t>(row.population),
                                                     static_cast<std::int32_t>(row.max_population)});
    if (row.summary.special != 0) {
        const std::string special = e(kPlanetSpecialWordBase + row.summary.special);
        out += format_game_text(e(kFmtSpecial), std::array<FormatArg, 2>{kLeft, std::string_view{special}});
    }
    return out;
}

// The note: planet picture, frame and text.
void draw_planet_note(Surface& surface, const PlanetNoteArt& art, const render::FontSet& fonts,
                      const render::ParagraphStyle& style, const sim::ColoniesListRow& row, const std::string& text) {
    constexpr render::Point at = kPlanetNoteAt;
    surface.clear_clip();
    surface.pixels().fill_rect({at.x + 5, at.y + 2, 0xB0 - 5 + 1, 0xC3 - 2 + 1}, kBackColour);
    if (const auto planet = art.planets.find(planet_entry(row.planet));
        planet != art.planets.end() && planet->second.picture) {
        surface.draw(
            remapped_sprite(*planet->second.picture, make_picture_remap(planet->second.palette, surface.palette())),
            at);
    }
    if (art.frame) {
        surface.draw(*art.frame, at);
    }
    render::draw_paragraph(surface.pixels(), fonts, render::squeeze_paragraph(fonts, style, text, 154, 140),
                           {at.x + 14, at.y + 45}, nullptr);
}

}  // namespace openmoo2::ui
