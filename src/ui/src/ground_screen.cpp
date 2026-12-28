// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/ground_screen.hpp"

#include <algorithm>
#include <format>
#include <memory>
#include <string_view>
#include <utility>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/battle_access.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/landing_screen.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kGroundArchive = "COLGCBT.LBX";
constexpr std::string_view kColonyArchive = "COLONY.LBX";
constexpr std::size_t kFrameEntry = 21;
constexpr std::size_t kExplosionEntry = 7;
constexpr std::size_t kTechNameBase = 83;  // the name of technology number t is entry 83 + t of the name list
constexpr std::int32_t kItemNameX = 9;
constexpr std::int32_t kItemValueRight = 255;
constexpr std::int32_t kTroopLineCountY = 158;
constexpr std::int32_t kTroopLinePitch = 9;  // below it the hits, then the strength
constexpr std::int32_t kColumnSpan = 0x105;
constexpr std::string_view kRaceIcons = "RACEICON.LBX";
constexpr std::size_t kRaceIconStride = 13;

// COLGCBT.LBX entries of a unit class by state 1..5 (death, stand, fire, walk, hit): the attacker has one set, the
// defender's infantry its own and its armour one of two sets.
constexpr std::array<std::size_t, 5> kAttackerEntries{1, 4, 2, 0, 3};
constexpr std::array<std::size_t, 5> kDefenderInfantryEntries{6, 9, 7, 5, 8};
constexpr std::array<std::size_t, 5> kDefenderArmourEntries{0xB, 0xE, 0xC, 0xA, 0xD};
constexpr std::array<std::size_t, 5> kDefenderArmourAltEntries{0x10, 0x13, 0x11, 0xF, 0x12};

// The empire colour ramps the pictures' colour blocks are replaced by (full: 0xC0..0xC7, short: 0xE8..0xEB).
constexpr std::array<std::array<std::uint8_t, 8>, 8> kFullRamp{{
    {0x92, 0xEC, 0xED, 0xEE, 0xEF, 0x96, 0x97, 0x98},
    {0xDA, 0xDB, 0xDC, 0xD4, 0xDE, 0xDF, 0xE0, 0xE1},
    {0xC0, 0xC1, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7},
    {0x59, 0x5D, 0x61, 0x63, 0x65, 0x67, 0x69, 0x6C},
    {0x70, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x87},
    {0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7, 0xD8, 0xD9},
    {0x79, 0x7A, 0x7B, 0x7C, 0x7C, 0x7D, 0x7E, 0x7F},
    {0xB7, 0xB8, 0xB9, 0xBA, 0xBB, 0xBC, 0xBD, 0xBD},
}};
constexpr std::array<std::array<std::uint8_t, 4>, 8> kShortRamp{{
    {0xEC, 0xED, 0xEE, 0xEF},
    {0xDB, 0xDD, 0xDF, 0xE1},
    {0xE8, 0xE8, 0xEA, 0xEB},
    {0x56, 0x61, 0x67, 0x6B},
    {0x72, 0x74, 0x76, 0x77},
    {0xD3, 0xD5, 0xD6, 0xD8},
    {0x79, 0x7B, 0x7D, 0x7F},
    {0xB8, 0xB9, 0xBA, 0xBB},
}};

constexpr std::size_t kETitleFight = 0x2F;
constexpr std::size_t kETitleHeld = 0x3D;
constexpr std::size_t kETitleTaken = 0x3E;
constexpr std::size_t kEHeadingAttack = 0xBB;
constexpr std::size_t kEHeadingDefence = 0x100;
constexpr std::size_t kECombat = 0xD;
constexpr std::size_t kECount = 0xE;
constexpr std::size_t kEHitOne = 0x16;
constexpr std::size_t kEHitMany = 0x17;
constexpr std::size_t kEArmour = 0xC3;
constexpr std::size_t kEArmourAlt = 0x1F8;
constexpr std::size_t kEInfantry = 0x1AC;
constexpr std::size_t kEInfantryAlt = 0x14D;
constexpr std::size_t kEMilitia = 0x174;
constexpr std::size_t kERebels = 0x1BC;
constexpr std::size_t kERaceBonus = 0x1B5;
constexpr std::size_t kELowGravity = 0x16C;
constexpr std::size_t kESubterranean = 0x1F1;
constexpr std::size_t kEComputerBonus = 0x7B;
constexpr std::size_t kEShipRank = 776;    // six rank words of the ship officers
constexpr std::size_t kEColonyRank = 782;  // and of the colony leaders

