// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/ship_design_screen.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/ui/button_words.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/wide_columns.hpp"
#include "text_edit_draw.hpp"

namespace openmoo2::ui {
namespace {

// Archives and entries of the pictures.
constexpr std::string_view kDesignArchive = "DESIGN.LBX";
constexpr std::string_view kShipArchive = "SHIPS.LBX";
// Entries of DESIGN.LBX (docs/re/ship-design-screen.md "Pictures").
constexpr std::size_t kEntryBackground = 0;
constexpr std::size_t kEntrySizeButtons = 6;  // + hull class, two frames: normal, chosen
constexpr std::size_t kEntryDarkBuild = 12;
constexpr std::size_t kEntryPlus = 13;
constexpr std::size_t kEntryMinus = 14;
constexpr std::size_t kEntryArrowLeft = 1;
constexpr std::size_t kEntryArrowRight = 2;
constexpr std::size_t kEntryClear = 3;
constexpr std::size_t kEntryCancel = 4;
constexpr std::size_t kEntryBuild = 5;
constexpr std::size_t kEntryDullPlus = 17;
constexpr std::size_t kEntryDullMinus = 18;
constexpr std::size_t kShipsPerColour = 50;
constexpr std::size_t kShipPaletteEntry = 49;
constexpr std::size_t kFontPalette = 4;

// The empire's colour number, and the SHIPS.LBX entry of a picture in it.
std::size_t colour_of(const sim::ShipDesignView& view) {
    return static_cast<std::size_t>(std::clamp(view.colour, 0, sim::kEmpireColours - 1));
}
std::size_t design_entry(std::size_t colour, int picture) {
    return ship_block(sim::colour_picture(static_cast<int>(colour))) * kShipsPerColour +
           static_cast<std::size_t>(picture);
}

// H string numbers (docs/re/ship-design-screen.md "Texts").
constexpr std::size_t kHCombatSpeed = 84;
constexpr std::size_t kHStructure = 85;
constexpr std::size_t kHArmour = 86;
constexpr std::size_t kHNoStrength = 87;
constexpr std::size_t kHNoBlocked = 88;
constexpr std::size_t kHStrength = 89;
constexpr std::size_t kHBlocked = 90;
constexpr std::size_t kHAttack = 91;
constexpr std::size_t kHBeamDefence = 92;
constexpr std::size_t kHMissileEvasion = 93;
constexpr std::size_t kHWeaponType = 94;
constexpr std::size_t kHDamage = 95;
constexpr std::size_t kHArc = 96;
constexpr std::size_t kHModifications = 97;
constexpr std::size_t kHSpecialSystem = 98;
constexpr std::size_t kHSpaceAvailable = 99;
constexpr std::size_t kHNoMods = 100;
constexpr std::size_t kHSpecialWord = 101;
constexpr std::size_t kHSpace = 48;
constexpr std::size_t kHDescription = 56;
constexpr std::size_t kHNoShield = 54;
constexpr std::size_t kHCost = 389;
constexpr std::size_t kHParsecs = 382;
// The "add" line: something fits, nothing fits, no room at all.
constexpr std::array<std::size_t, 3> kHAddWeapon{383, 24, 26};
constexpr std::array<std::size_t, 3> kHAddSpecial{384, 25, 27};

using Colours = std::array<std::uint8_t, formats::kFontColourSlots>;
constexpr Colours kOrange{0x55, 0x5B, 0x56, 0x5B, 0x5B, 0x5B, 0x5B, 0x5B};
// The headings of the two added columns.
constexpr Bilingual kTotalCost{"Total cost", "Kosten ges."};
constexpr Bilingual kTotalSpace{"Total space", "Platz ges."};

constexpr Colours kBottom{0x55, 0x59, 0x58, 0x59, 0x59, 0x59, 0x59, 0x59};

// A text style without outline.
render::TextStyle make_style(std::size_t font, const Colours& colours, std::int32_t spacing) {
    render::TextStyle s;
    s.font = font;
    s.colours = colours;
    s.outline_style = 0;
    s.outline_colour = 0;
    s.hspace = spacing;
    return s;
}

// Text at a place, right-aligned to it or centred on it.
void print(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, std::int32_t x,
           std::int32_t y, std::string_view text) {
    const auto& clip = surface.clip();
    render::draw_text(surface.pixels(), fonts, style, {x, y}, text, clip ? &*clip : nullptr);
}

void print_right(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, std::int32_t x,
                 std::int32_t y, std::string_view text) {
    print(surface, fonts, style, x + 1 - render::text_width(fonts, style, text), y, text);
}

void print_centered(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, std::int32_t x,
                    std::int32_t y, std::string_view text) {
    print(surface, fonts, style, x - render::text_width(fonts, style, text) / 2, y, text);
}

// Draws a picture that may be missing.
void draw_sprite(Surface& surface, const std::shared_ptr<const render::Sprite>& sprite, render::Point at) {
    if (sprite) {
        surface.draw(*sprite, at);
    }
}

// A line of the data with its number filled in.
std::string format_h(const ShipDesignTexts& texts, std::size_t number, std::int32_t value) {
    return format_game_text(texts.h_string(number), std::array<FormatArg, 1>{value});
}

// The arc column: the text of the first arc bit set, in the original's test order (1, 2, 4, 8), or the all-round mark.
std::string arc_text(const ShipDesignTexts& texts, int arc) {
    if ((arc & 1) != 0) {
        return texts.arcs[0];
    }
    if ((arc & 2) != 0) {
        return texts.arcs[1];
    }
    if ((arc & 4) != 0) {
        return texts.arcs[3];
    }
    if ((arc & 8) != 0) {
        return texts.arcs[2];
    }
    return (arc & 0x10) != 0 ? "360" : "";
}

// The modifications column: the short names of the set bits, joined with ", ", or the "no modifications" text.
std::string mod_text(const ShipDesignTexts& texts, int mods) {
    std::string out;
    for (std::size_t bit = 0; bit < 15; ++bit) {
        if (((mods >> bit) & 1) != 0) {
            out += texts.name(kDesignNameMod + bit) + ", ";
        }
    }
    if (out.empty()) {
        return texts.h_string(kHNoMods);
    }
    if (out.size() > 2 && out[out.size() - 2] == ',') {
        out.resize(out.size() - 2);
    }
    return out;
}

// A weapon's name, in the plural for several, with its ammunition.
std::string weapon_name(const ShipDesignTexts& texts, const sim::DesignWeaponLine& w) {
    std::string name = w.count < 2 ? texts.name(kDesignNameWeapon + static_cast<std::size_t>(w.weapon))
                                   : texts.name(kDesignNameWeaponPlural + static_cast<std::size_t>(w.weapon));
    if (w.kind == 1) {
        name += std::format(" ({})", w.ammo);
    }
    return name;
}

// Damage as one number or a range.
std::string damage_text(const sim::DesignWeaponLine& w) {
    if (w.damage_low != w.damage_high) {
        return std::format("{}-{}", w.damage_low, w.damage_high);
    }
    return std::format("{}", w.damage_high);
}

}  // namespace

// Texts by number; empty when missing.
std::string ShipDesignTexts::h_string(std::size_t number) const {
    if (!h) {
        return {};
    }
    auto s = h->at(number);
    return s ? std::string{*s} : std::string{};
}

std::string ShipDesignTexts::name(std::size_t index) const {
    return names && index < names->size() ? (*names)[index] : std::string{};
}

std::string ShipDesignTexts::description(std::size_t id) const {
    return descriptions && id < descriptions->size() ? (*descriptions)[id] : std::string{};
}

Expected<std::shared_ptr<const ShipDesignArt>, std::string> load_ship_design_art(
    Assets& assets, const std::vector<sim::ShipDesignView>& views) {
    auto art = std::make_shared<ShipDesignArt>();
    std::string error;
    const auto fail = [&](const std::string& what) {
        if (error.empty()) {
            error = std::format("ship design screen: {}", what);
        }
    };
    const auto load = [&](std::string_view archive, std::size_t entry,
                          std::size_t frame = 0) -> std::shared_ptr<const render::Sprite> {
        auto s = assets.sprite(archive, entry, frame);
        if (!s) {
            fail(s.error());
            return nullptr;
        }
        return *s;
    };
    // Base palette and blend colours.
    if (auto palette = assets.font_palette(kFontPalette)) {
        art->base_palette = (*palette)->colours;
        art->pointer_images = *palette;
    } else {
        fail(palette.error());
    }
    if (auto blends = assets.blend_colours()) {
        art->blend_colours = *blends;
    } else {
        fail(blends.error());
    }
    // Background, size buttons, plus and minus, arrows and bottom buttons.
    art->background = load(kDesignArchive, kEntryBackground);
    for (std::size_t k = 0; k < 6; ++k) {
        for (std::size_t f = 0; f < 2; ++f) {
            art->size_buttons[k][f] = load(kDesignArchive, kEntrySizeButtons + k, f);
        }
    }
    art->dark_build = load(kDesignArchive, kEntryDarkBuild);
    art->plus = load(kDesignArchive, kEntryPlus);
    art->minus = load(kDesignArchive, kEntryMinus);
    art->dull_plus = load(kDesignArchive, kEntryDullPlus);
    art->dull_minus = load(kDesignArchive, kEntryDullMinus);
    art->arrow_left = load(kDesignArchive, kEntryArrowLeft, 1);
    art->arrow_right = load(kDesignArchive, kEntryArrowRight, 1);
    art->clear = load(kDesignArchive, kEntryClear, 1);
    art->cancel = load(kDesignArchive, kEntryCancel, 1);
    art->build = load(kDesignArchive, kEntryBuild, 1);
    art->plus_down = load(kDesignArchive, kEntryPlus, 1);
    art->minus_down = load(kDesignArchive, kEntryMinus, 1);
    if (art->background) {
        art->preset =
            respelled_part({art->background.get(), kDesignClearPlate}, {art->background.get(), kDesignBuildPlate},
                           button_word(ButtonWordKind::design_default));
    }
    if (art->clear && art->build) {
        art->preset_down = respelled_part({art->clear.get(), {0, 0, art->clear->size.w, art->clear->size.h}},
                                          {art->build.get(), {0, 0, art->build->size.w, art->build->size.h}},
                                          button_word(ButtonWordKind::design_default_held));
    }
    // The boxes that choose a part.
    if (auto boxes = load_design_box_art(assets)) {
        art->boxes = std::move(*boxes);
    } else {
        fail(boxes.error());
    }
    // Ship pictures and palette of every listed colour.
    for (const sim::ShipDesignView& v : views) {
        const std::size_t colour = colour_of(v);
        // Every picture the arrows and the size list can reach, and the slot's own one (special ships of old saves).
        std::vector<int> pictures{v.picture};
        for (int k = 0; k < sim::kDesignLargestHull * 8; ++k) {
            pictures.push_back(k);
        }
        pictures.push_back(sim::kDesignLargestPicture);
        for (const int picture : pictures) {
            const std::size_t entry = design_entry(colour, picture);
            if (!art->ships.contains(entry)) {
                art->ships[entry] = load(kShipArchive, entry);
            }
        }
        if (!art->ship_palettes[colour]) {
            if (auto p = ship_colours(assets, kShipArchive, kShipsPerColour, kShipPaletteEntry, colour)) {
                art->ship_palettes[colour] = std::move(*p);
            } else {
                fail(p.error());
            }
        }
    }
    if (!views.empty()) {
        // The palette the screen is drawn with: the warning box is remapped to it.
        Surface screen;
        screen.set_palette(art->base_palette);
        if (const auto& own = art->ship_palettes[colour_of(views[0])]) {
            screen.apply(*own);
        }
        if (art->background) {
            screen.draw(*art->background, {0, 0});
        }
        if (auto box = load_warning_box_art(assets, screen.palette())) {
            art->warning = std::move(*box);
        } else {
            fail(box.error());
        }
    }
    // Notice box, fonts and texts.
    if (auto box = load_notice_box_art(assets)) {
        art->notice = std::move(*box);
    } else {
        fail(box.error());
    }
    if (auto fonts = assets.fonts()) {
        art->fonts = *fonts;
    } else {
        fail(fonts.error());
    }
    if (auto h = assets.h_strings()) {
        art->texts.h = *h;
    } else {
        fail(h.error());
    }
    if (auto names = assets.shown_tech_names()) {
        art->texts.names = *names;
    } else {
        fail(names.error());
    }
    if (auto descriptions = assets.special_descriptions()) {
        art->texts.descriptions = *descriptions;
    } else {
        fail(descriptions.error());
    }
    // Arc words and the headings of the boxes.
    art->texts.german = assets.language() == 1;
    art->texts.data = static_cast<DataLanguage>(assets.language());
    art->texts.small_word = assets.language() == 0;
    for (std::size_t k = 0; k < art->texts.arcs.size(); ++k) {
        if (auto m = assets.language_message("KENTEXT.LBX", 3 + k)) {
            art->texts.arcs[k] = *m;
        } else {
            fail(m.error());
        }
    }
    const auto message = [&](std::string& text, std::size_t number) { text = art->texts.h_string(number); };
    for (std::size_t k = 0; k < art->texts.computer_heads.size(); ++k) {
        message(art->texts.computer_heads[k], 41 + k);
    }
    for (std::size_t k = 0; k < art->texts.shield_heads.size(); ++k) {
        message(art->texts.shield_heads[k], 52 + k);
    }
    message(art->texts.refit_size, 13);
    message(art->texts.special_taken, 65);
    message(art->texts.special_taken_short, 66);
    message(art->texts.special_excluded, 67);
    message(art->texts.no_arc, 79);
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    return std::shared_ptr<const ShipDesignArt>{std::move(art)};
}

// The whole design screen: sizes, ship, five parts, weapons, specials, space and cost.
void draw_ship_design(Surface& surface, const ShipDesignArt& art, const sim::ShipDesignView& view,
                      const ShipDesignLook& look) {
    surface.clear_clip();
    surface.fill(0);
    surface.set_blend_colours(art.blend_colours);
    surface.set_palette(art.base_palette);
    surface.set_pointer_images(art.pointer_images);
    const std::size_t colour = colour_of(view);
    if (art.ship_palettes[colour]) {
        surface.apply(*art.ship_palettes[colour]);
    }
    if (look.under != nullptr && look.under->size() == surface.pixels().size()) {
        surface.pixels() = *look.under;
    }
    const DesignPlaces& at = look.places;
    if (look.wide_background != nullptr) {
        surface.draw(*look.wide_background, {0, 0});
    } else {
        draw_sprite(surface, art.background, {0, 0});
    }
    if (!art.fonts) {
        return;
    }
    const render::FontSet& fonts = *art.fonts;
    const ShipDesignTexts& tx = art.texts;
    const render::TextStyle heading = make_style(3, kOrange, 1);
    const render::TextStyle body = make_style(2, kOrange, at.extra() > 0 ? 2 : 1);  // narrow only where it must be

    // The hull size list: the slot's hull class in its chosen frame, the others normal.
    for (std::size_t k = 0; k < 6; ++k) {
        const bool chosen = k == static_cast<std::size_t>(look.held_size >= 0 ? look.held_size : view.hull) &&
                            !look.behind_box && !view.refit;
        draw_sprite(surface, art.size_buttons[k][chosen ? 1 : 0], {kDesignSizeListX, kDesignSizeListY[k]});
    }
    // The ship picture, centred in its frame.
    const auto ship = art.ships.find(design_entry(colour, view.picture));
    if (ship != art.ships.end() && ship->second) {
        const render::Size sz = ship->second->size;
        surface.draw(*ship->second, {(54 - sz.w) / 2 + 39, (58 - sz.h) / 2 + 58});
    }

    // The name field.
    if (!look.behind_box) {
        const render::TextStyle name = make_style(4, kBottom, 2);
        if (look.typing) {
            draw_edited_name(surface, fonts, name, {28, 24}, *look.typing, look.edit, look.cursor);
        } else {
            print(surface, fonts, name, 28, 24, view.name);
        }
    }

    // Panel 1: drive and armour.
    print(surface, fonts, heading, 236, 56, tx.name(kDesignNameDrive + static_cast<std::size_t>(view.drive)));
    print(surface, fonts, body, 251, 71, format_h(tx, kHParsecs, view.parsecs));
    print(surface, fonts, body, 251, 86, format_h(tx, kHCombatSpeed, view.combat_speed));
    print(surface, fonts, heading, 236, 107, tx.name(kDesignNameArmour + static_cast<std::size_t>(view.armour)));
    print(surface, fonts, body, 251, 122, format_h(tx, kHStructure, view.structure));
    print(surface, fonts, body, 251, 137, format_h(tx, kHArmour, view.armour_points));

    // Panel 2: shield and computer.
    const render::TextStyle pulsing = design_text_style(3, 85, 91, 1, look.pulse);
    const render::TextStyle& shield_name = look.hover_shield ? pulsing : heading;
    if (view.shield == 0) {
        print(surface, fonts, shield_name, 437 + at.shield_x(), 56, tx.h_string(kHNoShield));
        print(surface, fonts, body, 453 + at.shield_x(), 71, tx.h_string(kHNoStrength));
        print(surface, fonts, body, 453 + at.shield_x(), 85, tx.h_string(kHNoBlocked));
    } else {
        print(surface, fonts, shield_name, 437 + at.shield_x(), 56,
              tx.name(kDesignNameShield + static_cast<std::size_t>(view.shield)));
        print(surface, fonts, body, 453 + at.shield_x(), 71, format_h(tx, kHStrength, view.shield_strength));
        print(surface, fonts, body, 453 + at.shield_x(), 85, format_h(tx, kHBlocked, view.shield_blocked));
    }
    print(surface, fonts, look.hover_computer ? pulsing : heading, 437 + at.shield_x(), 97,
          tx.name(kDesignNameComputer + static_cast<std::size_t>(view.computer)));
    print(surface, fonts, body, 453 + at.shield_x(), 112, format_h(tx, kHAttack, view.beam_attack));
    print(surface, fonts, heading, 437 + at.shield_x(), 125, tx.h_string(kHBeamDefence));
    print_right(surface, fonts, heading, 618 + at.right_x(), 125,
                std::format("{}{}", view.beam_defense < 0 ? "" : "+", view.beam_defense));
    print(surface, fonts, heading, 437 + at.shield_x(), 137, tx.h_string(kHMissileEvasion));
    print_right(surface, fonts, heading, 618 + at.right_x(), 137, std::format("{}%", view.missile_evasion));

    // The weapon table.
    const render::TextStyle table_heading = make_style(3, kOrange, 2);
    surface.set_clip({16, 155, 626 + at.right_x(), 285 + at.specials_y()});
    print(surface, fonts, table_heading, 83, 156, tx.h_string(kHWeaponType));
    print(surface, fonts, table_heading, 249 + at.figure_x(0), 156, tx.h_string(kHDamage));
    print(surface, fonts, table_heading, 316 + at.figure_x(1), 156, tx.h_string(kHArc));
    print(surface, fonts, table_heading, 359 + at.figure_x(2), 156, tx.h_string(kHCost));
    print(surface, fonts, table_heading, 414 + at.figure_x(3), 156, tx.h_string(kHSpace));
    print(surface, fonts, table_heading, 479 + at.mods_x(), 156, tx.h_string(kHModifications));
    if (at.totals) {
        const Language language = tx.german ? Language::german : Language::english;
        const std::array<const Bilingual*, 2> words{&kTotalCost, &kTotalSpace};
        for (std::int32_t k = 0; k < 2; ++k) {
            print_centered(surface, fonts, table_heading, at.total_x(k), 156,
                           std::string{words[static_cast<std::size_t>(k)]->in(language)});
        }
    }
    const render::TextStyle flashing = design_text_style(2, 85, 91, 2, look.pulse);
    const std::int32_t room = view.hull_space - view.space_used;
    // The line that invites to fill the next slot, in the middle of the free rows.
    const auto add_line = [&](const std::array<std::size_t, 3>& numbers, bool fits, int light, int y, int rows,
                              int space) {
        if (rows < sim::kDesignPartSlots - 1) {
            y += (space - 13 * rows) / 2 - 14;
        }
        print_centered(surface, fonts, fits ? flashing : design_text_style(2, 73, light, 2, look.pulse),
                       310 + at.middle(), y,
                       tx.h_string(numbers[fits       ? 0
                                           : room > 0 ? 1
                                                      : 2]));
    };
    std::int32_t y = 170;
    for (std::size_t row = 0; row < view.weapons.size(); ++row) {
        const sim::DesignWeaponLine& w = view.weapons[row];
        const render::TextStyle table_body =
            static_cast<int>(row) == look.hover_weapon ? flashing : make_style(2, kOrange, 2);
        print(surface, fonts, table_body, 85, y, weapon_name(tx, w));
        print_right(surface, fonts, table_body, 49, y, std::format("{}", w.count));
        if (w.damage_text && !tx.small_word) {  // the original asks for the English word (seen in French and Italian)
            print_centered(surface, fonts, table_body, 267 + at.figure_x(0), y, tx.h_string(kHSpecialWord));
        } else if (w.damage_text) {
            render::TextStyle small = table_body;
            small.font = 1;
            small.hspace = render::TextStyle{}.hspace;
            print_centered(surface, fonts, small, 267 + at.figure_x(0), y, tx.h_string(kHSpecialWord));
        } else {
            print_centered(surface, fonts, table_body, 267 + at.figure_x(0), y, damage_text(w));
        }
        print_centered(surface, fonts, table_body, 329 + at.figure_x(1), y, arc_text(tx, w.arc));
        print_centered(surface, fonts, table_body, 377 + at.figure_x(2), y, std::format("{}", w.cost_each));
        print_centered(surface, fonts, table_body, 436 + at.figure_x(3), y, std::format("{}", w.space_each));
        print_centered(surface, fonts, table_body, 529 + at.mods_x(), y, mod_text(tx, w.mods));
        if (at.totals) {
            print_centered(surface, fonts, table_body, at.total_x(0), y, std::format("{}", w.cost_all));
            print_centered(surface, fonts, table_body, at.total_x(1), y, std::format("{}", w.space_all));
        }
        draw_sprite(surface, w.can_add ? art.plus : art.dull_plus, {19, y - 1});
        draw_sprite(surface, w.count < 2 ? art.dull_minus : art.minus, {55, y - 1});
        y += 13;
    }
    const auto weapon_rows = static_cast<int>(view.weapons.size());
    if (look.hover_weapon >= weapon_rows && weapon_rows < sim::kDesignPartSlots) {
        add_line(kHAddWeapon, look.weapon_fits, 77, y, weapon_rows, 127 + at.specials_y());
    }
    surface.clear_clip();

    // The special systems.
    const std::int32_t top = at.specials_y();
    surface.set_clip({17, 305 + top, 626 + at.right_x(), 435 + at.down()});
    print(surface, fonts, table_heading, 30, 306 + top, tx.h_string(kHSpecialSystem));
    print(surface, fonts, table_heading, 280 + at.descriptions_x(), 306 + top, tx.h_string(kHDescription));
    std::int32_t sy = 320 + top;
    const auto special_rows = static_cast<int>(view.specials.size());
    for (const int id : view.specials) {
        const bool hovered = (sy - 320 - top) / 13 == look.hover_special;
        const render::TextStyle table_body = hovered ? flashing : make_style(2, kOrange, 2);
        print(surface, fonts, table_body, 35, sy, tx.name(kDesignNameSpecial + static_cast<std::size_t>(id)));
        print(surface, fonts, table_body, 270 + at.descriptions_x(), sy, tx.description(static_cast<std::size_t>(id)));
        sy += 13;
    }
    if (look.hover_special >= special_rows && special_rows < sim::kDesignPartSlots) {
        add_line(kHAddSpecial, look.special_fits, 78, sy, special_rows, 125 + at.down() - top);
    }
    surface.clear_clip();

    // BUILD exists only while the hull holds the design; otherwise the darkened button replaces it.
    if (!view.can_build) {
        draw_sprite(surface, art.dark_build, {kDesignDarkBuildAt.x + at.build_x(), kDesignDarkBuildAt.y + at.down()});
    }

    if (look.preset) {
        draw_sprite(surface, art.preset, {kDesignClearAt.x + at.clear_x(), kDesignClearAt.y + at.down()});
    }

    // Hull space, cost and free space.
    print(surface, fonts, table_heading, 25, 129, tx.h_string(kHSpace));
    print_right(surface, fonts, table_heading, 106, 129, std::format("{}", view.hull_space));
    const render::TextStyle bottom = make_style(4, kBottom, 2);
    const std::int32_t by = (24 - fonts.faces[4].height) / 2 + 2 + 442 + at.down();
    print(surface, fonts, bottom, 24, by, tx.h_string(kHCost));
    print_right(surface, fonts, bottom, 135 + at.plate(), by, std::format("{}", view.cost));
    print(surface, fonts, bottom, 163 + at.free_x(), by, tx.h_string(kHSpaceAvailable));
    print_right(surface, fonts, bottom, 352 + at.free_x() + at.plate(), by,
                std::format("{}", view.hull_space - view.space_used));
    draw_sprite(surface, look.pressed, look.pressed_at);
}

}  // namespace openmoo2::ui
