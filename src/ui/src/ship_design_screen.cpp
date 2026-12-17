// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/ship_design_screen.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/core/game_format.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kDesignArchive = "DESIGN.LBX";
constexpr std::string_view kShipArchive = "SHIPS.LBX";
// Entries of DESIGN.LBX (docs/re/ship-design-screen.md "Pictures").
constexpr std::size_t kEntryBackground = 0;
constexpr std::size_t kEntrySizeButtons = 6;  // + hull class, two frames: normal, chosen
constexpr std::size_t kEntryDarkBuild = 12;
constexpr std::size_t kEntryPlus = 13;
constexpr std::size_t kEntryMinus = 14;
constexpr std::size_t kEntryDullPlus = 17;
constexpr std::size_t kEntryDullMinus = 18;
constexpr std::size_t kShipsPerColour = 50;
constexpr std::size_t kShipPaletteEntry = 49;
constexpr std::size_t kFontPalette = 4;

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

using Colours = std::array<std::uint8_t, formats::kFontColourSlots>;
constexpr Colours kOrange{0x55, 0x5B, 0x56, 0x5B, 0x5B, 0x5B, 0x5B, 0x5B};
constexpr Colours kBottom{0x55, 0x59, 0x58, 0x59, 0x59, 0x59, 0x59, 0x59};

render::TextStyle make_style(std::size_t font, const Colours& colours, std::int32_t spacing) {
    render::TextStyle s;
    s.font = font;
    s.colours = colours;
    s.outline_style = 0;
    s.outline_colour = 0;
    s.hspace = spacing;
    return s;
}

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

void draw_sprite(Surface& surface, const std::shared_ptr<const render::Sprite>& sprite, render::Point at) {
    if (sprite) {
        surface.draw(*sprite, at);
    }
}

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

std::string weapon_name(const ShipDesignTexts& texts, const sim::DesignWeaponLine& w) {
    std::string name = w.count < 2 ? texts.name(kDesignNameWeapon + static_cast<std::size_t>(w.weapon))
                                   : texts.name(kDesignNameWeaponPlural + static_cast<std::size_t>(w.weapon));
    if (w.kind == 1) {
        name += std::format(" ({})", w.ammo);
    }
    return name;
}

std::string damage_text(const ShipDesignTexts& texts, const sim::DesignWeaponLine& w) {
    if (w.damage_text) {
        return texts.h_string(kHSpecialWord);
    }
    if (w.damage_low != w.damage_high) {
        return std::format("{}-{}", w.damage_low, w.damage_high);
    }
    return std::format("{}", w.damage_high);
}

}  // namespace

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
    for (const sim::ShipDesignView& v : views) {
        const std::size_t colour = static_cast<std::size_t>(std::clamp(v.colour, 0, 7));
        const std::size_t entry = colour * kShipsPerColour + static_cast<std::size_t>(v.picture);
        if (!art->ships.contains(entry)) {
            art->ships[entry] = load(kShipArchive, entry);
        }
        if (!art->ship_palettes[colour]) {
            if (auto p = assets.picture(kShipArchive, colour * kShipsPerColour + kShipPaletteEntry)) {
                art->ship_palettes[colour] = (*p)->palette;
            } else {
                fail(p.error());
            }
        }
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
    if (auto names = assets.tech_names()) {
        art->texts.names = *names;
    } else {
        fail(names.error());
    }
    if (auto descriptions = assets.special_descriptions()) {
        art->texts.descriptions = *descriptions;
    } else {
        fail(descriptions.error());
    }
    for (std::size_t k = 0; k < art->texts.arcs.size(); ++k) {
        if (auto m = assets.language_message("KENTEXT.LBX", 3 + k)) {
            art->texts.arcs[k] = *m;
        } else {
            fail(m.error());
        }
    }
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    return std::shared_ptr<const ShipDesignArt>{std::move(art)};
}