// A text of the list, empty when the entry is missing.
std::string estring(const formats::StringTable& e, std::size_t number) {
    const auto s = e.at(number);
    return s ? std::string{*s} : std::string{};
}

// A byte read as signed.
int s8(std::uint8_t v) noexcept {
    return v < 0x80 ? v : static_cast<int>(v) - 0x100;
}

constexpr std::size_t kTitleFont = 3;  // the title: the colony screen's text colours, font 3 (width checked: 217 px)
constexpr std::size_t kTitleFontOver = 4;
constexpr std::size_t kHeadingFont = 2;  // "Attack Summary" is 90 px wide in this font, as in the capture
constexpr std::size_t kColumnFont = 1;

// After the fight the title is drawn in the next larger font (verified: 298 px for the longer text).
// The title's text style, larger once the fight is over.
render::TextStyle title_style(bool fight_over) noexcept {
    render::TextStyle style = landing_text_style();
    style.font = fight_over ? kTitleFontOver : kTitleFont;
    return style;
}

// The three text colour slots of every empire colour (the colour styles the original sets with the player's colour
// byte; verified in captures for colours 0 and 7), drawn with a black shadow.
constexpr std::array<std::array<std::uint8_t, 3>, 8> kPlayerTextColours{{
    {0xEC, 0xEE, 0xED},
    {0xB7, 0xBB, 0xB9},
    {0xE8, 0xEA, 0xE9},
    {0x53, 0x66, 0x64},
    {0xF5, 0xFB, 0xF9},
    {0x9A, 0x9C, 0x9B},
    {0xF0, 0xF2, 0xF1},
    {0x9A, 0x9C, 0x9B},
}};

// The column and heading text style of an empire colour.
render::TextStyle player_text_style(const Surface& surface, std::uint8_t colour, std::size_t font) {
    render::TextStyle style = landing_text_style();
    style.font = font;
    const EmpireInk ink(surface.palette(), kColonyEmpires, colour);
    const auto& slots = kPlayerTextColours[ink.row()];
    style.colours = {ink(slots[0]), ink(slots[1]), ink(slots[2]), 0, 0, 0, 0, 0};
    style.outline_style = 1;  // the shadow is black (index 0): it only shows over the stars of the backdrop
    style.outline_colour = 0;
    return style;
}

// A picture with its colour blocks replaced by the empire's colour.
render::Sprite recoloured(const render::Sprite& src, std::uint8_t colour, const formats::Vga6Palette& palette) {
    if (colour == 2) {
        return src;  // the pictures' own colours are the ramp of colour 2
    }
    render::Sprite out = src;
    if (is_new_colour(colour)) {
        const EmpireInk ink(palette, kGroundEmpires, colour);
        for (std::uint8_t& b : out.bytes) {
            b = (b >= 0xC0 && b <= 0xC7) || (b >= 0xE8 && b <= 0xEB) ? ink(b) : b;
        }
        return out;
    }
    for (std::uint8_t& b : out.bytes) {
        if (b >= 0xC0 && b <= 0xC7) {
            b = kFullRamp[colour & 7U][static_cast<std::size_t>(b - 0xC0)];
        } else if (b >= 0xE8 && b <= 0xEB) {
            b = kShortRamp[colour & 7U][static_cast<std::size_t>(b - 0xE8)];
        }
    }
    return out;
}

// The darkened box background: every pixel through the first blend table (as the build screen's darkened queue box).
void darken(Surface& surface, const render::Rect& r) {
    const render::BlendTable* table = surface.blend_table();
    if (table == nullptr) {
        return;
    }
    for (std::int32_t y = r.y; y < r.y + r.h; ++y) {
        for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
            surface.pixels().put({x, y}, table->apply(0, surface.pixels().at({x, y})));
        }
    }
}

// Draws a text centred on x; returns its width.
std::int32_t centred_text(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style,
                          std::int32_t centre, std::int32_t y, const std::string& text) {
    const std::int32_t w = render::text_width(fonts, style, text);
    render::draw_text(surface.pixels(), fonts, style, {centre - w / 2, y}, text, nullptr);
    return w;
}

}  // namespace

std::string troop_count_text(const GroundTexts& texts, int count, std::string_view name) {
    return texts.name_first ? std::format("{}: {}", name, count)
                            : format_game_text(texts.count_format, std::array<FormatArg, 2>{count, name});
}

// The texts of the ground combat screen with the names filled in.
GroundTexts ground_texts(const formats::StringTable& e, const GroundFacts& facts) {
    GroundTexts out;
    out.whole_strength = facts.whole_strength;
    out.name_first = facts.name_first;
    const std::array<FormatArg, 2> args{std::string_view{facts.planet_name}, std::string_view{facts.race}};
    out.title_fight = format_game_text(estring(e, kETitleFight), args);
    out.title_attacker_lost = format_game_text(estring(e, kETitleHeld), args);
    out.title_attacker_won = format_game_text(estring(e, kETitleTaken), args);
    out.heading = {estring(e, kEHeadingAttack), estring(e, kEHeadingDefence)};
    out.combat_format = estring(e, kECombat);
    out.count_format = estring(e, kECount);
    out.hit_one_format = estring(e, kEHitOne);
    out.hit_many_format = estring(e, kEHitMany);
    for (std::size_t side = 0; side < 2; ++side) {
        out.class_names[side] = {estring(e, facts.alt_armour_name[side] ? kEArmour : kEArmourAlt),
                                 estring(e, facts.alt_infantry_name[side] ? kEInfantry : kEInfantryAlt),
                                 estring(e, kEMilitia), estring(e, kERebels)};
    }
    return out;
}

// The frame of a side's summary box.
Expected<GroundFrame, std::string> load_ground_frame(Assets& assets) {
    auto picture = assets.picture(kGroundArchive, kFrameEntry);
    auto sprite = assets.sprite(kGroundArchive, kFrameEntry, 0);
    if (!picture || !sprite) {
        return Unexpected<std::string>{!picture ? picture.error() : sprite.error()};
    }
    return GroundFrame{.sprite = std::move(*sprite), .palette = (*picture)->palette};
}

// The four troop icons of a side's race.
Expected<TroopIcons, std::string> load_troop_icons(Assets& assets, const GroundSideArt& side) {
    const std::array<std::size_t, 4> entries{side.alt_armour ? 10U : 9U, side.alt_infantry ? 8U : 7U, 6U, 7U};
    TroopIcons out;
    for (std::size_t cls = 0; cls < entries.size(); ++cls) {
        auto icon = assets.sprite(kRaceIcons, side.race * kRaceIconStride + entries[cls]);
        if (!icon) {
            return Unexpected<std::string>{icon.error()};
        }
        out[cls] = std::move(*icon);
    }
    return out;
}