void draw_ship_design(Surface& surface, const ShipDesignArt& art, const sim::ShipDesignView& view) {
    surface.clear_clip();
    surface.fill(0);
    surface.set_blend_colours(art.blend_colours);
    surface.set_palette(art.base_palette);
    surface.set_pointer_images(art.pointer_images);
    const std::size_t colour = static_cast<std::size_t>(std::clamp(view.colour, 0, 7));
    if (art.ship_palettes[colour]) {
        surface.apply(*art.ship_palettes[colour]);
    }
    draw_sprite(surface, art.background, {0, 0});
    if (!art.fonts) {
        return;
    }
    const render::FontSet& fonts = *art.fonts;
    const ShipDesignTexts& tx = art.texts;
    const render::TextStyle heading = make_style(3, kOrange, 1);
    const render::TextStyle body = make_style(2, kOrange, 1);

    // The hull size list: the slot's hull class in its chosen frame, the others normal.
    for (std::size_t k = 0; k < 6; ++k) {
        draw_sprite(surface, art.size_buttons[k][k == static_cast<std::size_t>(view.hull) ? 1 : 0],
                    {kDesignSizeListX, kDesignSizeListY[k]});
    }
    // The ship picture, centred in its frame.
    const auto ship = art.ships.find(colour * kShipsPerColour + static_cast<std::size_t>(view.picture));
    if (ship != art.ships.end() && ship->second) {
        const render::Size sz = ship->second->size;
        surface.draw(*ship->second, {(54 - sz.w) / 2 + 39, (58 - sz.h) / 2 + 58});
    }

    // The name field.
    print(surface, fonts, make_style(4, kBottom, 2), 28, 24, view.name);

    // Panel 1: drive and armour.
    print(surface, fonts, heading, 236, 56, tx.name(kDesignNameDrive + static_cast<std::size_t>(view.drive)));
    print(surface, fonts, body, 251, 71, format_h(tx, kHParsecs, view.parsecs));
    print(surface, fonts, body, 251, 86, format_h(tx, kHCombatSpeed, view.combat_speed));
    print(surface, fonts, heading, 236, 107, tx.name(kDesignNameArmour + static_cast<std::size_t>(view.armour)));
    print(surface, fonts, body, 251, 122, format_h(tx, kHStructure, view.structure));
    print(surface, fonts, body, 251, 137, format_h(tx, kHArmour, view.armour_points));

    // Panel 2: shield and computer.
    if (view.shield == 0) {
        print(surface, fonts, heading, 437, 56, tx.h_string(kHNoShield));
        print(surface, fonts, body, 453, 71, tx.h_string(kHNoStrength));
        print(surface, fonts, body, 453, 85, tx.h_string(kHNoBlocked));
    } else {
        print(surface, fonts, heading, 437, 56, tx.name(kDesignNameShield + static_cast<std::size_t>(view.shield)));
        print(surface, fonts, body, 453, 71, format_h(tx, kHStrength, view.shield_strength));
        print(surface, fonts, body, 453, 85, format_h(tx, kHBlocked, view.shield_blocked));
    }
    print(surface, fonts, heading, 437, 97, tx.name(kDesignNameComputer + static_cast<std::size_t>(view.computer)));
    print(surface, fonts, body, 453, 112, format_h(tx, kHAttack, view.beam_attack));
    print(surface, fonts, heading, 437, 125, tx.h_string(kHBeamDefence));
    print_right(surface, fonts, heading, 618, 125,
                std::format("{}{}", view.beam_defense < 0 ? "" : "+", view.beam_defense));
    print(surface, fonts, heading, 437, 137, tx.h_string(kHMissileEvasion));
    print_right(surface, fonts, heading, 618, 137, std::format("{}%", view.missile_evasion));

    // The weapon table.
    const render::TextStyle table_heading = make_style(3, kOrange, 2);
    const render::TextStyle table_body = make_style(2, kOrange, 2);
    surface.set_clip({16, 155, 626, 285});
    print(surface, fonts, table_heading, 83, 156, tx.h_string(kHWeaponType));
    print(surface, fonts, table_heading, 249, 156, tx.h_string(kHDamage));
    print(surface, fonts, table_heading, 316, 156, tx.h_string(kHArc));
    print(surface, fonts, table_heading, 359, 156, tx.h_string(kHCost));
    print(surface, fonts, table_heading, 414, 156, tx.h_string(kHSpace));
    print(surface, fonts, table_heading, 479, 156, tx.h_string(kHModifications));
    std::int32_t y = 170;
    for (std::size_t row = 0; row < view.weapons.size(); ++row) {
        const sim::DesignWeaponLine& w = view.weapons[row];
        print(surface, fonts, table_body, 85, y, weapon_name(tx, w));
        print_right(surface, fonts, table_body, 49, y, std::format("{}", w.count));
        print_centered(surface, fonts, table_body, 267, y, damage_text(tx, w));
        print_centered(surface, fonts, table_body, 329, y, arc_text(tx, w.arc));
        print_centered(surface, fonts, table_body, 377, y, std::format("{}", w.cost_each));
        print_centered(surface, fonts, table_body, 436, y, std::format("{}", w.space_each));
        print_centered(surface, fonts, table_body, 529, y, mod_text(tx, w.mods));
        draw_sprite(surface, w.can_add ? art.plus : art.dull_plus, {19, y - 1});
        draw_sprite(surface, w.count < 2 ? art.dull_minus : art.minus, {55, y - 1});
        y += 13;
    }
    surface.clear_clip();

    // The special systems.
    surface.set_clip({17, 305, 626, 435});
    print(surface, fonts, table_heading, 30, 306, tx.h_string(kHSpecialSystem));
    print(surface, fonts, table_heading, 280, 306, tx.h_string(kHDescription));
    std::int32_t sy = 320;
    for (const int id : view.specials) {
        print(surface, fonts, table_body, 35, sy, tx.name(kDesignNameSpecial + static_cast<std::size_t>(id)));
        print(surface, fonts, table_body, 270, sy, tx.description(static_cast<std::size_t>(id)));
        sy += 13;
    }
    surface.clear_clip();

    // BUILD exists only while the hull holds the design; otherwise the darkened button replaces it.
    if (!view.can_build) {
        draw_sprite(surface, art.dark_build, kDesignDarkBuildAt);
    }

    // Hull space, cost and free space.
    print(surface, fonts, table_heading, 25, 129, tx.h_string(kHSpace));
    print_right(surface, fonts, table_heading, 106, 129, std::format("{}", view.hull_space));
    const render::TextStyle bottom = make_style(4, kBottom, 2);
    const std::int32_t by = (24 - fonts.faces[4].height) / 2 + 2 + 442;
    print(surface, fonts, bottom, 24, by, tx.h_string(kHCost));
    print_right(surface, fonts, bottom, 135, by, std::format("{}", view.cost));
    print(surface, fonts, bottom, 163, by, tx.h_string(kHSpaceAvailable));
    print_right(surface, fonts, bottom, 352, by, std::format("{}", view.hull_space - view.space_used));
}

ShipDesignScreen::ShipDesignScreen(std::vector<sim::ShipDesignView> views, std::shared_ptr<const ShipDesignArt> art,
                                   std::size_t first)
    : views_(std::move(views)), art_(std::move(art)) {
    state_.shown = views_.empty() ? 0 : std::min(first, views_.size() - 1);
}

Transition ShipDesignScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::key_down) {
        if (event.key == Key::escape) {
            return Transition::pop();
        }
        // Read-only convenience of the remake: the keys 1..5 show the design slot of that number.
        if (event.key == Key::character && event.character >= '1' && event.character <= '5') {
            const auto slot = static_cast<std::size_t>(event.character - '1');
            if (slot < views_.size()) {
                state_.shown = slot;
            }
        }
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left) {
        const render::Rect cancel_rect{kDesignCancelAt.x, kDesignCancelAt.y, 68, 23};
        if (cancel_rect.contains(event.pos)) {
            return Transition::pop();
        }
    }
    return Transition::stay();
}

void ShipDesignScreen::draw(Surface& surface) {
    if (!views_.empty()) {
        draw_ship_design(surface, *art_, views_[state_.shown]);
    }
}

}  // namespace openmoo2::ui