// Loads every picture of the ground combat screen.
Expected<std::shared_ptr<const GroundArt>, std::string> load_ground_art(Assets& assets,
                                                                        std::shared_ptr<const ColonyScreenArt> colony,
                                                                        const sim::ColonyView& view,
                                                                        const std::array<GroundSideArt, 2>& sides) {
    auto art = std::make_shared<GroundArt>();
    art->colony = std::move(colony);
    std::string error;
    const auto fail = [&](const std::string& what) {
        if (error.empty()) {
            error = std::format("ground combat screen: {}", what);
        }
    };
    if (auto fonts = assets.fonts()) {
        art->fonts = *fonts;
    } else {
        fail(fonts.error());
    }
    if (auto frame = load_ground_frame(assets)) {
        art->frame = std::move(frame->sprite);
        art->frame_palette = std::move(frame->palette);
    } else {
        fail(frame.error());
    }
    // The colours on the screen: the colony's, those of the boxes and, for an empire beyond the eighth, its own.
    art->new_colours = is_new_colour(sides[0].colour) || is_new_colour(sides[1].colour);
    Surface screen;
    if (art->colony) {
        screen.set_palette(art->colony->base_palette);
    }
    if (art->frame_palette) {
        screen.apply(*art->frame_palette);
    }
    if (art->new_colours) {
        add_empire_colours(screen, kGroundEmpires);
    }
    const formats::Vga6Palette palette = screen.palette();
    const auto frames = [&](std::string_view archive, std::size_t entry, std::uint8_t colour) {
        std::vector<std::shared_ptr<const render::Sprite>> out;
        auto pic = assets.picture(archive, entry);
        if (!pic) {
            fail(pic.error());
            return out;
        }
        for (std::size_t f = 0; f < (*pic)->frame_count; ++f) {
            auto s = assets.sprite(archive, entry, f);
            if (!s) {
                fail(s.error());
                return out;
            }
            out.push_back(std::make_shared<const render::Sprite>(recoloured(**s, colour, palette)));
        }
        return out;
    };
    for (std::size_t side = 0; side < 2; ++side) {
        art->colour[side] = sides[side].colour;
        for (std::size_t cls = 0; cls < 4; ++cls) {
            if (side == 0 && cls == 0) {
                continue;  // the attacker has no armour pictures (its armour is never drawn: no class 0 unit)
            }
            const auto& entries = side == 0 ? kAttackerEntries
                                  : cls == 0
                                      ? (sides[side].alt_armour ? kDefenderArmourAltEntries : kDefenderArmourEntries)
                                      : kDefenderInfantryEntries;
            for (std::size_t state = 0; state < 5; ++state) {
                // classes 1..3 of a side share the pictures of class 1
                if (cls >= 2) {
                    art->units[side][cls][state] = art->units[side][1][state];
                } else {
                    art->units[side][cls][state] = frames(kGroundArchive, entries[state], sides[side].colour);
                }
            }
        }
    }
    for (std::size_t side = 0; side < 2; ++side) {
        if (auto icons = load_troop_icons(assets, sides[side])) {
            art->icons[side] = std::move(*icons);
        } else {
            fail(icons.error());
        }
    }
    art->alt_armour = sides[1].alt_armour;
    const ColonyLayout layout = build_battlefield_layout(view);
    auto buildings = load_building_sprites(assets, layout);
    auto edges = load_edge_buildings(assets, layout);
    if (buildings && edges) {
        art->buildings = std::move(*buildings);
        art->edge_buildings = std::move(*edges);
    } else {
        fail(!buildings ? buildings.error() : edges.error());
    }
    art->explosion = frames(kColonyArchive, kExplosionEntry, 2);
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    return std::shared_ptr<const GroundArt>{std::move(art)};
}

// An officer's rank word and name.
std::string ground_officer_name(const formats::StringTable& e_strings, bool ship_officer, int level,
                                const std::string& name) {
    const std::size_t rank = static_cast<std::size_t>(std::clamp(level, 0, 5));
    return estring(e_strings, (ship_officer ? kEShipRank : kEColonyRank) + rank) + " " + name;
}

int ground_officer(const sim::ground::Block& block, bool whole_strength) noexcept {
    const int record = s8(block[0x36]);
    const bool helps = static_cast<std::int16_t>(sim::ground::word(block, 0x34)) > 0;
    // The original takes officer 0 for none.
    return record > 0 || (whole_strength && record == 0 && helps) ? record : -1;
}

// The bonus lines of one side's summary box, from its troop block.
std::vector<GroundLine> ground_item_lines(const sim::ground::Block& block, const std::vector<std::string>& tech_names,
                                          const formats::StringTable& e_strings, const std::string& officer,
                                          bool whole_strength) {
    std::vector<GroundLine> lines;
    const auto tech = [&](std::size_t number) {
        const std::size_t at = kTechNameBase + number;
        return at < tech_names.size() ? tech_names[at] : std::string{};
    };
    if (block[0x24] != 0) {
        lines.push_back({tech(9), block[0x24]});
    }
    if (block[0x29] != 0) {
        lines.push_back({tech(block[0x29]), block[0x2A]});
    }
    if (block[0x2B] != 0) {
        lines.push_back({tech(block[0x2B]), block[0x2C]});
    }
    if (block[0x2D] != 0) {
        lines.push_back({tech(block[0x2D]), block[0x2E]});
    }
    if (block[0x2F] != 0) {
        lines.push_back({estring(e_strings, kERaceBonus), s8(block[0x2F])});
    }
    if (block[0x31] != 0) {
        lines.push_back({estring(e_strings, kELowGravity), s8(block[0x31])});
    }
    if (block[0x32] != 0) {
        lines.push_back({estring(e_strings, kESubterranean), block[0x32]});
    }
    if (const int bonus = s8(block[0x33]); bonus > 0 || (whole_strength && bonus != 0)) {
        lines.push_back({estring(e_strings, kEComputerBonus), bonus});
    }
    if (ground_officer(block, whole_strength) >= 0) {
        lines.push_back({officer, static_cast<std::int16_t>(sim::ground::word(block, 0x34))});
    }
    return lines;
}

// ---- drawing ---------------------------------------------------------------------------------------------------

// One troop class of a box: icon, count, hits and strength.
void draw_troop_column(Surface& surface, const render::FontSet& fonts, std::uint8_t colour, const GroundTexts& texts,
                       const TroopColumn& column, const std::shared_ptr<const render::Sprite>& icon, render::Point at) {
    const sim::ground::Block& block = column.block;
    const std::size_t cls = column.cls;
    const render::TextStyle style = player_text_style(surface, colour, kColumnFont);
    if (icon) {
        surface.draw(*icon, {at.x - icon->size.w / 2, at.y - 1 - icon->size.h});
    }
    const int slot = 2 * static_cast<int>(cls);
    const int count = sim::ground::word(block, 0xA + slot);
    const int hits = block[0x12 + cls];
    const int strength = static_cast<int>(static_cast<std::int16_t>(sim::ground::word(block, 2 + slot))) -
                         (texts.whole_strength ? 0 : s8(block[0x33]));
    centred_text(surface, fonts, style, at.x, at.y + 2 * kTroopLinePitch,
                 format_game_text(texts.combat_format, std::array<FormatArg, 1>{strength}));
    centred_text(
        surface, fonts, style, at.x, at.y + kTroopLinePitch,
        format_game_text(hits < 2 ? texts.hit_one_format : texts.hit_many_format, std::array<FormatArg, 1>{hits}));
    centred_text(surface, fonts, style, at.x, at.y,
                 troop_count_text(texts, count, texts.class_names[column.side][cls]));
}

namespace {

// What the summary boxes say: heading, items and bonuses, and a column for every class with troops left.
void draw_boxes_text(Surface& surface, const GroundArt& art, const GroundTexts& texts, const GroundModel& model,
                     const std::array<std::vector<GroundLine>, 2>& lines, const ScenePlaces& places) {
    const render::FontSet& fonts = *art.fonts;
    for (std::size_t side = 0; side < 2; ++side) {
        const render::TextStyle style = player_text_style(surface, art.colour[side], kHeadingFont);
        const std::int32_t x0 = kGroundBoxX[side] + places.side_x(side);
        const std::int32_t heading = (side == 0 ? 130 : 508) + places.side_x(side);
        const std::int32_t width = centred_text(surface, fonts, style, heading, kGroundHeadingY, texts.heading[side]);
        // With `signs`: which empire the side is, left of its heading (the troops stand in its colour only).
        draw_empire_sign(surface, {heading - width / 2 - kSignBox, kGroundHeadingY + kSignSize / 2 + 1},
                         art.colour[side]);
        std::int32_t y = kGroundHeadingY + kGroundItemPitch;
        for (const GroundLine& l : lines[side]) {
            render::draw_text(surface.pixels(), fonts, style, {x0 + kItemNameX, y}, l.name, nullptr);
            const std::string value = std::format("{:+d}", l.value);
            const std::int32_t w = render::text_width(fonts, style, value);
            render::draw_text(surface.pixels(), fonts, style, {x0 + kItemValueRight - w, y}, value, nullptr);
            y += kGroundItemPitch;
        }
        // The troop columns, one for every class with troops left, of both boxes are drawn in the attacker's colour
        // (verified: the defence box's columns are red for a red attacker against an orange defender; whether it is
        // the attacker's or the human's is open).
        const auto& block = model.shown(static_cast<int>(side));
        std::array<int, 4> present{};
        int columns = 0;
        for (int cls = 0; cls < 4; ++cls) {
            if (sim::ground::word(block, 0xA + 2 * cls) > 0) {
                present[static_cast<std::size_t>(columns++)] = cls;
            }
        }
        for (int c = 0; c < columns; ++c) {
            const auto cls = static_cast<std::size_t>(present[static_cast<std::size_t>(c)]);
            draw_troop_column(surface, fonts, art.colour[0], texts, {block, side, cls}, art.icons[side][cls],
                              {x0 + kColumnSpan / (columns + 1) * (c + 1), kTroopLineCountY});
        }
    }
}

}  // namespace

// Draws the colony, both summary boxes, the town and the title.
void draw_ground_scene(Surface& surface, const GroundArt& art, const GroundTexts& texts, const GroundModel& model,
                       const std::array<std::vector<GroundLine>, 2>& lines, const ScenePlaces& places) {
    draw_colony_backdrop(surface, *art.colony);
    if (art.frame_palette) {
        surface.apply(*art.frame_palette);
    }
    if (art.new_colours) {
        add_empire_colours(surface, kGroundEmpires);
    }
    for (std::size_t side = 0; side < 2; ++side) {
        const std::int32_t x0 = kGroundBoxX[side] + places.side_x(side);
        // the original's rectangles: (2,41)-(259,184) and (379,41)-(637,184)
        darken(surface, side == 0 ? render::Rect{2, kGroundBoxY + 1, 258, 144}
                                  : render::Rect{379 + places.side_x(1), kGroundBoxY + 1, 259, 144});
        if (art.frame) {
            surface.draw(*art.frame, {x0, kGroundBoxY});
        }
    }
    if (art.fonts) {
        draw_boxes_text(surface, art, texts, model, lines, places);
    }
    ColonyScreenArt town;
    town.places = ColonyPlaces::landscape_at(places.landscape());
    town.buildings = art.buildings;
    town.edge_buildings = art.edge_buildings;
    draw_colony_buildings(surface, town);
    surface.clear_clip();
    if (!art.fonts) {
        return;
    }
    const std::string& title = !model.end_title()         ? texts.title_fight
                               : model.block(0)[0x16] < 4 ? texts.title_attacker_won
                                                          : texts.title_attacker_lost;
    centred_text(surface, *art.fonts, title_style(model.end_title()), kGroundTitleCentreX + places.middle(),
                 kGroundTitleY, title);
}

// Draws the soldiers, beams and explosions of the fight's current moment.
void draw_ground_troops(Surface& surface, const GroundArt& art, const GroundModel& model, const ScenePlaces& places) {
    surface.set_clip(whole_surface(surface));
    std::unique_ptr<CalmFlashes> flashes;  // beams and explosions, weakened with `calm`
    const auto settle = [&]() {
        if (flashes) {
            flashes->soften(surface);
            flashes.reset();
        }
    };
    for (const GroundDraw& d : model.picture()) {
        if (d.kind == GroundDraw::Kind::unit) {
            settle();
        } else if (!flashes) {
            flashes = std::make_unique<CalmFlashes>(surface);
        }
        if (d.kind == GroundDraw::Kind::beam) {
            GroundShot shot = d.shot;
            shot.muzzle.x += places.side_x(d.side);
            shot.aim.x += places.side_x(1U - d.side);
            for (const BeamPixel& p : ground_beam_pixels(ground_beam(shot), surface.width())) {
                surface.pixels().put({p.at.x, p.at.y + places.rows}, p.colour);
            }
            continue;
        }
        if (d.kind == GroundDraw::Kind::unit && (d.state == UnitState::none || d.cls < 0)) {
            continue;
        }
        const auto& frames =
            d.kind == GroundDraw::Kind::explosion
                ? art.explosion
                : art.units[d.side][static_cast<std::size_t>(d.cls)][static_cast<std::size_t>(d.state) - 1];
        if (std::cmp_less(d.frame, frames.size())) {
            surface.draw(*frames[static_cast<std::size_t>(d.frame)],
                         {d.at.x + places.side_x(d.side), d.at.y + places.rows});
        }
    }
    settle();
    surface.clear_clip();
}

// ---- the screen ------------------------------------------------------------------------------------------------

GroundScreen::GroundScreen(std::shared_ptr<const GroundArt> art, GroundTexts texts,
                           std::array<std::vector<GroundLine>, 2> lines, const sim::InvasionResult& replay, Done done,
                           Sound sound, std::int32_t horizon)
    : given_(std::move(art)),
      art_(given_),
      texts_(std::move(texts)),
      lines_(std::move(lines)),
      model_(replay, {.horizon = horizon, .alt_armour = art_->alt_armour}),
      done_(std::move(done)),
      sound_(std::move(sound)) {}

// On a larger canvas the colony's landscape is continued.
void GroundScreen::canvas_changed() {
    places_ = ScenePlaces::for_canvas({canvas_width(), canvas_height()});
    art_ = given_;
    if (!places_.original()) {
        auto placed = std::make_shared<GroundArt>(*given_);
        placed->colony = colony_landscape_art(*given_->colony, places_.landscape());
        art_ = std::move(placed);
    }
}

// The first input fast-forwards the fight, the next one leaves.
Transition GroundScreen::handle(const InputEvent& event) {
    using Type = InputEvent::Type;
    if (finished_ || (event.type != Type::mouse_down && event.type != Type::mouse_up && event.type != Type::key_down)) {
        return Transition::stay();
    }
    if (event.type == Type::mouse_up) {
        const auto pressed = std::exchange(pressed_at_, std::nullopt);
        return pressed && passes_done_ > *pressed ? leave() : Transition::stay();
    }
    // The first input while the fight runs fast-forwards it; the next one (or one after the fight) ends the screen.
    const bool mouse = event.type == Type::mouse_down;
    if (!model_.fast() && !model_.fight_over()) {
        OPENMOO2_LOG_DEBUG("ui", "ground combat: fast forward");
        model_.fast_forward();
        if (mouse && original_clicks_) {
            pressed_at_ = passes_done_;
        }
        return Transition::stay();
    }
    if (mouse) {  // counts when the button is let go
        pressed_at_ = passes_done_ - 1;
        return Transition::stay();
    }
    return leave();
}

// Stops the sounds and leaves.
Transition GroundScreen::leave() {
    OPENMOO2_LOG_DEBUG("ui", "ground combat: closed after {} passes, fight over {}", passes_done_, model_.fight_over());
    finished_ = true;
    if (sound_) {
        sound_({.kind = audio::EffectOrder::Kind::stop_all});
    }
    return done_ ? done_() : Transition::pop();
}

// Runs the model's passes that are due and plays their sounds; the first step ends what sounded before.
Transition GroundScreen::tick() {
    // What still sounds from before (the bombs) ends when the screen opens (docs/re/game-audio.md, #1655).
    if (ticks_ == 0 && sound_) {
        sound_({.kind = audio::EffectOrder::Kind::stop_all});
    }
    ++ticks_;
    // 18.2 passes a second of the original's timer against the 60 ticks of the screen clock
    const std::int64_t due = ticks_ * kTimerTicksPer100Seconds / (kScreenTicksPerSecond * 100) - kGroundOpeningPasses;
    while (passes_done_ < due) {
        model_.pass();
        ++passes_done_;
        if (sound_) {
            for (audio::EffectOrder order : model_.sounds()) {
                if (order.spot) {
                    const std::int32_t x = order.spot->x + places_.side_x(static_cast<std::size_t>(order.spot->side));
                    const std::int32_t height = kScreenSize.h + places_.rows;
                    // Troops that come in from the side of the picture are not far away.
                    order.place =
                        audio::place_in_picture(std::clamp(x, 0, places_.width), height / 2, places_.width, height);
                }
                sound_(order);
            }
        }
    }
    return Transition::stay();
}

void GroundScreen::draw(Surface& surface) {
    draw_ground_scene(surface, *art_, texts_, model_, lines_, places_);
    draw_ground_troops(surface, *art_, model_, places_);
}

}  // namespace openmoo2::ui
