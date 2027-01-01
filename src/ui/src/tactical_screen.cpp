// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/tactical_screen.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <format>
#include <set>
#include <sstream>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/picture.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/log_words.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/battle_access.hpp"
#include "openmoo2/ui/battle_tiles_view.hpp"
#include "openmoo2/ui/battle_windows.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/key_sounds.hpp"
#include "openmoo2/ui/landing_screen.hpp"
#include "openmoo2/ui/quiet_line.hpp"
#include "openmoo2/ui/soft_effects.hpp"
#include "openmoo2/ui/tactical_anim.hpp"
#include "openmoo2/ui/tactical_beams.hpp"
#include "openmoo2/ui/tactical_boarding.hpp"
#include "openmoo2/ui/tactical_effects.hpp"
#include "openmoo2/ui/wide_tactical.hpp"
#include "tactical_aura.hpp"
#include "tactical_devices.hpp"
#include "tactical_sprites.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kCombatArchive = "COMBAT.LBX";
constexpr std::string_view kShipArchive = "CMBTSHP.LBX";
constexpr std::string_view kPlanetArchive = "CMBTPLNT.LBX";
constexpr std::size_t kEntryPanel = 0;
constexpr std::size_t kEntryRing = 32;  // 32 + size class: the ring round the selected ship (4 frames)
constexpr std::size_t kEntryNebula = 35;
constexpr std::size_t kEntrySpace = 46;
constexpr std::size_t kEntryStars = 47;
constexpr std::size_t kEntrySmallStars = 48;
constexpr std::size_t kShipsPerColour = 45;
constexpr std::size_t kShipPaletteEntry = 44;  // inside a colour block: the 1 x 2 picture with colours 32..63
constexpr std::int32_t kExtraStarPlanet = 10;  // the block behind the planet types: the planet at the extra star
constexpr std::size_t kPlanetsPerType = 6;     // sizes 0..4, then the palette picture (colours 224..255)
constexpr std::size_t kFontPalette = 3;
constexpr std::uint8_t kLegalBoxColour = 0x81;
constexpr std::uint8_t kClearColour = 1;  // black in the combat palette
constexpr std::uint8_t kScanLineColour = 199;
constexpr std::uint8_t kFieldEdgeColour = 0x8A;  // that of the frame on the radar
constexpr std::uint8_t kCellBoxColour = 177;
constexpr std::string_view kMonsterArchive = "MONSTER.LBX";
constexpr std::int32_t kMonsterPalettes =
    5;  // palette picture of a side that is no empire = its number in the original (from 8 on) + 5
constexpr std::int32_t kOtherEngine = 10;        // in a set-up text: ships of sides from here on move in their own way
constexpr std::int32_t kGuardianPicture = 0x2C;  // a picture number of a ship that stands for a monster picture
constexpr std::int32_t kGuardianEntry = 0x19;
constexpr std::int32_t kPictureW = 640;
constexpr std::int32_t kPictureH = 480;

// The panel's windows (the holes of its picture) and which rows get a scan line: odd rows below the top row of the
// window, even rows for the systems list (docs/re/tactical-combat-screen.md "Bottom panel").
struct PanelWindow {
    render::Rect rect;
    bool odd_rows;
};
constexpr std::array<PanelWindow, 4> kPanelWindows{{
    {{15, 361, 88, 14}, true},    // ship name
    {{401, 361, 89, 14}, true},   // systems title
    {{114, 378, 150, 89}, true},  // weapon list
    {{401, 379, 88, 89}, false},  // systems list
}};

constexpr std::array<std::int32_t, 6> kLayerStep{20, 20, 80, 80, 160, 160};

// v modulo m, never negative.
std::int32_t wrap(std::int32_t v, std::int32_t m) {
    const std::int32_t r = v % m;
    return r < 0 ? r + m : r;
}

// Copies the palette part of a picture into the screen palette, `shift` entries further on.
void put_part(formats::Vga6Palette& palette, const formats::PalettePart& part, std::int32_t shift) {
    for (std::size_t k = 0; k < part.colours.size(); ++k) {
        const std::size_t at = static_cast<std::size_t>(part.start) + k + static_cast<std::size_t>(shift);
        if (at < palette.size()) {
            palette[at] = part.colours[k];
        }
    }
}

// Size and offset of the selection ring by hull class.
std::size_t ring_size(std::int32_t hull) {
    return hull == 0 ? 0 : (hull < 3 ? 1 : 2);
}

render::Point ring_offset(std::int32_t hull) {
    if (hull == 0) {
        return {-3, -3};
    }
    return hull < 3 ? render::Point{-5, -4} : render::Point{-8, -8};
}

// What one cached ship picture is looked up by.
std::array<std::int32_t, 7> ship_key(const TacticalShip& s, std::int32_t anim, bool defender) {
    const TacticalFacing f = tactical_facing(s.facing);
    return {s.colour, s.picture, f.step, anim, f.flip_x ? 1 : 0, f.flip_y ? 1 : 0, defender ? 1 : 0};
}

// A ship that has had its turn (or left) shows its engines off.
std::int32_t ship_picture_frame(const TacticalShip& s, std::int32_t tick) {
    if (s.still) {
        return 0;
    }
    return s.monster ? tick / 2 % 4 : tactical_engine_frame(tick, s.slot);
}

}  // namespace

Expected<std::shared_ptr<const render::Sprite>, std::string> tactical_sprite(Assets& assets, std::string_view archive,
                                                                             std::size_t entry, std::size_t frame,
                                                                             TacticalSpriteChange change) {
    auto bytes = assets.files().entry(archive, entry);
    if (!bytes) {
        return Unexpected<std::string>{bytes.error()};
    }
    const std::string name = std::format("{}:{}", archive, entry);
    auto pic = formats::parse_picture(*bytes, name);
    if (!pic) {
        return Unexpected<std::string>{pic.error().message};
    }
    if (change.over_earlier) {
        pic->flags &= static_cast<std::uint8_t>(~formats::kFlagComplete);
    }
    auto f = formats::decode_frame(*bytes, *pic, frame, name);
    if (!f) {
        return Unexpected<std::string>{f.error().message};
    }
    render::Sprite s;
    s.size = {pic->width, pic->height};
    s.coding = render::Sprite::Coding::raw;
    s.bytes.assign(f->pixels.size(), 0);
    for (std::int32_t y = 0; y < s.size.h; ++y) {
        for (std::int32_t x = 0; x < s.size.w; ++x) {
            const std::size_t from = static_cast<std::size_t>(y) * pic->width + static_cast<std::size_t>(x);
            if (!f->mask[from]) {
                continue;
            }
            const std::int32_t dx = change.flip_x ? s.size.w - 1 - x : x;
            const std::int32_t dy = change.flip_y ? s.size.h - 1 - y : y;
            std::int32_t v = f->pixels[from];
            if (v >= change.from && v < change.from + change.count) {
                v += change.shift;
            }
            s.bytes[static_cast<std::size_t>(dy) * pic->width + static_cast<std::size_t>(dx)] =
                static_cast<std::uint8_t>(v);
        }
    }
    return std::shared_ptr<const render::Sprite>{std::make_shared<const render::Sprite>(std::move(s))};
}

std::array<std::int32_t, 2 * kTacticalLayerCount> tactical_default_layers(std::int32_t view_x, std::int32_t view_y) {
    std::array<std::int32_t, 2 * kTacticalLayerCount> out{};
    for (std::size_t k = 0; k < out.size(); ++k) {
        const std::int32_t v = k % 2 == 0 ? view_x : view_y;
        out[k] = wrap(v * kLayerStep[k], k % 2 == 0 ? kPictureW : kPictureH);
    }
    return out;
}

render::Point tactical_ship_offset(std::int32_t hull, std::int32_t facing) {
    const std::int32_t size = (hull + 1) / 2;
    std::int32_t x = size == 0 ? -16 : (size == 1 ? -6 : (size < 4 ? 4 : 0));
    std::int32_t y = x;
    const std::int32_t quarter = facing > 0 ? std::max(0, (facing - 1) / 4) : 0;
    if (quarter == 1) {
        x -= 2;
    } else if (quarter == 2) {
        x -= 2;
        y -= 1;
    } else if (quarter == 3) {
        y -= 1;
    }
    return {x - 2, y - 3};
}

TacticalFacing tactical_facing(std::int32_t facing) {
    const std::int32_t f = std::clamp(facing, 0, 16);
    const std::int32_t quarter = f > 0 ? (f - 1) / 4 : 0;
    switch (quarter) {
        case 1:
            return {8 - f, true, false, 1};
        case 2:
            return {f - 8, true, true, 2};  // static: the two mirrorings of the original's case 2
        case 3:
            return {16 - f, false, true, 3};
        default:
            return {f, false, false, 0};
    }
}

std::int32_t tactical_engine_frame(std::int32_t tick, std::int32_t slot) {
    constexpr std::array<std::int32_t, 4> kFrames{1, 2, 3, 2};
    return kFrames[static_cast<std::size_t>(wrap(tick / 2 + slot, 4))];
}

Expected<TacticalSetup, std::string> parse_tactical_setup(std::string_view text) {
    TacticalSetup setup;
    std::istringstream in{std::string(text)};
    std::string line;
    std::int32_t number = 0;
    const auto fail = [&](const std::string& what) {
        return Unexpected<std::string>{std::format("tactical set-up line {}: {}", number, what)};
    };
    while (std::getline(in, line)) {
        ++number;
        if (const auto hash = line.find('#'); hash != std::string::npos) {
            line.erase(hash);
        }
        std::istringstream words(line);
        std::string key;
        if (!(words >> key)) {
            continue;
        }
        std::vector<std::int32_t> v;
        std::string word;
        while (words >> word) {
            std::int32_t n = 0;
            const auto r = std::from_chars(word.data(), word.data() + word.size(), n);
            if (r.ec != std::errc{} || r.ptr != word.data() + word.size()) {
                return fail(std::format("'{}' is not a number", word));
            }
            v.push_back(n);
        }
        const auto need = [&](std::size_t count) { return v.size() == count; };
        if (key == "viewer" && need(1)) {
            setup.viewer = v[0];
        } else if (key == "attacker" && need(1)) {
            setup.attacker = v[0];
        } else if (key == "view" && need(2)) {
            setup.view_x = v[0];
            setup.view_y = v[1];
        } else if (key == "layers" && need(6)) {
            std::copy(v.begin(), v.end(), setup.layers.begin());
            setup.layers_given = true;
        } else if (key == "tick" && need(1)) {
            setup.tick = v[0];
        } else if (key == "nebula" && need(1)) {
            setup.nebula = v[0] != 0;
        } else if (key == "selected" && need(1)) {
            setup.selected = v[0];
        } else if (key == "hover" && need(2)) {
            setup.hover_x = v[0];
            setup.hover_y = v[1];
        } else if (key == "planet" && need(2)) {
            setup.planet_type = v[0];
            setup.planet_size = v[1];
        } else if (key == "ship" && need(9)) {
            setup.ships.push_back(
                {v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8] != 0, false, false, v[1] >= kOtherEngine});
        } else {
            return fail(std::format("unknown line '{}' or wrong number of values ({})", key, v.size()));
        }
    }
    if (setup.view_x < 0 || setup.view_x > kTacticalMaxViewX || setup.view_y < 0 || setup.view_y > kTacticalMaxViewY) {
        return Unexpected<std::string>{std::format("tactical set-up: view {},{} is outside 0..{} x 0..{}", setup.view_x,
                                                   setup.view_y, kTacticalMaxViewX, kTacticalMaxViewY)};
    }
    for (const TacticalShip& s : setup.ships) {
        if ((s.colour != kMonsterColour && !sim::picture_colour(s.colour)) || s.hull < 0 || s.hull > 5 ||
            s.facing < 0 || s.facing > 16 || s.picture < 0 || s.picture > 43) {
            return Unexpected<std::string>{
                std::format("tactical set-up: ship slot {} has colour {}, hull {}, facing {}, picture {} out of range",
                            s.slot, s.colour, s.hull, s.facing, s.picture)};
        }
    }
    if (!setup.layers_given) {
        setup.layers = tactical_default_layers(setup.view_x, setup.view_y);
    }
    return setup;
}

std::string format_tactical_setup(const TacticalSetup& s) {
    std::string out = "# tactical battle set-up (docs/re/tactical-combat-screen.md)\n";
    out += std::format("viewer {}\nattacker {}\nview {} {}\n", s.viewer, s.attacker, s.view_x, s.view_y);
    out += std::format("layers {} {} {} {} {} {}\n", s.layers[0], s.layers[1], s.layers[2], s.layers[3], s.layers[4],
                       s.layers[5]);
    out += std::format("tick {}\nnebula {}\nselected {}\n", s.tick, s.nebula ? 1 : 0, s.selected);
    if (s.hover_x >= 0) {
        out += std::format("hover {} {}\n", s.hover_x, s.hover_y);
    }
    if (s.planet_type >= 0) {
        out += std::format("planet {} {}\n", s.planet_type, s.planet_size);
    }
    for (const TacticalShip& k : s.ships) {
        out += std::format("ship {} {} {} {} {} {} {} {} {}\n", k.slot, k.owner, k.colour, k.x, k.y, k.facing, k.hull,
                           k.picture, k.removed ? 1 : 0);
    }
    return out;
}

Expected<std::shared_ptr<const TacticalArt>, std::string> load_tactical_art(Assets& assets,
                                                                            const TacticalSetup& setup) {
    auto art = std::make_shared<TacticalArt>();
    std::string error;
    const auto fail = [&](const std::string& what) {
        if (error.empty()) {
            error = std::format("tactical screen: {}", what);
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
        art->palette = (*palette)->colours;
        art->pointer_images = *palette;
    } else {
        fail(palette.error());
    }
    if (auto fonts = assets.fonts()) {
        art->fonts = *fonts;
        art->language = assets.language();
    } else {
        fail(fonts.error());
    }
    art->panel = load(kCombatArchive, kEntryPanel);
    art->layers[0] = load(kCombatArchive, setup.nebula ? kEntryNebula : kEntrySpace);
    art->layers[1] = load(kCombatArchive, kEntryStars);
    art->layers[2] = load(kCombatArchive, kEntrySmallStars);
    for (std::size_t size = 0; size < art->rings.size(); ++size) {
        for (std::size_t frame = 0; frame < 4; ++frame) {
            auto ring = tactical_sprite(assets, kCombatArchive, kEntryRing + size, frame, {});
            if (ring) {
                art->rings[size][frame] = *ring;
            } else {
                fail(ring.error());
            }
        }
    }
    if (setup.planet_type >= 0) {
        const bool extra = setup.planet_type == kExtraStarPlanet;  // three pictures: map, portrait, palette (0x4a8d3)
        const std::size_t block = static_cast<std::size_t>(setup.planet_type) * kPlanetsPerType;
        const std::size_t on_map = block + (extra ? 0U : static_cast<std::size_t>(setup.planet_size));
        art->planet = load(kPlanetArchive, on_map);
        if (auto p = tactical_sprite(assets, kPlanetArchive, on_map, 0, {})) {
            art->planet_pixels = *p;
        } else {
            fail(p.error());
        }
        art->planet_portrait = load(kPlanetArchive, block + (extra ? 1U : 0U));
        if (auto p = assets.picture(kPlanetArchive, block + (extra ? 2U : 5U)); p && (*p)->palette) {
            put_part(art->palette, *(*p)->palette, 0);
        } else {
            fail(p ? "a planet palette picture has no palette part" : p.error());
        }
    }
    // The pictures of one ship (four engine frames) for its facing and side.
    const auto load_ship = [&](const TacticalShip& s) {
        const bool defender = s.owner != setup.attacker;
        const bool monster = s.colour == kMonsterColour;
        const std::size_t block = monster ? 0 : ship_block(static_cast<std::size_t>(s.colour)) * kShipsPerColour;
        for (std::int32_t anim = 0; anim <= 3; ++anim) {
            const auto key = ship_key(s, anim, defender);
            if (art->ships.contains(key)) {
                continue;
            }
            const TacticalSpriteChange change{key[4] != 0, key[5] != 0, defender ? kTacticalDefenderShift : 0};
            auto sprite = tactical_sprite(assets, monster ? kMonsterArchive : kShipArchive,
                                          block + static_cast<std::size_t>(s.picture),
                                          static_cast<std::size_t>(key[2] * 4 + anim), change);
            if (sprite) {
                art->ships.emplace(key, *sprite);
            } else {
                fail(sprite.error());
            }
        }
    };
    // The palette part of each side, from its own colour block (a captured ship keeps its picture, not its colours).
    const auto load_side = [&](std::int32_t owner, std::int32_t colour) {
        const bool monster = owner >= setup.others_from;
        const std::int32_t shift = owner != setup.attacker ? kTacticalDefenderShift : 0;
        if (!monster) {
            const std::uint8_t number = sim::picture_colour(colour).value_or(std::uint8_t{0});
            if (auto p = ship_colours(assets, kShipArchive, kShipsPerColour, kShipPaletteEntry, number); p && *p) {
                put_part(art->palette, **p, shift);
            } else {
                fail(p ? "a side has no palette picture" : p.error());
            }
            return;
        }
        const auto entry = static_cast<std::size_t>(owner - setup.others_from + 8 + kMonsterPalettes);
        if (auto p = assets.picture(kMonsterArchive, entry); p && (*p)->palette) {
            put_part(art->palette, *(*p)->palette, shift);
        } else {
            fail(p ? "a side has no palette picture" : p.error());
        }
    };
    std::map<std::int32_t, std::int32_t> sides = setup.sides;
    for (const TacticalShip& s : setup.ships) {
        if (s.slot > 0) {
            load_ship(s);
            sides.emplace(s.owner, s.colour);
        }
    }
    for (const auto& [owner, colour] : sides) {
        load_side(owner, colour);
    }
    if (setup.all_pictures) {  // every facing, and a captured ship in the colours of the other side
        for (TacticalShip s : setup.ships) {
            for (const auto& side : sides) {
                s.owner = side.first;
                for (s.facing = 0; s.slot > 0 && s.facing <= 16; ++s.facing) {
                    load_ship(s);
                }
            }
        }
        constexpr std::size_t kMapPalette = 0;
        std::shared_ptr<const formats::Vga6Palette> before = setup.screen_before;
        if (!before) {
            const auto map = assets.font_palette(kMapPalette);
            before = std::make_shared<formats::Vga6Palette>(map ? (*map)->colours : art->palette);
        }
        if (auto beams = load_tactical_beam_art(assets, art->palette, *before, setup.beams_black)) {
            art->beams = std::move(*beams);
        } else {
            fail(beams.error());
        }
        const bool monsters = std::ranges::any_of(
            setup.ships, [](const TacticalShip& s) { return s.slot > 0 && s.colour == kMonsterColour; });
        if (auto effects = load_tactical_effect_art(assets, art->palette, monsters)) {
            art->effects = std::move(*effects);
        } else {
            fail(effects.error());
        }
        const bool holes = std::ranges::any_of(setup.ships, &TacticalShip::makes_holes);
        if (auto devices = load_tactical_devices(assets, art->palette, holes)) {
            art->devices = std::move(*devices);
        } else {
            fail(devices.error());
        }
        if (const std::string wrong = load_tactical_auras(assets, *art); !wrong.empty()) {
            fail(wrong);
        }
        if (auto warning = load_warning_box_art(assets, art->palette)) {
            art->warning = std::move(*warning);
        } else {
            fail(warning.error());
        }
        // The colours of the beams are those of the blasts until the first volley.
        if (art->beams) {
            std::ranges::copy(art->beams->first_colours, art->palette.begin() + kBeamColours);
        }
    }
    if (!error.empty()) {
        OPENMOO2_LOG_WARN("ui", "battle screen: pictures not loaded: {}", error);
        return Unexpected<std::string>{error};
    }
    return std::shared_ptr<const TacticalArt>{std::move(art)};
}

std::shared_ptr<const render::Sprite> tactical_portrait(const TacticalArt& art, const TacticalSetup& setup, int ship,
                                                        std::optional<std::int32_t> facing) {
    if (ship == 0) {
        return art.planet_portrait;
    }
    for (TacticalShip s : setup.ships) {
        if (s.slot == ship) {
            s.facing = facing.value_or(s.facing);
            const auto it = art.ships.find(ship_key(s, 0, s.owner != setup.attacker));
            return it == art.ships.end() ? nullptr : it->second;
        }
    }
    return nullptr;
}

void draw_tactical_mover(Surface& surface, const TacticalArt& art, const TacticalSetup& setup,
                         const TacticalMover& mover) {
    for (TacticalShip s : setup.ships) {
        if (s.slot != mover.slot || s.slot == 0) {
            continue;
        }
        s.facing = mover.facing;
        const auto key = ship_key(s, ship_picture_frame(s, mover.tick), s.owner != setup.attacker);
        if (const auto it = art.ships.find(key); it != art.ships.end() && it->second) {
            draw_tactical_ship(surface, art, setup, s, *it->second,
                               {mover.x - setup.view_x * kTacticalCell, mover.y - setup.view_y * kTacticalCell},
                               mover.tick, setup.hidden == s.slot);
        }
    }
}

// The bare panel: black windows with scan lines behind the picture's holes, then the frame and the buttons.
void draw_tactical_panel_frame(Surface& panel, const TacticalArt& art) {
    for (const PanelWindow& w : kPanelWindows) {
        for (std::int32_t y = w.rect.y; y < w.rect.y + w.rect.h; ++y) {
            const bool line = y > w.rect.y && ((y % 2 != 0) == w.odd_rows);
            for (std::int32_t x = w.rect.x; x < w.rect.x + w.rect.w; ++x) {
                panel.pixels().put({x, y}, line ? kScanLineColour : kClearColour);
            }
        }
    }
    if (art.panel) {
        panel.draw(*art.panel, kTacticalPanelAt);
    }
}

void draw_tactical(Surface& surface, const TacticalArt& art, const TacticalSetup& setup) {
    surface.clear_clip();
    surface.set_palette(art.palette);
    surface.set_pointer_images(art.pointer_images);
    if (!setup.over_picture) {
        surface.fill(kClearColour);
    }
    const render::ClipRect map = tactical_map_clip(surface);
    surface.set_clip(map);

    // A canvas wider (#1015) or higher (#454) than the field has it in its middle.
    const bool narrow_field = setup.view_x < 0;
    const bool low_field = setup.view_y < 0;
    render::ClipRect field = map;
    if (narrow_field) {
        field.x1 = -setup.view_x * kTacticalCell;
        field.x2 = field.x1 + sim::kTacticalGridW * kTacticalCell - 1;
    }
    if (low_field) {
        field.y1 = -setup.view_y * kTacticalCell;
        field.y2 = field.y1 + sim::kTacticalGridH * kTacticalCell - 1;
    }

    // Three layers, each at its offset and the three wrapped copies (-640, -480): the nebula or space, the stars and
    // the small stars move at different speeds when the view scrolls. A larger canvas needs more copies to the right
    // and below.
    // The move boxes lie on the space or nebula picture, under the layers of stars (verified, 2026-12-20).
    const auto draw_legal_boxes = [&]() {
        for (const render::ClipRect& box : setup.legal_boxes) {
            for (std::int32_t y = box.y1; y <= box.y2 && y <= map.y2; ++y) {
                for (std::int32_t x = box.x1; x <= box.x2; ++x) {
                    surface.pixels().put({x, y}, setup.nebula ? 0 : kLegalBoxColour);
                }
            }
        }
    };
    for (std::size_t k = 0; k < kTacticalLayerCount; ++k) {
        if (k == 1) {
            draw_legal_boxes();
        }
        if (!art.layers[k] || setup.over_picture) {
            continue;
        }
        const std::int32_t x = setup.layers[2 * k];
        const std::int32_t y = setup.layers[2 * k + 1];
        if (k == 0) {  // beside a field smaller than the canvas there are only stars
            surface.set_clip(field);
        }
        for (std::int32_t top = y - kPictureH; top <= map.y2; top += kPictureH) {
            for (std::int32_t left = x - kPictureW; left <= map.x2; left += kPictureW) {
                surface.draw(*art.layers[k], {left, top});
            }
        }
        surface.set_clip(map);
    }
    // Where such a field ends.
    constexpr std::int32_t kDots = 4;
    for (const std::int32_t x : {field.x1 - 1, field.x2 + 1}) {
        for (std::int32_t y = field.y1; narrow_field && y <= field.y2; y += kDots) {
            surface.pixels().put({x, y}, kFieldEdgeColour);
        }
    }
    for (const std::int32_t y : {field.y1 - 1, field.y2 + 1}) {
        for (std::int32_t x = field.x1; low_field && x <= field.x2; x += kDots) {
            surface.pixels().put({x, y}, kFieldEdgeColour);
        }
    }

    if (setup.grid_lines) {
        draw_tactical_grid(surface, field);
    }
    draw_tactical_effects(surface, art, setup, setup.tick, setup.below);
    draw_tactical_tractors(surface, art, setup);
    if (setup.arcs_at) {
        draw_tactical_arcs(surface, art.fonts.get(), *setup.arcs_at, setup.arcs_facing, setup.arcs_class, art.language);
    }

    const auto cell_x = [&](std::int32_t x) { return (x - setup.view_x) * kTacticalCell; };
    const auto cell_y = [&](std::int32_t y) { return (y - setup.view_y) * kTacticalCell; };
    for (const TacticalShip& s : setup.ships) {
        if (s.removed || s.slot == setup.hidden) {
            continue;
        }
        if (cell_x(s.x) > map.x2 || cell_y(s.y) > map.y2) {
            continue;  // not a cell of it is in the view (0x33b19), though its picture may start a pixel earlier
        }
        if (s.slot == 0) {
            if (art.planet) {
                const bool offset = setup.planet_size == 2;
                surface.draw(*art.planet, {cell_x(s.x) + (offset ? 9 : 0), cell_y(s.y) + (offset ? 7 : 0)});
                if (const auto side = setup.sides.find(s.owner);
                    art.planet_pixels && side != setup.sides.end() && s.owner < setup.others_from) {
                    draw_battle_sign_beside(surface, *art.planet_pixels,  // the drawn one is packed, its edge unknown
                                            {cell_x(s.x) + (offset ? 9 : 0), cell_y(s.y) + (offset ? 7 : 0)},
                                            static_cast<std::size_t>(side->second));
                }
            }
            continue;
        }
        const bool defender = s.owner != setup.attacker;
        const auto key = ship_key(s, ship_picture_frame(s, setup.tick), defender);
        if (const auto it = art.ships.find(key); it != art.ships.end() && it->second) {
            draw_tactical_ship(surface, art, setup, s, *it->second, {cell_x(s.x), cell_y(s.y)}, setup.tick, false);
        }
    }

    // The ring round the selected ship of the viewer.
    if (setup.ring && setup.selected > 0 && setup.selected != setup.hidden) {
        for (const TacticalShip& s : setup.ships) {
            if (s.slot != setup.selected || s.removed || s.owner != setup.viewer) {
                continue;
            }
            const std::int32_t step = access_look().calm ? 0 : wrap(setup.tick / 2, 4);
            const auto& ring = art.rings[ring_size(s.hull)][static_cast<std::size_t>(step)];
            if (ring) {
                const render::Point o = ring_offset(s.hull);
                surface.draw(*ring, {cell_x(s.x) + o.x, cell_y(s.y) + o.y});
            }
        }
    }

    // With `signs`: the shapes once more, over the ring and over a neighbour's picture.
    if (access_look().signs) {
        for (const TacticalShip& s : setup.ships) {
            if (s.removed || s.slot == setup.hidden || s.slot == 0) {
                continue;
            }
            const auto key = ship_key(s, ship_picture_frame(s, setup.tick), s.owner != setup.attacker);
            if (const auto it = art.ships.find(key); it != art.ships.end() && it->second) {
                draw_tactical_ship_sign(surface, art, setup, s, *it->second, {cell_x(s.x), cell_y(s.y)});
            }
        }
    }

    // The pointer's cell: a box of the ship's size (clipped to the map).
    if (setup.hover_x >= 0 && setup.hover_y >= 0 && setup.hover_x * kTacticalCell <= map.x2 &&
        setup.hover_y * kTacticalCell <= map.y2) {
        const std::int32_t x0 = setup.hover_x * kTacticalCell;
        const std::int32_t y0 = setup.hover_y * kTacticalCell;
        const std::int32_t size = setup.hover_size * kTacticalCell;
        for (std::int32_t k = 0; k < size; ++k) {
            for (const render::Point p : {render::Point{x0 + k, y0}, render::Point{x0 + k, y0 + size - 1},
                                          render::Point{x0, y0 + k}, render::Point{x0 + size - 1, y0 + k}}) {
                if (p.y <= map.y2 && p.x <= map.x2) {
                    surface.pixels().put(p, kCellBoxColour);
                }
            }
        }
    }
    surface.clear_clip();

    draw_on_tactical_panel(surface, [&art](Surface& panel) { draw_tactical_panel_frame(panel, art); }, true);
}

namespace {
// A record's cloak, hold and held ship, as the screen shows them.
void read_devices(TacticalShip& ship, const sim::RecordTable& S, int i) {
    constexpr int kFree = 0xFF, kHalf = 1, kHidden = 4, kAppearing = 5;
    const int cloak = S.u8(i, sim::sf::cloak_state);
    ship.cloak = cloak == kHidden                        ? TacticalShip::Cloak::hidden
                 : cloak == kHalf || cloak == kAppearing ? TacticalShip::Cloak::half
                                                         : TacticalShip::Cloak::none;
    using Hold = TacticalShip::Hold;
    if (S.u8(i, sim::sf::stasis_by) != kFree) {
        ship.hold = Hold::field;
    } else if (S.i16(i, sim::sf::web_damage) > 0) {
        ship.hold = Hold::web;
    } else if (S.u8(i, sim::sf::black_hole_by) != kFree) {
        ship.hold = S.u8(i, sim::sf::vortex_turns) == 1 ? Hold::closing_hole : Hold::hole;
    }
    const int held = S.u8(i, sim::sf::tractor_target);
    ship.tractor = held == kFree ? -1 : held;
    for (int k = 0; k < 8; ++k) {
        ship.makes_holes = ship.makes_holes || S.i16(i, sim::sf::weapon(k, sim::sf::w_id)) == sim::kWeaponVortex;
    }
}

// The glasses of two weapons and of a colony's defence of the second kind are made at the start of a battle with
// somebody who has them; that leaves the entries 144..175 black (0x48418, 0x48887, 0x489c8).
bool beams_start_black(const sim::CombatState& c) {
    constexpr int kFleetShip = 0x1E, kSecondGlass = 0x26, kColonyDefence = 0x160;
    if (c.colony_slot >= 0 && c.colony_slot < c.colony_tab.count() &&
        c.colony_tab.u8(c.colony_slot, kColonyDefence) != 0) {
        return true;
    }
    for (int i = 1; i < c.count && i < c.ships.count(); ++i) {
        // the bases of a colony are not asked, only the ships of fleets and the defence of the extra star
        const bool asked = c.ships.i16(i, kFleetShip) >= 0 || c.colony_slot < 0;
        for (int k = 0; asked && k < 8; ++k) {
            const int weapon = c.ships.i16(i, sim::sf::weapon(k, sim::sf::w_id));
            if (weapon == sim::kWeaponVortex || weapon == kSecondGlass) {
                return true;
            }
        }
    }
    return false;
}
}  // namespace

TacticalSetup tactical_setup_from_state(const sim::TacticalState& state, std::int32_t viewer) {
    const sim::CombatState& c = state.combat;
    TacticalSetup s;
    s.viewer = viewer;
    s.attacker = c.attacker_player;
    s.view_x = state.view_x;
    s.view_y = state.view_y;
    // The state keeps the offsets as words 0x19188c, 0x19188a, 0x191886, 0x191884, 0x191880, 0x191882; the set-up
    // as layer 1 x, y, layer 2 x, y, layer 3 x, y (0x191880, 0x191882, 0x191886, 0x191884, 0x19188c, 0x19188a).
    const auto& l = state.layer;
    s.layers = {l[4], l[5], l[2], l[3], l[0], l[1]};
    s.layers_given = true;
    s.nebula = c.nebula != 0;
    s.beams_black = beams_start_black(c);
    s.all_pictures = true;
    s.selected = state.current >= 0 && state.current < c.count ? state.current : -1;
    s.ring = s.selected < 0 || !tactical_computer_plays(state, s.selected);
    s.sees_cloaked = s.selected >= 0 && c.ships.u8(s.selected, sim::sf::owner) == viewer;
    if (c.colony_slot >= 0 && c.colony_slot < c.colony_tab.count()) {
        const int planet = c.colony_tab.u16(c.colony_slot, 2);
        if (planet < state.planets.count()) {
            s.planet_type = state.planets.u8(planet, 8);
            s.planet_size = state.planets.u8(planet, 5);
        }
    } else if (c.count > 0 && c.ships.u8(0, sim::sf::removed) == 0) {
        s.planet_type = kExtraStarPlanet;  // a planet without a colony; all other battles without one remove slot 0
        s.planet_size = 2;
    }
    const sim::EmpireLayout& layout = sim::layout_of(c.players);
    s.others_from = layout.special_base;
    const auto side_colour = [&c, &layout](int side) -> std::int32_t {
        constexpr int kColour = 0x26;
        return !layout.special(side) && side < c.players.count()
                   ? sim::colour_picture(sim::empire_colour(c.players.u8(side, kColour)))
                   : 0;
    };
    s.sides = {{c.attacker_player, side_colour(c.attacker_player)},
               {c.defender_player, side_colour(c.defender_player)}};
    for (int i = 0; i < c.count && i < c.ships.count(); ++i) {
        TacticalShip t;
        t.slot = i;
        t.owner = c.ships.u8(i, sim::sf::owner);
        t.x = c.ships.u8(i, sim::sf::grid_x);
        t.y = c.ships.u8(i, sim::sf::grid_y);
        t.facing = c.ships.u8(i, 0x23);
        t.hull = c.ships.u8(i, sim::sf::hull_class);
        t.picture = c.ships.i16(i, 0xC4);
        // The pictures are those of the side that built the ship.
        const int builder = c.ships.u8(i, sim::sf::original_owner);
        if (i > 0 && (layout.special(builder) || t.picture == kGuardianPicture)) {
            t.colour = kMonsterColour;
            t.picture = t.picture == kGuardianPicture ? kGuardianEntry : t.picture;
        } else {
            t.colour = side_colour(builder);
        }
        t.monster = i > 0 && layout.from_monsters(builder);
        constexpr int kDone = 4;
        t.still = (c.ships.u8(i, sim::sf::flag_48) & kDone) != 0 || c.ships.u8(i, sim::sf::departed) != 0;
        t.removed = c.ships.u8(i, sim::sf::removed) != 0;
        constexpr int kFree = 0xFF;
        t.charged = c.ships.i16(i, sim::sf::absorbed_energy) > 0 && c.ships.i16(i, sim::sf::web_damage) == 0 &&
                    c.ships.u8(i, sim::sf::stasis_by) == kFree && c.ships.u8(i, sim::sf::black_hole_by) == kFree;
        if (i > 0) {
            read_devices(t, c.ships, i);
        }
        s.ships.push_back(t);
    }
    return s;
}

std::int32_t tactical_human_side(const sim::TacticalState& state) {
    const sim::CombatState& c = state.combat;
    constexpr int kHuman = 0x64;
    const auto human = [&c](int side) {
        return sim::layout_of(c.players).empire(side) && c.players.u8(side, sim::pf::control) == kHuman;
    };
    return !human(c.attacker_player) && human(c.defender_player) ? c.defender_player : c.attacker_player;
}

namespace {
std::int32_t cell_of(std::int32_t pixel) {
    return pixel < 0 ? -1 : pixel / kTacticalCell;
}
}  // namespace

render::Point tactical_cell(const sim::TacticalState& state, render::Point at, std::optional<render::Point> corner,
                            std::int32_t hot) {
    const render::Point first = corner.value_or(render::Point{state.view_x, state.view_y});
    return {cell_of(at.x + hot) + first.x, cell_of(at.y + hot) + first.y};
}

TacticalPick tactical_pick(const sim::TacticalState& state, render::Point at, std::optional<render::Point> corner,
                           std::int32_t hot, bool stacks) {
    constexpr std::int32_t kStackReach = 4;  // a missile or fighter group is caught this far from its place
    using What = TacticalPick::What;
    const render::Point view = corner.value_or(render::Point{state.view_x, state.view_y});
    const sim::RecordTable& S = state.combat.ships;
    const sim::RecordTable& K = state.combat.stacks;
    TacticalPick p;
    for (int m = 0; stacks && m < sim::kTacticalStacks && m < K.count(); ++m) {
        const std::int32_t dx = K.i16(m, sim::mf::x) - view.x * kTacticalCell - (at.x + hot);
        const std::int32_t dy = K.i16(m, sim::mf::y) - view.y * kTacticalCell - (at.y + hot);
        if (K.i16(m, sim::mf::weapon) > 0 && std::abs(dx) <= kStackReach && std::abs(dy) <= kStackReach) {
            return {What::stack, m, K.i16(m, sim::mf::x) / kTacticalCell, K.i16(m, sim::mf::y) / kTacticalCell};
        }
    }
    const auto value = [&state](int x, int y) -> int {
        if (x < 0 || y < 0 || x >= sim::kTacticalGridW || y >= sim::kTacticalGridH) {
            return sim::kGridEmpty;
        }
        return state.grid[static_cast<std::size_t>(x) * sim::kTacticalGridH + static_cast<std::size_t>(y)];
    };
    const bool known = state.current >= 0 && state.current < state.combat.count;
    if (known && state.scan + state.boarding == 0) {
        // The cell a ship flies to is its top-left one: the pointer holds a larger ship at its middle.
        const std::int32_t half = static_cast<std::int32_t>(ring_size(S.u8(state.current, sim::sf::hull_class))) * 10;
        const int x = cell_of(at.x + hot - half);
        const int y = cell_of(at.y + hot - half);
        if (x >= 0 && y >= 0 && value(x + view.x, y + view.y) == sim::kGridLegal) {
            return {What::move, -1, x + view.x, y + view.y};
        }
    }
    const render::Point c = tactical_cell(state, at, view, hot);
    p.x = c.x;
    p.y = c.y;
    const auto ship_at = [&](int x, int y) {
        const int v = value(x, y);
        return v >= 0 && v < state.combat.count && S.u8(v, sim::sf::removed) == 0 ? v : -1;
    };
    p.index = ship_at(p.x, p.y);
    if (p.index < 0 && known) {
        const int v = ship_at(cell_of(at.x) + view.x, cell_of(at.y) + view.y);
        if (v >= 0 && S.u8(v, sim::sf::owner) == S.u8(state.current, sim::sf::owner)) {
            p.index = v;  // under the original's arrow, which has its hot point at the corner
        }
    }
    p.what = p.index >= 0 ? What::ship : What::nothing;
    return p;
}

TacticalScreen::TacticalScreen(TacticalSetup setup, std::shared_ptr<const TacticalArt> art,
                               std::unique_ptr<TacticalRun> run)
    : setup_(std::move(setup)),
      camera_(std::make_unique<TacticalCamera>()),
      art_(std::move(art)),
      run_(std::move(run)) {
    if (!run_) {
        given_ = setup_;
    } else if (run_->moves) {
        run_->moves->state = &run_->state;  // a loaded battle can be saved before its first tick
    }
}

TacticalScreen::~TacticalScreen() {
    if (run_ && run_->moves) {
        run_->moves->state = nullptr;
    }
}

std::function<void()> keep_open_boxes(TacticalRun& run, int open) {
    if (open <= 0) {
        return {};
    }
    return [&run] {
        run.battle->on_event([&run](const sim::TacticalEvent& event, const sim::TacticalState& state) {
            using Kind = sim::TacticalEvent::Kind;
            if (event.kind == Kind::boarding || event.kind == Kind::raid || event.kind == Kind::control) {
                run.open_boxes.emplace_back(event, state);
            }
        });
    };
}

// How many boxes still wait (#548) and which ships are to wait (#1154), for a save. Before the battle has started the
// number is that of the loaded save, which start() still needs: a new screen hears its canvas and its pointer before
// that (#1091).
void TacticalScreen::note_boxes() {
    if (battle_ && run_ && run_->moves) {
        run_->moves->open_boxes = player_ ? player_->open_boxes() : 0;
        run_->moves->to_wait = to_pass_;
    }
}

// Writes down what changes the battle, for a save (#439).
void TacticalScreen::note_move(const sim::TacticalMove& move) {
    if (run_->moves) {
        run_->moves->add(move);
    }
}

render::Size TacticalScreen::largest_canvas() const noexcept {
    return kTacticalLargestCanvas;
}
bool TacticalScreen::shows_more(render::Size /*canvas*/, render::Size than) const {
    return battle_shows_more(than);
}

void TacticalScreen::canvas_changed() {
    camera_->set_size({canvas_width(), canvas_height()});
    if (!run_) {
        setup_ = given_;
        camera_->place(setup_);
    } else if (!animating()) {
        update();
    }
    look_at_light_ = true;  // with the next step: a picture that is only drawn moves nothing
}

void TacticalScreen::pointer_changed() {
    if (run_ && !animating()) {
        update();  // the box of the cell under the pointer
    }
}

TacticalPick TacticalScreen::pick(render::Point at, std::int32_t from_mouse) const {
    if (light_on_field() && mouse_ && at == *mouse_) {  // the light says itself what it is on
        const BattleAim aim = light_aim();
        using What = TacticalPick::What;
        const What what = aim.what == BattleAim::What::move    ? What::move
                          : aim.what == BattleAim::What::stack ? What::stack
                          : aim.index >= 0                     ? What::ship
                                                               : What::nothing;
        return {what, aim.index, what == What::nothing ? light().cell.x : aim.to.x,
                what == What::nothing ? light().cell.y : aim.to.y};
    }
    // fix.combat.modes_hold_fire: SCAN and BOARD are for ships, also below missiles.
    const bool stacks = !run_->options.modes_hold_fire || run_->state.scan + run_->state.boarding == 0;
    TacticalPick p = tactical_pick(run_->state, at, camera_->corner(run_->state), from_mouse, stacks);
    // The original tells everything about a cloaked ship (#470); the Remake keeps it hidden.
    if (p.what == TacticalPick::What::ship && run_->comforts != nullptr && run_->comforts->battle_hide_cloaked &&
        battle_ship_cloaked(run_->state, p.index, setup_.viewer)) {
        p.what = TacticalPick::What::nothing;
        p.index = -1;
    }
    return p;
}

// The tiles of the panel at this width with the settings as they are now.
BattleTilePlan TacticalScreen::tiles() const {
    return run_ && run_->comforts != nullptr ? battle_tiles_for(canvas_width(), *run_->comforts) : BattleTilePlan{};
}

void TacticalScreen::open_next_tab(bool own) {
    open_tabs_.next(tiles(), own);
}

bool TacticalScreen::playable() const noexcept {
    return run_ && run_->combat != nullptr && run_->rules != nullptr && !ended_;
}

bool TacticalScreen::box_waiting() const noexcept {
    return player_ && !player_->empty() && frame_shown_ && player_->front().modal;
}

bool TacticalScreen::animating() const noexcept {
    return player_ && !player_->empty();
}

bool TacticalScreen::waiting() const {
    return battle_ && !ended_ && !animating() && battle_->waiting();
}

// Whose AUTO the button switches: the viewer's; with two people at one computer that of the one whose ship the computer
// moves now, as in the original (0x29616).
int TacticalScreen::auto_side() const noexcept {
    const sim::TacticalState& s = run_->state;
    return s.side_auto == 1 && tactical_human_ship(s) ? s.combat.ships.u8(s.current, sim::sf::owner) : setup_.viewer;
}

bool TacticalScreen::auto_on() const noexcept {
    if (!run_ || !battle_) {
        return false;
    }
    const sim::TacticalState& s = run_->state;
    return (auto_side() == s.combat.attacker_player ? s.auto_attacker : s.auto_defender) == 1;
}

// Makes the battle on the run's state and wires the animation player and the screen's switches.
void TacticalScreen::start() {
    TacticalRun& r = *run_;
    const bool goes_on = r.battle != nullptr;
    if (goes_on) {  // after loading
        battle_ = std::move(r.battle);
        rounds_ = r.rounds;
        looked_after_ = r.state.current;  // the view is the saved one
        to_pass_ = r.moves ? r.moves->to_wait : std::vector<int>{};
        camera_->restore(r.moves ? r.moves->camera : sim::TacticalCameraMemory{});
    } else {
        battle_ = std::make_unique<sim::TacticalBattle>(r.state, *r.combat, *r.rules, r.pictures, r.options);
        battle_->on_colony_hits(r.colony_hits);
    }
    options_.switches[TacticalSwitch::speed] = r.state.super_fast == 1;
    options_.switches[TacticalSwitch::missile_warning] = r.state.impact_test == 1;
    options_.switches[TacticalSwitch::shields] = r.state.saved_cc == 1;
    options_.switches[TacticalSwitch::legal_boxes] = r.legal_boxes;
    options_.switches[TacticalSwitch::grid] = r.grid;
    if (r.animations) {
        player_ = std::make_unique<TacticalPlayer>([this](const sim::TacticalState& state) {
            TacticalSetup next =
                tactical_setup_at(state, setup_.viewer, by_light_ ? std::nullopt : mouse_, camera_.get(), hot());
            apply_switches(next, state);
            return next;
        });
        player_->set_beam_art(art_ ? art_->beams : nullptr);
        player_->set_effect_art(art_ ? art_->effects : nullptr);
        if (goes_on) {
            player_->goes_on();
        }
        // The boxes that waited when the game was saved show again; their animations do not.
        for (const auto& [event, state] : r.open_boxes) {
            player_->record(camera_->shown(event, state), state);
        }
        player_->keep_boxes(r.moves ? r.moves->open_boxes : 0);
        battle_->on_event([this](const sim::TacticalEvent& event, const sim::TacticalState& state) {
            camera_->follow(event, state);
            player_->record(camera_->shown(event, state), state);
        });
    } else {
        battle_->on_event({});
    }
    r.open_boxes.clear();
    show_pace();
    if (r.wait_for_auto) {
        r.state.auto_attacker = 1;
        r.state.auto_defender = 1;
    }
    apply_switches(setup_, r.state);
    OPENMOO2_LOG_DEBUG("ui", "battle screen: battle starts, viewer {}, animations {}, waits for AUTO {}", setup_.viewer,
                       r.animations, r.wait_for_auto);
    if (r.result != 0 || rounds_ >= r.max_rounds) {  // over before the save: only its last box was still to be seen
        result_ = r.result;
        finish_if_over();
    }
    note_boxes();
}

TacticalSetup tactical_setup_at(const sim::TacticalState& s, std::int32_t viewer, std::optional<render::Point> mouse,
                                const TacticalCamera* camera, std::int32_t hot) {
    TacticalSetup next = tactical_setup_from_state(s, viewer);
    if (camera != nullptr) {
        camera->place(next, s);
    }
    const bool known = s.current >= 0 && s.current < s.combat.count;
    if (known && s.current > 0 && s.saved_cc == 1) {  // the shield switch; the rules turn it off during a flight
        const sim::RecordTable& S = s.combat.ships;
        next.arcs_class = S.u8(s.current, sim::sf::hull_class);
        const std::int32_t half = (static_cast<std::int32_t>(ring_size(next.arcs_class)) + 1) * kTacticalCell / 2;
        next.arcs_at = render::Point{(S.u8(s.current, sim::sf::grid_x) - next.view_x) * kTacticalCell + half,
                                     (S.u8(s.current, sim::sf::grid_y) - next.view_y) * kTacticalCell + half};
        next.arcs_facing = S.u8(s.current, 0x23);
    }
    const std::int32_t rows = camera != nullptr ? camera->map_height() : kTacticalPanelAt.y;
    if (!known || !mouse || mouse->y >= rows || s.combat.ships.u8(s.current, sim::sf::owner) != viewer) {
        return next;
    }
    if (const TacticalPick p = tactical_pick(s, *mouse, render::Point{next.view_x, next.view_y}, hot);
        p.what == TacticalPick::What::move) {
        next.hover_x = p.x - next.view_x;
        next.hover_y = p.y - next.view_y;
        next.hover_size = static_cast<std::int32_t>(ring_size(s.combat.ships.u8(s.current, sim::sf::hull_class))) + 1;
    }
    return next;
}

// The Remake's comfort: when the turn of another ship of a player comes and it is not clearly in the picture, the view
// goes to it, as with a click on its portrait. The original does this only for the first ship of a side's turn, or with
// ship initiative (0x455a4). An order like the player's own, so saves and recordings know it. True: it was given.
bool TacticalScreen::bring_into_view() {
    if (!waiting() || run_->comforts == nullptr || !run_->comforts->battle_follow) {
        return false;
    }
    const sim::TacticalState& s = run_->state;
    if (s.current == looked_after_ || std::ranges::find(to_pass_, s.current) != to_pass_.end()) {
        return false;  // seen to, or it only passes its turn on
    }
    looked_after_ = s.current;
    if (camera_->clearly_shows_current(s)) {
        return false;
    }
    OPENMOO2_LOG_DEBUG("ui", "battle screen: the view goes to ship {}, whose turn has come", s.current);
    static_cast<void>(show_current());
    return true;
}

// The drawn set-up follows the state.
void TacticalScreen::update() {
    const sim::TacticalState& s = run_->state;
    if (waiting()) {
        setup_.viewer = s.combat.ships.u8(s.current, sim::sf::owner);  // two players at one computer take turns
    }
    const std::int32_t tick = setup_.tick;
    if (battle_) {
        camera_->settle(s);
        if (bring_into_view()) {
            return;  // the order has brought the screen up to date
        }
        if (follow_turn()) {
            return;  // so has this one
        }
        if (run_->moves) {
            run_->moves->camera = camera_->memory();
        }
    }
    setup_ = tactical_setup_at(s, setup_.viewer, waiting() && !by_light_ ? mouse_ : std::nullopt, camera_.get(), hot());
    setup_.tick = tick;
    note_boxes();
    if (player_) {
        setup_.portrait_facing = player_->portrait_facing(s.current);
    }
    apply_switches(setup_, s);
}

void TacticalScreen::close_box_sound() {
    if (run_ && run_->sound && player_ && !player_->empty() && player_->front().boarding &&
        !player_->front().boarding->control) {
        run_->sound({.effect = audio::Effect::boarding, .kind = audio::EffectOrder::Kind::fade});
    }
}

render::Point TacticalScreen::shown_view() const {
    const TacticalSetup& s = animating() && player_->front().scene ? player_->front().scene->setup : setup_;
    return {s.view_x, s.view_y};
}

// With AUTO the view goes to a ship that shoots, and back to its target after a moment: seen as a flash, and several in
// a second with fast animations. With "Epilepsy friendly" each place is seen for a third of a second at the least
// (#2876, #2924); only what comes with another view, or may bring one, waits for it.
bool TacticalScreen::view_rests() const noexcept {
    constexpr std::uint32_t kLeast = 20;  // ticks
    return soft_effects() && seen_view_ && access_clock() - view_came_ < kLeast;
}

// After each tick: when the view that is seen has jumped. The first one of a battle counts, too.
void TacticalScreen::note_view() {
    if (const render::Point now = shown_view(); !seen_view_ || *seen_view_ != now) {
        view_came_ = access_clock();
        seen_view_ = now;
    }
}

// Shows the next frame of the animations when the one on the screen has had its time.
void TacticalScreen::show_next_frame() {
    if (frame_shown_) {
        if (player_->front().modal || (frame_until_ >= 0 && timer_ < frame_until_)) {
            return;  // a box waits for its click (handle)
        }
        if (const TacticalFrame* next = player_->next();
            view_rests() && (next == nullptr || !next->scene ||
                             render::Point{next->scene->setup.view_x, next->scene->setup.view_y} != *seen_view_)) {
            return;
        }
        close_box_sound();
        player_->pop();
        frame_shown_ = false;
    }
    if (player_->empty()) {
        if (run_->fade_after_animation && run_->sound) {
            for (const auto& fade : player_->take_fades()) {
                run_->sound(fade);
            }
        }
        setup_.tick = player_->tick();
        look_at_light_ = true;  // what was shown may have moved the view
        update();
        return;
    }
    const TacticalFrame& frame = player_->front();
    frame_shown_ = true;
    frame_until_ = frame.wait > 0 ? timer_ + frame.wait : -1;
    if (frame.modal) {
        box_rest_.begin(ticks_, true);
    }
    if (run_->sound) {
        for (audio::EffectOrder order : frame.effects) {
            if (order.spot && frame.scene) {  // by the view this picture is drawn in, in the window of now
                TacticalSetup seen = frame.scene->setup;
                const render::Size canvas{canvas_width(), canvas_height()};
                TacticalCamera::fit(seen, frame.scene->state, canvas);
                order.place = audio::place_in_picture(order.spot->x - seen.view_x * kTacticalCell,
                                                      order.spot->y - seen.view_y * kTacticalCell, canvas.w,
                                                      kTacticalMapClip.y2 + 1 + canvas.h - kScreenSize.h);
            }
            run_->sound(order);
        }
    }
}

// Tells the turn once that the battle has ended.
void TacticalScreen::finish_if_over() {
    TacticalRun& r = *run_;
    const std::string unsupported = battle_->unsupported();
    ended_ = ended_ || result_ != 0 || rounds_ >= r.max_rounds || !unsupported.empty();
    if (ended_ && r.on_end) {
        OPENMOO2_LOG_INFO("ui", "battle screen: battle over, result {} ({}) after {} rounds, stopped by '{}'", result_,
                          sim::winner_words(result_), rounds_, unsupported);
        const auto tell = std::move(r.on_end);
        r.on_end = nullptr;
        tell(r, result_, rounds_, unsupported);
    }
}

// The computer's ships: one after the other with a pause; with AUTO a whole round at a time.
void TacticalScreen::advance() {
    if (!battle_) {
        if (run_->wait_for_auto) {
            return;
        }
        start();
    }
    if (animating()) {
        show_next_frame();
        if (animating() || fast_ || battle_->waiting()) {
            return;
        }  // the computer goes on at once: no picture between the ships that the original does not have
    }
    if (ended_) {
        return;
    }
    if (player_) {
        player_->enable(!fast_);
        player_->set_tick(setup_.tick);
    }
    pass_on();
    if (animating()) {
        return;
    }
    if (battle_->waiting()) {
        fast_ = false;
        wait_ = 0;
        scroll_at_edge();
        update();
        return;
    }
    if (player_ && !fast_ && view_rests()) {
        return;  // the next ship may take the view along
    }
    const bool whole_round = auto_on() && (!player_ || fast_);
    if (!fast_ && !player_ && ++wait_ < (whole_round ? kTacticalTicksPerRound : kTacticalTicksPerShip)) {
        return;
    }
    wait_ = 0;
    const sim::CombatState& c = run_->state.combat;
    const auto ships = c.ships.bytes();
    const auto stacks = c.stacks.bytes();
    // With the animations on, what is to be seen comes as their frames, also over the end of a round.
    const bool framed = player_ && !fast_ && run_->state.effects != 0;
    while (battle_->unsupported().empty()) {
        looked_after_ = light_turn_ = -1;
        note_move({.kind = sim::TacticalMove::Kind::step});
        const auto step = battle_->step();
        if (step == sim::TacticalBattle::Step::round_over) {
            result_ = battle_->round_result();
            ++rounds_;
            to_pass_.clear();
            finish_if_over();
            if (framed && !ended_ && !animating()) {
                continue;
            }
            break;
        }
        // A step that shows nothing (a ship that cannot act, the start of a side's turn) needs no pause.
        const bool seen = !framed && (ships != c.ships.bytes() || stacks != c.stacks.bytes());
        if (step == sim::TacticalBattle::Step::waiting || animating() || (seen && !whole_round && !fast_)) {
            break;
        }
    }
    finish_if_over();
    pass_on();
    update();
}

// One screen tick: timer, options panel, animations or the next ships; pops when the turn may go on.
Transition TacticalScreen::tick() {
    scan_open_ = false;  // only the uppermost screen gets ticks: the window is closed
    box_target_.reset();
    ++ticks_;
    const auto timer = static_cast<std::int32_t>(ticks_ * kTimerTicksPer100Seconds / (kScreenTicksPerSecond * 100));
    if (timer != timer_ && !animating()) {
        ++setup_.tick;  // the screen is drawn once per timer tick while nothing happens
    }
    timer_ = timer;
    options_.step();
    if (animating() && !playable()) {
        show_next_frame();  // the last animations of a battle that has ended
    } else if (playable()) {
        advance();
    }
    note_view();
    if (ended_ && !animating() && run_ && run_->in_turn && ++since_end_ >= run_->close_after) {
        OPENMOO2_LOG_DEBUG("ui", "battle screen: closes, the turn goes on");
        return Transition::pop();  // the turn goes on
    }
    return Transition::stay();
}

// The view moves while the pointer is at the edge of the screen, faster after a moment (0x49a41).
void TacticalScreen::scroll_at_edge() {
    constexpr std::int64_t kTicksPerPass = 4;
    constexpr std::int32_t kEdge = 5;
    int dx = 0;
    int dy = 0;
    if (mouse_ && !pointer_away_ && !by_light_) {
        dx = mouse_->x < kEdge ? -1 : (mouse_->x >= canvas_width() - kEdge + 1 ? 1 : 0);
        dy = mouse_->y < kEdge ? -1 : (mouse_->y >= canvas_height() - kEdge + 1 ? 1 : 0);
    }
    const render::Point way = way_left({dx, dy});
    if (way == render::Point{}) {
        scrolled_ = 0;
        return;
    }
    if (ticks_ % kTicksPerPass != 0) {
        return;
    }
    ++scrolled_;
    const int cells = scrolled_ < 3 ? 1 : (scrolled_ < 5 ? 2 : 3);
    scroll_by({way.x * cells, way.y * cells});
}

// What is left of a way of the view: nothing where the field ends.
render::Point TacticalScreen::way_left(render::Point way) const {
    const auto [left, top] = camera_->corner(run_->state);
    return {(way.x < 0 && left <= 0) || (way.x > 0 && left >= camera_->max_left()) ? 0 : way.x,
            (way.y < 0 && top <= 0) || (way.y > 0 && top >= camera_->max_top()) ? 0 : way.y};
}

void TacticalScreen::scroll_by(render::Point cells) {
    const sim::TacticalState& s = run_->state;
    const render::Point way = way_left(cells);
    if (way == render::Point{}) {
        return;
    }
    const render::Point along = camera_->scroll(way, s);
    if (along != render::Point{}) {
        const sim::TacticalOrder scroll{sim::TacticalOrder::Kind::scroll, along.x, along.y};
        note_move({.kind = sim::TacticalMove::Kind::order, .order = scroll});
        battle_->order(scroll);
    }
    camera_->remember(s);
}

// A notice box with one of the panel's messages.
Transition TacticalScreen::notice(int message) {
    if (message < 0 || !run_->panel) {
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "battle screen: notice {} shown", message);
    const TacticalPanelArt& art = *run_->panel;
    return Transition::push(std::make_unique<NoticeBoxScreen>(art.notice, art.fonts, art.texts.message(message)));
}

Transition TacticalScreen::own_notice(std::string_view text) {
    if (!run_->panel) {
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "battle screen: own notice shown: {}", text);
    return Transition::push(
        std::make_unique<NoticeBoxScreen>(run_->panel->notice, run_->panel->fonts, std::string{text}));
}

// The reasons against a boarding stand in the red-lit warning box (0x45a53, 0x45b99, 0x45bd1), all others in a notice.
Transition TacticalScreen::refused(sim::TacticalRefusal refusal, bool also_hard) {
    if (const std::string_view own = own_refusal_text(refusal, run_->language); !own.empty()) {
        return own_notice(own);
    }
    const int message = tactical_refusal_message(refusal);
    if (message >= tm::board_monster && message <= tm::board_hard_shield && run_->panel && art_ && art_->warning) {
        const TacticalPanelArt& art = *run_->panel;
        auto box = std::make_unique<WarningBoxScreen>(art_->warning, art.fonts, art.texts.message(message));
        if (also_hard) {
            box->set_next(art.texts.message(tm::board_hard_shield));
        }
        return Transition::push(std::move(box));
    }
    return notice(message);
}

// A YES / NO question before an order is given.
// `weighs`: every question whose YES costs something, also after a click.
Transition TacticalScreen::ask(std::string question, const sim::TacticalOrder& order, bool close_options, bool weighs) {
    if (!run_->panel) {
        return Transition::stay();
    }
    const TacticalPanelArt& art = *run_->panel;
    OPENMOO2_LOG_DEBUG("ui", "battle screen: asks before the order '{}'", sim::format_tactical_order(order));
    auto box = std::make_unique<ConfirmBoxScreen>(
        art.confirm, art.fonts, std::move(question),
        [this, order, close_options](bool yes) {
            OPENMOO2_LOG_DEBUG("ui", "battle screen: question for '{}' answered {}", sim::format_tactical_order(order),
                               yes ? "yes" : "no");
            if (yes) {
                if (close_options) {
                    options_.close();  // the original slides the panel away before the ship is destroyed
                }
                this->order(order);
            }
        },
        box_text_base(kQuestionKindBase, 0));
    if (weighs) {
        box->set_weighs();
    }
    return Transition::push(std::move(box));
}

// Gives the battle an order of the player and shows what came of it.
Transition TacticalScreen::order(const sim::TacticalOrder& order) {
    if (!waiting()) {
        OPENMOO2_LOG_DEBUG("ui", "battle screen: order '{}' ignored, no ship waits for one",
                           sim::format_tactical_order(order));
        return Transition::stay();
    }
    if (player_) {
        player_->enable(true);
        player_->set_tick(setup_.tick);
    }
    note_move({.kind = sim::TacticalMove::Kind::order, .order = order});
    const sim::TacticalRefusal refusal = sim::give_order(*battle_, order);
    if (order.kind == sim::TacticalOrder::Kind::look && refusal == sim::TacticalRefusal::none) {
        camera_->look({order.a, order.b}, run_->state);
    }
    if (order.kind != sim::TacticalOrder::Kind::look && order.kind != sim::TacticalOrder::Kind::scroll &&
        order.kind != sim::TacticalOrder::Kind::weapon_state) {
        look_at_light_ = true;  // the battle moves its view, too; the switch of a weapon does not
    }
    if (order.kind == sim::TacticalOrder::Kind::select && refusal == sim::TacticalRefusal::none) {
        chosen_ship_ = order.a;
    }
    if (order.kind == sim::TacticalOrder::Kind::select && order.a == clicked_ship_ &&
        refusal == sim::TacticalRefusal::none) {
        looked_after_ = clicked_ship_;
        camera_->remember(run_->state);
    }
    using Kind = sim::TacticalOrder::Kind;
    // The original makes the panel again for an order, but not for SCAN, BOARD and scrolling (#347).
    if (order.kind != Kind::scan_mode && order.kind != Kind::board_mode && order.kind != Kind::scroll) {
        old_list_.reset();
    }
    // A facing shield does not end the original's checks: a hard shield below it gets a box of its own (0x45ba8).
    const bool also_hard = refusal == sim::TacticalRefusal::board_shield &&
                           battle_->combat().has_special(order.a, sim::sp::shield_hard) != 0;
    finish_if_over();
    update();
    return refused(refusal, also_hard);
}

// WAIT for every own ship that has not acted yet.
TacticalScreen::WaitAll TacticalScreen::let_all_wait() {
    if (!waiting() || options_.shown()) {
        return WaitAll::not_now;
    }
    const sim::TacticalState& s = run_->state;
    const int side = s.combat.ships.u8(s.current, sim::sf::owner);
    if (!battle_->others_to_act(side)) {
        OPENMOO2_LOG_DEBUG("ui", "battle screen: nobody to wait for, ship initiative {}", s.initiative);
        return WaitAll::nobody;
    }
    std::vector<int> ships = battle_ships_to_move(s, side);
    ships.push_back(s.current);
    OPENMOO2_LOG_DEBUG("ui", "battle screen: {} ships of side {} wait", ships.size(), side);
    // Two people at one computer: what the other one has told their ships stays (#2191).
    std::erase_if(to_pass_, [&ships](int ship) { return std::ranges::find(ships, ship) != ships.end(); });
    to_pass_.insert(to_pass_.end(), ships.begin(), ships.end());
    pass_on();
    return WaitAll::started;
}

// Each ship once, and only while another side still has a ship to act: then the player has the next one.
void TacticalScreen::pass_on() {
    while (!to_pass_.empty() && waiting()) {
        const sim::TacticalState& s = run_->state;
        const auto at = std::ranges::find(to_pass_, s.current);
        if (at == to_pass_.end()) {
            return;  // a ship of the other person at this computer
        }
        if (!battle_->others_to_act(s.combat.ships.u8(s.current, sim::sf::owner))) {
            to_pass_.clear();
            note_boxes();
            return;
        }
        to_pass_.erase(at);
        static_cast<void>(order({sim::TacticalOrder::Kind::wait}));
    }
}

// BOARD click on a ship: asks how many marines go, or shows why they cannot.
Transition TacticalScreen::board(int ship) {
    using Kind = sim::TacticalOrder::Kind;
    const sim::TacticalOrder probe{Kind::capture, ship, 0};
    if (battle_->order_check(probe) != sim::TacticalRefusal::none) {
        return order(probe);  // refused: shows why
    }
    const int most = battle_->boarders_max();
    if (!run_->panel) {
        return order({Kind::capture, ship, most});
    }
    OPENMOO2_LOG_DEBUG("ui", "battle screen: asks how many marines (at most {}) board ship {}", most, ship);
    return Transition::push(
        std::make_unique<TacticalBoardScreen>(run_->panel, most, [this, ship](bool capture, int marines) {
            this->order({capture ? Kind::capture : Kind::raid, ship, marines});
        }));
}

// The AUTO button: starts the battle, turns AUTO on, or stops it while the computer plays.
Transition TacticalScreen::press_auto() {
    old_list_.reset();
    if (!battle_) {
        start();
        return Transition::stay();
    }
    if (waiting()) {
        return order({sim::TacticalOrder::Kind::auto_play});
    }
    if (auto_on()) {
        const int side = auto_side();
        note_move({.kind = sim::TacticalMove::Kind::stop_auto, .value = side});
        battle_->stop_auto(side);
        fast_ = false;
    }
    return Transition::stay();
}

// The key Z: AUTO without pictures. In Classic also with the rules of the original's super-fast mode, which ends when
// AUTO is switched off. The original takes the key only while a ship waits for its orders.
Transition TacticalScreen::press_fast() {
    using Kind = sim::TacticalMove::Kind;
    if ((run_->super_fast_rules || run_->fast_key_waits) && (battle_ ? !waiting() : !run_->wait_for_auto)) {
        return Transition::stay();
    }
    if (run_->super_fast_rules) {
        note_move({.kind = Kind::super_fast, .value = 1});
        sim::set_battle_switch(run_->state, Kind::super_fast, true);
        OPENMOO2_LOG_DEBUG("ui", "battle screen: super-fast mode with the original's rules");
    }
    if (!auto_on()) {
        press_auto();
    }
    fast_ = auto_on();
    return Transition::stay();
}

// A button of the bottom panel.
Transition TacticalScreen::press(TacticalButton button) {
    using Kind = sim::TacticalOrder::Kind;
    OPENMOO2_LOG_DEBUG("ui", "battle screen: button {}", static_cast<int>(button));
    switch (button) {
        case TacticalButton::auto_play:
            return press_auto();
        case TacticalButton::scan:
        case TacticalButton::board: {
            Transition t = order({button == TacticalButton::scan ? Kind::scan_mode : Kind::board_mode});
            if (remake_input() && by_key_) {
                aim_at_ships();
            }
            return t;
        }
        case TacticalButton::retreat:
            return remake_input() && by_key_ ? ask_retreat() : retreat_by_mouse();
        case TacticalButton::wait:
            single_waits_ += waiting() ? 1 : 0;
            return order({Kind::wait});
        case TacticalButton::done:
            return order({Kind::done});
        case TacticalButton::options:  // the options panel slides over the map (docs/re/tactical-combat-screen.md)
            if (options_.wanted()) {
                options_.close();
            } else {
                options_.open();
            }
            break;
    }
    return Transition::stay();
}

// RETREAT by the mouse asks nothing. In the Remake the second half of a double click does not send the next ship away,
// too (#2272); DONE and WAIT take it, players click them quickly on purpose.
Transition TacticalScreen::retreat_by_mouse() {
    const sim::TacticalOrder retreat{sim::TacticalOrder::Kind::retreat};
    const int ship = waiting() ? run_->state.current : -1;
    if (remake_input() && series_clicks_ > 1 && retreated_ship_ >= 0 && ship != retreated_ship_) {
        OPENMOO2_LOG_DEBUG("ui", "battle screen: a double click has sent ship {} away, not ship {} too",
                           retreated_ship_, ship);
        return Transition::stay();
    }
    if (ship >= 0 && battle_->order_check(retreat) == sim::TacticalRefusal::none) {
        retreated_ship_ = ship;
    }
    return order(retreat);
}

// SELF DESTRUCT of the options panel, after a question.
Transition TacticalScreen::self_destruct() {
    if (!waiting()) {
        return Transition::stay();
    }
    const sim::TacticalOrder destruct{sim::TacticalOrder::Kind::self_destruct};
    if (battle_->order_check(destruct) != sim::TacticalRefusal::none) {
        return order(destruct);
    }
    return run_->panel ? ask(run_->panel->texts.message(tm::self_destruct), destruct, true, remake_input())
                       : Transition::stay();
}

// A switch of the options panel: the speed, the missile warning and the shields live in the battle state; the grid and
// the move boxes are drawn from the set-up.
void TacticalScreen::flip(TacticalSwitch which) {
    if (which == TacticalSwitch::speed && run_->three_paces) {
        flip_pace();
        return;
    }
    bool& on = options_.switches[which];
    OPENMOO2_LOG_DEBUG("ui", "battle screen: switch {} set to {}", static_cast<int>(which), !options_.switches[which]);
    on = !on;
    using Move = sim::TacticalMove::Kind;
    constexpr std::array<Move, kTacticalSwitchCount> kMoves{Move::missile_warning, Move::speed, Move::legal_boxes,
                                                            Move::shields, Move::grid};
    const Move move = kMoves.at(static_cast<std::size_t>(which));
    note_move({.kind = move, .value = on ? 1 : 0});
    switch (which) {
        case TacticalSwitch::missile_warning:
        case TacticalSwitch::speed:
        case TacticalSwitch::shields:
            sim::set_battle_switch(run_->state, move, on);
            break;
        case TacticalSwitch::legal_boxes:
        case TacticalSwitch::grid:  // the original makes the whole screen again for these two
            (which == TacticalSwitch::grid ? run_->grid : run_->legal_boxes) = on;
            old_list_.reset();
            if (player_) {
                player_->panel_drawn();
            }
            break;
    }
    update();
}

// Normal, half as much faster, fast (Remake). The battle itself knows only the original's switch: at the pace between
// it is played as at the normal speed.
void TacticalScreen::flip_pace() {
    const bool fast = run_->state.super_fast == 1;
    const bool half = !fast && run_->half_pace;
    run_->half_pace = !fast && !half;
    OPENMOO2_LOG_DEBUG("ui", "battle screen: pace: fast {}, half {}", half, run_->half_pace);
    if (half != fast) {
        note_move({.kind = sim::TacticalMove::Kind::speed, .value = half ? 1 : 0});
        sim::set_battle_switch(run_->state, sim::TacticalMove::Kind::speed, half);
    }
    show_pace();
    update();
}

TacticalScreen::HalfPace TacticalScreen::half_pace_told() const {
    return {.steps = battle_ && battle_->half_pace(), .pictures = player_ && player_->half_pace()};
}

void TacticalScreen::show_pace() {
    const bool fast = run_->state.super_fast == 1;
    const bool half = run_->three_paces && run_->half_pace && !fast;
    options_.switches[TacticalSwitch::speed] = fast;
    options_.switches.half_speed = half;
    battle_->show_half_pace(half);
    if (player_) {
        player_->set_half_pace(half);
    }
}

// A click in the options panel.
Transition TacticalScreen::click_options(const TacticalOptionsHit& hit) {
    using What = TacticalOptionsHit::What;
    OPENMOO2_LOG_DEBUG("ui", "battle screen: options panel click {}", static_cast<int>(hit.what));
    switch (hit.what) {
        case What::flip:
            flip(hit.which);
            break;
        case What::info:
            options_.close();
            break;
        case What::self_destruct:
            return self_destruct();
        case What::nothing:
            break;
    }
    return Transition::stay();
}

std::vector<render::ClipRect> tactical_legal_boxes(const sim::TacticalState& state, render::Point corner,
                                                   render::Size canvas) {
    std::vector<render::ClipRect> boxes;
    const std::int32_t size =
        (static_cast<std::int32_t>(ring_size(state.combat.ships.u8(state.current, sim::sf::hull_class))) + 1) *
        kTacticalCell;
    const std::int32_t columns = (canvas.w + kTacticalCell - 1) / kTacticalCell;
    const std::int32_t rows = (tactical_map_height(canvas.h) + kTacticalCell - 1) / kTacticalCell;
    for (std::int32_t x = 0; x < columns; ++x) {
        for (std::int32_t y = 0; y < rows; ++y) {
            const std::int32_t gx = x + corner.x, gy = y + corner.y;
            if (gx >= 0 && gy >= 0 && gx < sim::kTacticalGridW && gy < sim::kTacticalGridH &&
                state.grid[static_cast<std::size_t>(gx) * sim::kTacticalGridH + static_cast<std::size_t>(gy)] ==
                    sim::kGridLegal) {
                boxes.push_back(
                    {x * kTacticalCell, y * kTacticalCell, x * kTacticalCell + size - 1, y * kTacticalCell + size - 1});
            }
        }
    }
    return boxes;
}

// The set-up of the switches that only the screen draws.
void TacticalScreen::apply_switches(TacticalSetup& setup, const sim::TacticalState& state) const {
    setup.grid_lines = options_.switches[TacticalSwitch::grid];
    setup.legal_boxes.clear();
    if (!options_.switches[TacticalSwitch::legal_boxes] || state.current <= 0 || state.current >= state.combat.count) {
        return;
    }
    setup.legal_boxes = tactical_legal_boxes(state, {setup.view_x, setup.view_y}, {canvas_width(), canvas_height()});
}

// A click on the map: fire at a stack, scan, move, board, select or fire at a ship.
Transition TacticalScreen::click_map(render::Point at) {
    using Kind = sim::TacticalOrder::Kind;
    using What = TacticalPick::What;
    const sim::TacticalState& s = run_->state;
    const sim::RecordTable& S = s.combat.ships;
    const TacticalPick p = pick(at);
    OPENMOO2_LOG_DEBUG("ui", "battle screen: map click at {},{}: pick {} index {} cell {},{}", at.x, at.y,
                       static_cast<int>(p.what), p.index, p.x, p.y);
    if (p.what == What::stack) {
        return order({Kind::fire_stack, p.index});
    }
    if (s.scan != 0) {
        scan_open_ = run_->scan && p.what == What::ship;
        return scan_open_ ? run_->scan(s, p.index) : Transition::stay();
    }
    if (p.what == What::move) {
        if (light_on_field()) {
            light_ = BattleLight{light().cell};  // the cell is chosen now, not the stack that was over it
        }
        return order({Kind::move, p.x, p.y});
    }
    if (p.what != What::ship) {
        return Transition::stay();
    }
    if (s.boarding == 0 && p.index == s.current && light_on_field()) {
        return Transition::stay();  // an Enter too many at the place where the light begins
    }
    if (s.boarding != 0) {
        Transition t = board(p.index);
        if (run_->box_lights_weapons && t.next && t.next->name() == "warning-box") {
            // The box takes the plain pointer, whose hot point is its corner, and has the screen drawn once with it.
            const TacticalPick on = pick(at, 0);
            box_target_ = TacticalTarget{.ship = on.what == What::ship ? on.index : -1,
                                         .stack = on.what == What::stack ? on.index : -1,
                                         .list_only = true};
            OPENMOO2_LOG_DEBUG("ui", "battle screen: under the box the list is lit for ship {} or stack {}",
                               box_target_->ship, box_target_->stack);
        }
        return t;
    }
    if (S.u8(p.index, sim::sf::owner) == S.u8(s.current, sim::sf::owner)) {
        clicked_ship_ = p.index;
        Transition t = order({Kind::select, p.index});
        clicked_ship_ = -1;
        return t;
    }
    const sim::TacticalOrder fire{Kind::fire_ship, p.index};
    if (battle_->order_check(fire) == sim::TacticalRefusal::target_in_stasis) {
        return run_->panel ? ask(run_->panel->texts.message(tm::release_stasis), {Kind::release_stasis, p.index}, false,
                                 remake_input())
                           : Transition::stay();
    }
    return order(fire);
}

// The tooltip of a weapon line, only with fix.combat.point_defence_off: without it the switch is the original's.
std::string TacticalScreen::tooltip(render::Point canvas_at) const {
    if (run_ && run_->three_paces && options_.is_open()) {  // the third place of the speed is new (#2427)
        TacticalOptionsPanel panel = options_;
        panel.shift = options_shift(box_scale().picture);
        const render::Point on_boxes = box_scale().to_box(canvas_at);
        const TacticalOptionsHit hit = panel.hit(options_zoom_ ? zoom_source(*options_zoom_, on_boxes) : on_boxes);
        if (hit.what == TacticalOptionsHit::What::flip && hit.which == TacticalSwitch::speed) {
            const bool german = run_->language == Language::german;
            if (options_.switches[TacticalSwitch::speed]) {
                return german ? "Schnell. Klick: normal." : "Fast. Click: normal.";
            }
            if (options_.switches.half_speed) {
                return german ? "Halb so viel schneller. Klick: schnell." : "Half as much faster. Click: fast.";
            }
            return german ? "Normal. Klick: halb so viel schneller." : "Normal. Click: half as much faster.";
        }
    }
    if (!run_ || !run_->options.defence_off || !waiting() || options_.shown()) {
        return {};
    }
    // The list stands in the original's panel or in a tile of the wide one, where every column of a line counts.
    const BattleTilePlan plan = tiles();
    std::optional<render::Point> at;
    const render::Point in_rows = in_panel_rows(canvas_at);
    if (const BattleTileHit hit = battle_tile_at(plan, open_tabs_, run_->language, in_rows); hit.tile != nullptr) {
        if (hit.tile->own && !hit.tab && open_tabs_.open(*hit.tile) == BattleContent::weapons) {
            at = render::Point{kTacticalRowX1, in_rows.y};
        }
    } else if (!specials_ || !plan.tiles.empty()) {
        at = TacticalPanelPlaces::for_tiles({canvas_width(), canvas_height()}, plan).on_panel(canvas_at);
    }
    if (!at || at->x < kTacticalRowX1 || at->x > kTacticalRowX2 || at->y < kTacticalRowY) {
        return {};
    }
    const int row = (at->y - kTacticalRowY) / kTacticalRowH;
    const sim::RecordTable& S = run_->state.combat.ships;
    const int ship = run_->state.current;
    if (row >= 8 || S.i16(ship, sim::sf::weapon(row, sim::sf::w_id)) == 0) {
        return {};
    }
    // Which weapons fire at missiles and fighters by themselves (TacticalBattle::point_defence).
    const int weapon = S.i16(ship, sim::sf::weapon(row, sim::sf::w_id));
    const bool beam = weapon < static_cast<int>(sim::kCombatWeaponCount) && run_->combat->weapon(weapon).kind == 0;
    constexpr int kAreaWeapon = 0x0D, kDefenceMount = 4;
    const bool defends = weapon == sim::kWeaponMissileKiller || weapon == kAreaWeapon ||
                         (beam && (S.u16(ship, sim::sf::weapon(row, sim::sf::w_mods)) & kDefenceMount) != 0);
    const bool german = run_->language == Language::german;
    switch (S.i8(ship, sim::sf::weapon(row, sim::sf::w_state))) {
        case 1:
            return german ? "An. Klick: eine Salve aussetzen; zweiter Klick: ganz aus."
                          : "On. Click: hold for one volley; second click: completely off.";
        case 0:
            if (!defends) {
                return german ? "Setzt eine Salve aus. Klick: aus." : "Held for one volley. Click: off.";
            }
            return german ? "Setzt eine Salve aus, wehrt aber Raketen und Jäger ab. Klick: ganz aus."
                          : "Held for one volley, still fires at missiles and fighters. Click: completely off.";
        default:
            if (!defends) {
                return german ? "Aus. Klick: an." : "Off. Click: on.";
            }
            return german ? "Aus, auch gegen Raketen und Jäger. Klick: an."
                          : "Off, also against missiles and fighters. Click: on.";
    }
}

// The portrait and the key C: the current ship in the middle of the view.
Transition TacticalScreen::show_current() {
    if (!waiting()) {
        return Transition::stay();
    }
    const sim::RecordTable& S = run_->state.combat.ships;
    const int cur = run_->state.current;
    return order({sim::TacticalOrder::Kind::look, S.u8(cur, sim::sf::grid_x), S.u8(cur, sim::sf::grid_y)});
}

// A click on the bottom panel: buttons, tabs, weapon lines, portrait, warning, radar.
Transition TacticalScreen::click_panel(render::Point at, bool off_group) {
    using Kind = sim::TacticalOrder::Kind;
    const auto in = [at](const render::ClipRect& r) {
        return at.x >= r.x1 && at.x <= r.x2 && at.y >= r.y1 && at.y <= r.y2;
    };
    if (!options_.shown()) {  // the open options panel leaves only the radar, the weapons and the portrait
        for (std::size_t k = 0; k < kTacticalButtonCount; ++k) {
            if (in(kTacticalButtons[k].hit)) {
                return press(static_cast<TacticalButton>(k));
            }
        }
    }
    if (!waiting()) {
        return Transition::stay();
    }
    if (!options_.shown()) {
        for (std::size_t k = 0; k < kTacticalTabFields.size(); ++k) {
            if (in(kTacticalTabFields[k])) {
                click_tab(k == 1, off_group);
                return Transition::stay();
            }
        }
    }
    const sim::TacticalState& s = run_->state;
    const bool listed = specials_ && tiles().tiles.empty();
    if (!listed && at.x >= kTacticalRowX1 && at.x <= kTacticalRowX2 && at.y >= kTacticalRowY) {
        const int row = (at.y - kTacticalRowY) / kTacticalRowH;  // an empty slot leaves its line free
        if (row < 8 && s.combat.ships.i16(s.current, sim::sf::weapon(row, sim::sf::w_id)) != 0) {
            return order({Kind::weapon_state, row});
        }
        return Transition::stay();
    }
    if (in(kTacticalPortrait)) {
        return show_current();
    }
    if (s.step_word == 1) {
        return in(kTacticalWarning) ? order({Kind::ignore_impact}) : Transition::stay();
    }
    if (in(kTacticalRadar)) {
        const int x = std::clamp((at.x - kTacticalRadarAt.x) * 2 / 3, 0, sim::kTacticalGridW - 1);
        const int y = std::clamp((at.y - kTacticalRadarAt.y) * 2 / 3, 0, sim::kTacticalGridH - 1);
        return order({Kind::look, x, y});
    }
    return Transition::stay();
}

// A click on a tile of a wide panel: a tab, a weapon's switch, a ship that still has its turn, the own ship's picture.
// The open options panel leaves what it leaves of the original's panel: the weapons and the picture.
Transition TacticalScreen::click_tile(const BattleTileHit& hit, render::Point at) {
    const BattleTilePlace& tile = *hit.tile;
    if (hit.tab) {
        if (!options_.shown()) {
            open_tabs_.click(tile.own, *hit.tab);
        }
        return Transition::stay();
    }
    const BattleContent open = open_tabs_.open(tile);
    if (!tile.own || !waiting()) {
        return Transition::stay();
    }
    if (open == BattleContent::ship) {
        return show_current();
    }
    if (open == BattleContent::weapons) {
        return click_panel({kTacticalRowX1, std::max(at.y, kTacticalRowY - 1)}, false);
    }
    const auto row = battle_window_row(at);
    if (open != BattleContent::initiative || !row || options_.shown()) {
        return Transition::stay();
    }
    const std::vector<int> ships = battle_ships_to_move(run_->state, setup_.viewer);
    const std::size_t first = battle_list_scrolled(ships.size(), waiting_.at(run_->state.current), 0);
    const auto entry = battle_list_entry(ships.size(), first, *row);
    if (!entry) {
        return Transition::stay();
    }
    if (run_->state.initiative != 0) {  // the turn order is fixed: no order, but a word why
        return own_notice(fixed_order_text(run_->language));
    }
    OPENMOO2_LOG_DEBUG("ui", "battle screen: ship {} chosen in the list", ships[*entry]);
    return order({sim::TacticalOrder::Kind::select, ships[*entry]});
}

// A tab is clicked. Let go beside it, the original only lights it and leaves the list as it is (#347).
void TacticalScreen::click_tab(bool specials, bool off_group) {
    const int ship = run_->state.current;
    const bool drawn = old_list_ && old_list_->first == ship ? old_list_->second : specials_;
    specials_ = specials;
    old_list_.reset();
    if (off_group && drawn != specials) {
        old_list_.emplace(ship, drawn);
    }
    OPENMOO2_LOG_DEBUG("ui", "battle screen: list shows the specials: {}, kept old list: {}", specials_,
                       old_list_.has_value());
}

// Which list is on the screen. Seen in the original (#347): while the pointer is over the map, a chosen SPECIALS tab
// draws its list even where the panel still holds the old one; the WEAPONS tab does not.
bool TacticalScreen::listed_specials() const {
    if (!tiles().tiles.empty()) {
        return false;  // they have a tab or a tile of their own
    }
    if (!old_list_ || !run_ || old_list_->first != run_->state.current) {
        return specials_;
    }
    return (specials_ && mouse_ && mouse_->y < kTacticalMapFieldH + down()) || old_list_->second;
}

// Right button: turns the ship towards the pointer's cell.
Transition TacticalScreen::turn_towards(render::Point at) {
    const sim::TacticalState& s = run_->state;
    render::Point cell = tactical_cell(s, at, camera_->corner(s), hot());
    if (camera_->larger()) {  // beside the field
        cell = {std::clamp(cell.x, 0, sim::kTacticalGridW - 1), std::clamp(cell.y, 0, sim::kTacticalGridH - 1)};
    }
    if (light_on_field()) {
        const BattleAim aim = light_aim();
        if (aim.what != BattleAim::What::stack && aim.index == s.current) {
            return Transition::stay();  // towards itself
        }
        cell = light().cell;
    }
    OPENMOO2_LOG_DEBUG("ui", "battle screen: turn towards cell {},{}", cell.x, cell.y);
    return order({sim::TacticalOrder::Kind::turn, cell.x, cell.y});
}

bool TacticalScreen::drag_from(render::Point press) const {
    return press.y < kTacticalMapFieldH + down();
}

// Buttons that look pressed while they are held.
std::vector<HeldButton> TacticalScreen::held_buttons() const {
    std::vector<HeldButton> out;
    if (box_waiting()) {
        return {held_everywhere()};  // the click that closes the box presses no button of the panel, AUTO goes on
    }
    if (!playable()) {
        return out;
    }
    if (run_->panel && waiting()) {
        const TacticalPanelArt& art = *run_->panel;
        const BattleTilePlan plan = tiles();
        const TacticalPanelPlaces places = TacticalPanelPlaces::for_tiles({canvas_width(), canvas_height()}, plan);
        if (!options_.shown()) {
            const sim::TacticalState& s = run_->state;
            for (std::size_t k = 0; k < kTacticalButtonCount; ++k) {
                // A switch that is on shows its other picture while it is held.
                const auto which = static_cast<TacticalButton>(k);
                const bool on = (which == TacticalButton::scan && s.scan != 0) ||
                                (which == TacticalButton::board && s.boarding != 0);
                out.push_back(held_button(art.buttons[k][on ? 0 : 1], places.on_canvas(kTacticalButtons[k].at)));
            }
            const std::size_t lit = specials_ ? 1 : 0;
            for (std::size_t k = 0; plan.tiles.empty() && k < kTacticalTabs.size(); ++k) {
                const render::Point at = places.on_canvas(kTacticalTabs[k]);
                const render::Point other = places.on_canvas(kTacticalTabs[lit]);
                HeldButton tab = held_choice(art.tabs[k][1], at, art.tabs[lit][0], other);
                if (k == 0) {  // SPECIALS lies over the edge of WEAPONS, held or not
                    tab.other = art.tabs[0][1].get();
                    tab.other_at = at;
                    tab.picture = art.tabs[1][0].get();
                    tab.at = places.on_canvas(kTacticalTabs[1]);
                }
                out.push_back(tab);
            }
        } else if (options_.is_open() && !options_zoom_ && art.options) {
            const BoxScale boxes = box_scale();
            const render::Point by = options_shift(boxes.picture);
            for (HeldButton b :
                 {held_button(art.options->info[1], {kOptionsInfoAt.x + by.x, kOptionsInfoAt.y + by.y}),
                  held_button(art.options->destruct[1], {kOptionsDestructAt.x + by.x, kOptionsDestructAt.y + by.y})}) {
                b.field = boxes.to_whole(b.field);
                b.on_boxes = true;
                out.push_back(b);
            }
        }
    }
    HeldButton map = held_everywhere();  // a field of its own: drag_from
    map.field.h = kTacticalMapFieldH + down() - map.field.y;
    out.push_back(map);
    out.push_back(held_everywhere());  // everything else has no picture of its own
    return out;
}

Screen::KeyUse TacticalScreen::original_key_use(const InputEvent& key) const {
    if (key.key == Key::enter) {
        return KeyUse::click;
    }
    if (box_waiting()) {
        return one_field_key(key, true);  // letters close no box; F1 to F10 as on every such box (read, #1672)
    }
    // While the computer plays there is one field without a key; the open options panel leaves C and Escape.
    if (key.key == Key::character && playable() &&
        ((battle_ && !waiting()) || (options_.shown() && key.character != 'c'))) {
        return KeyUse::nothing;
    }
    return KeyUse::own;
}

// Between the tiles the plate lies over the small map, where the original's lies beside it: it takes the clicks, also
// while it slides (#2569). An enlarged one takes them everywhere (#1920).
bool TacticalScreen::on_options_plate(render::Point at) const {
    if (!options_.shown()) {
        return false;
    }
    const BoxScale boxes = box_scale();
    const render::Point on_boxes = boxes.to_box(at);
    if (options_.is_open() && options_zoom_ && options_zoom_->dest.contains(on_boxes)) {
        return true;
    }
    return !tiles().tiles.empty() && options_plate(options_shift(boxes.picture), options_.y()).contains(on_boxes);
}

// The sounds of the original's fields (table and clicks recorded 2026-12-28, #1976): the buttons 40, the tabs, the
// lines of the weapons, the portrait and the switches of the options 41, the map and the radar none. While the computer
// or AUTO plays there is one field without a sound.
ClickSound TacticalScreen::click_sound(render::Point at) const {
    if (box_waiting()) {
        return ClickSound::field;
    }
    if (!playable() || !waiting()) {
        return ClickSound::none;
    }
    if (options_.is_open()) {
        const BoxScale boxes = box_scale();
        const render::Point on_boxes = boxes.to_box(at);
        TacticalOptionsPanel options = options_;
        options.shift = options_shift(boxes.picture);
        const TacticalOptionsHit hit = options.hit(options_zoom_ ? zoom_source(*options_zoom_, on_boxes) : on_boxes);
        if (hit.what != TacticalOptionsHit::What::nothing) {
            return hit.what == TacticalOptionsHit::What::flip ? ClickSound::field : ClickSound::button;
        }
    }
    if (on_options_plate(at)) {
        return ClickSound::none;  // the click does nothing
    }
    const BattleTilePlan plan = tiles();
    if (battle_tile_at(plan, open_tabs_, run_->language, in_panel_rows(at)).tile != nullptr) {
        return ClickSound::field;
    }
    const auto on = TacticalPanelPlaces::for_tiles({canvas_width(), canvas_height()}, plan).on_panel(at);
    if (drag_from(at) || !on) {
        return ClickSound::none;
    }
    const auto on_panel = [&](const render::ClipRect& r) {
        return on->x >= r.x1 && on->x <= r.x2 && on->y >= r.y1 && on->y <= r.y2;
    };
    if (!options_.shown()) {
        if (std::ranges::any_of(kTacticalButtons, [&](const auto& b) { return on_panel(b.hit); })) {
            return ClickSound::button;
        }
        if (std::ranges::any_of(kTacticalTabFields, on_panel)) {
            return ClickSound::field;
        }
    }
    const bool rows = !(specials_ && plan.tiles.empty()) && on->x >= kTacticalRowX1 && on->x <= kTacticalRowX2 &&
                      on->y >= kTacticalRowY && on->y < kTacticalRowY + 8 * kTacticalRowH;
    return rows || on_panel(kTacticalPortrait) || (run_->state.step_word == 1 && on_panel(kTacticalWarning))
               ? ClickSound::field
               : ClickSound::none;
}

ClickSound TacticalScreen::key_sound(const InputEvent& event) const {
    if (box_waiting()) {
        return original_key_sound("notice-box", event);
    }
    return !playable() || !waiting() ? ClickSound::none
                                     : original_key_sound(options_.shown() ? "tactical-options" : name(), event);
}

// Input: closing boxes, pointer, keys and clicks on map and panel.
Transition TacticalScreen::handle(const InputEvent& event) {
    using Type = InputEvent::Type;
    using Kind = sim::TacticalOrder::Kind;
    if (event.type == Type::mouse_down) {
        series_clicks_ = event.clicks;
        retreated_ship_ = event.clicks > 1 ? retreated_ship_ : -1;
    }
    const bool locked = run_ && run_->in_turn && !ended_;  // a battle of the turn must be fought to its end
    if (!note_hand(event)) {
        return Transition::stay();
    }
    if (event.type != Type::key_down && !event.by_mark) {
        pointer_away_ = false;
    }
    if (animating() && frame_shown_ && player_->front().modal &&
        (event.type == Type::key_down || (event.type == Type::mouse_down && event.button == MouseButton::left))) {
        if (event.type == Type::key_down && event.key != Key::escape && remake_input() && box_rest_.too_soon(ticks_)) {
            return Transition::stay();  // it was meant for what the box has covered
        }
        close_box_sound();
        OPENMOO2_LOG_DEBUG("ui", "battle screen: message box closed");
        player_->pop();  // the click that closes the boarding box
        frame_shown_ = false;
        note_boxes();
        return Transition::stay();
    }
    if (event.type == Type::mouse_move) {
        mouse_ = event.pos;
        if (!run_) {  // a set-up without a battle: the box follows the pointer over the whole map
            const bool over_map =
                event.pos.x >= 0 && event.pos.y >= 0 && event.pos.y <= kTacticalMapClip.y2 + down() + kTacticalCell;
            setup_.hover_x = over_map ? event.pos.x / kTacticalCell : -1;
            setup_.hover_y = over_map ? event.pos.y / kTacticalCell : -1;
        } else if (battle_) {
            update();
            // On the way to the panel the pointer crosses empty cells: the last ship counts, not the last place.
            if (const int ship = target().ship; ship >= 0) {
                pointed_at_ = std::pair{ship, run_->state.current};
            }
        }
        return Transition::stay();
    }
    if (event.type == Type::key_down && event.key == Key::escape && options_.shown()) {
        options_.close();
        return Transition::stay();
    }
    if (event.type == Type::key_down && event.key == Key::escape && remake_input() && waiting() &&
        battle_picks_ships(run_->state)) {
        return order({run_->state.scan != 0 ? Kind::scan_mode : Kind::board_mode});  // SCAN or BOARD goes out
    }
    if (event.type == Type::key_down && event.key == Key::escape && locked && run_->menu) {
        OPENMOO2_LOG_DEBUG("ui", "battle screen: game menu");
        return run_->menu();
    }
    const bool fighting = remake_input() && playable();  // Enter gives orders then
    if (event.type == Type::key_down && (event.key == Key::escape || (event.key == Key::enter && !fighting)) &&
        !locked) {
        OPENMOO2_LOG_DEBUG("ui", "battle screen: closed by key");
        return Transition::pop();
    }
    if (event.type == Type::mouse_down && run_ && run_->in_turn && ended_) {
        OPENMOO2_LOG_DEBUG("ui", "battle screen: closed after the battle");
        return Transition::pop();
    }
    if (!playable()) {
        return Transition::stay();
    }
    if (event.type == Type::mouse_wheel) {  // the lists that may have more entries than lines
        const BattleTilePlan plan = tiles();
        const BattleTilePlace* tile = battle_tile_at(plan, open_tabs_, run_->language, in_panel_rows(event.pos)).tile;
        const BattleContent open = tile != nullptr ? open_tabs_.open(*tile) : BattleContent::ship;
        const int current = run_->state.current;
        if (open == BattleContent::initiative) {
            waiting_.turn(current, battle_ships_to_move(run_->state, setup_.viewer).size(), -event.wheel);
        } else if (open == BattleContent::specials && run_->panel) {
            listed_.turn(current, tactical_special_lines(run_->state, run_->panel->texts, current).size(),
                         -event.wheel);
        }
        return Transition::stay();
    }
    if (event.type == Type::key_down && event.shift && remake_input() && waiting() && !options_.shown()) {
        constexpr std::int32_t kCells = 2;
        const render::Point way{event.key == Key::left    ? -kCells
                                : event.key == Key::right ? kCells
                                                          : 0,
                                event.key == Key::up     ? -kCells
                                : event.key == Key::down ? kCells
                                                         : 0};
        if (way != render::Point{}) {  // moves the map alone, as on the galaxy map
            scroll_by(way);
            keep_light_in_view();
            update();
            return Transition::stay();
        }
    }
    if (event.type == Type::key_down && event.key == Key::character) {
        // Ctrl + Z must not hand the battle to the computer, nor Ctrl + R let a ship flee. In the original no letter
        // with Ctrl or Alt does anything here either (docs/re/input-fields.md).
        if (event.ctrl || event.alt) {
            OPENMOO2_LOG_DEBUG("ui", "battle screen: key {} with Ctrl or Alt ignored",
                               static_cast<int>(event.character));
            return Transition::stay();
        }
        if (pressed_too_soon(event)) {
            OPENMOO2_LOG_DEBUG("ui", "battle screen: key {} was meant for the ship before",
                               static_cast<int>(event.character));
            return Transition::stay();
        }
        if (event.character == 'c') {
            return show_current();
        }
        if (event.character == 'o') {
            return press(TacticalButton::options);
        }
        if (options_.shown()) {
            return Transition::stay();
        }
        OPENMOO2_LOG_DEBUG("ui", "battle screen: key {}", static_cast<int>(event.character));
        switch (event.character) {
            case 'a':
                return press(TacticalButton::auto_play);
            case 's':
                return press(TacticalButton::scan);
            case 'b':
                return press(TacticalButton::board);
            case 'r':
                return press(TacticalButton::retreat);
            case 'w':
                return press(TacticalButton::wait);
            case 'd':
                return press(TacticalButton::done);
            case 't':
                return order({Kind::end_turn});
            case 'z':  // AUTO without pauses
                return press_fast();
            default:
                return Transition::stay();
        }
    }
    const bool released = event.type == Type::mouse_up && event.button == MouseButton::right;
    if (!released && (event.type != Type::mouse_down || event.button == MouseButton::middle)) {
        return Transition::stay();
    }
    mouse_ = event.pos;
    if (event.by_mark && waiting() && light_on_field()) {  // nothing is done at a place nobody has seen
        if (!light_in_sight()) {
            look_at_light_ = true;
            update();
        }
        if (ticks_ < seen_from_) {  // the view has just gone there, perhaps with the first half of this press
            return Transition::stay();
        }
    }
    const bool on_map = event.pos.x >= 0 && event.pos.y >= 0 && event.pos.x < canvas_width() && drag_from(event.pos);
    if (event.button == MouseButton::right) {  // turn towards the pointer, once the button is let go
        if (run_ && !run_->right_button) {
            return Transition::stay();
        }
        const bool held = std::exchange(right_held_, !released && on_map);
        return released && held && on_map && waiting() && !options_.shown() ? turn_towards(event.pos)
                                                                            : Transition::stay();
    }
    if (battle_ && auto_on() && !waiting()) {
        return press_auto();  // one field over the whole screen: any click stops the player's AUTO
    }
    if (battle_ && run_->fast_key_waits && !waiting()) {
        return Transition::stay();  // Classic: that field lies there while the other side moves, too
    }
    const BoxScale boxes = box_scale();
    options_.shift = options_shift(boxes.picture);
    if (options_.is_open()) {
        // An enlarged options panel takes its clicks where it is seen.
        const render::Point on_boxes = boxes.to_box(event.pos);
        const render::Point at = options_zoom_ ? zoom_source(*options_zoom_, on_boxes) : on_boxes;
        if (const TacticalOptionsHit hit = options_.hit(at); hit.what != TacticalOptionsHit::What::nothing) {
            return click_options(hit);
        }
    }
    if (on_options_plate(event.pos)) {
        return Transition::stay();
    }
    if (on_map) {
        return waiting() && !options_.shown() ? click_map(event.pos) : Transition::stay();
    }
    const BattleTilePlan plan = tiles();
    const render::Point in_rows = in_panel_rows(event.pos);
    if (const BattleTileHit hit = battle_tile_at(plan, open_tabs_, run_->language, in_rows); hit.tile != nullptr) {
        return click_tile(hit, in_rows);
    }
    const auto at = TacticalPanelPlaces::for_tiles({canvas_width(), canvas_height()}, plan).on_panel(event.pos);
    return at ? click_panel(*at, event.off_group) : Transition::stay();
}

// The battlefield is seen there, in the Remake also behind the outer edge of the panel (#2616).
bool TacticalScreen::on_battlefield(render::Point at) const noexcept {
    const std::int32_t rows = tactical_map_height(canvas_height());
    return at.y < rows || in_panel_edge(panel_edge_, rows, at);
}

// Shape of the pointer over the map.
int TacticalScreen::pointer_cursor(render::Point at) const noexcept {
    constexpr int kClock = 15, kScanShip = 13, kScan = 14, kBoardShip = 3, kBlank = 2, kFire = 12, kMove = 4;
    if (!playable() || !battle_ || !on_battlefield(at) ||
        (options_zoom_ && options_.is_open() && options_zoom_->dest.contains(box_scale().to_box(at)))) {
        return kPointerNormal;
    }
    if (animating() || !battle_->waiting()) {
        return kClock + static_cast<int>(wrap(timer_, 4));
    }
    using What = TacticalPick::What;
    const sim::TacticalState& s = run_->state;
    const sim::RecordTable& S = s.combat.ships;
    const TacticalPick p = pick(at);
    const bool own = p.what == What::ship && S.u8(p.index, sim::sf::owner) == S.u8(s.current, sim::sf::owner);
    if (s.scan != 0) {
        return p.what == What::ship ? kScanShip : kScan;
    }
    if (s.boarding != 0) {
        return p.what == What::ship && !own ? kBoardShip : kBlank;
    }
    switch (p.what) {
        case What::stack:
            return kFire;
        case What::move:
            return kMove + sim::TacticalBattle::facing16(S.u8(s.current, sim::sf::grid_x),
                                                         S.u8(s.current, sim::sf::grid_y), p.x, p.y) /
                               2;
        case What::ship:
            if (own) {
                return p.index == s.current ? kBlank : kPointerNormal;
            }
            return battle_->combat().in_stasis(p.index) ? kPointerNormal : kFire;
        case What::nothing:
            break;
    }
    return kBlank;
}

// What the pointer is on, for the panel's target window.
TacticalTarget TacticalScreen::target() const {
    TacticalTarget t;
    if (box_target_) {
        return *box_target_;
    }
    if (!mouse_ || !run_ || scan_open_ || !waiting()) {
        return t;
    }
    // While SCAN or BOARD is lit the original's panel shows nothing under the pointer: the target window and the lit
    // weapon lines stay as they are (recording 2026-12-20, #252). The tiles of a wide panel tell about the ship all the
    // same: its marines decide whom to board (#1124).
    const bool looking = run_->state.scan + run_->state.boarding != 0;
    if (looking && tiles().tiles.empty()) {
        return t;
    }
    if (!on_battlefield(*mouse_)) {
        t = last_target();
    } else {
        const TacticalPick p = pick(*mouse_);  // never a hidden ship (#470)
        t.ship = p.what == TacticalPick::What::ship ? p.index : -1;
        t.stack = p.what == TacticalPick::What::stack && !looking ? p.index : -1;
    }
    t.look_only = looking && t.ship >= 0;
    return t;
}

// Over the tiles the ship under the pointer stays the one it was on before, as long as it is there and the same ship
// has its turn; the original's panel shows none.
TacticalTarget TacticalScreen::last_target() const {
    const sim::RecordTable& S = run_->state.combat.ships;
    if (!pointed_at_ || pointed_at_->second != run_->state.current || pointed_at_->first >= run_->state.combat.count ||
        S.u8(pointed_at_->first, sim::sf::removed) != 0 || tiles().tiles.empty()) {
        return {};
    }
    // It may have hidden since then: as under the pointer itself, nothing may tell of it (#470).
    if (run_->comforts->battle_hide_cloaked && battle_ship_cloaked(run_->state, pointed_at_->first, setup_.viewer)) {
        return {};
    }
    return {.ship = pointed_at_->first};
}

// Help fields, with the technology of each weapon line.
ScreenHelp TacticalScreen::help() const {
    if (!run_ || !run_->panel || run_->combat == nullptr) {
        return {};
    }
    if (box_waiting()) {
        return {};  // the report of a boarding or a raid lies over the battle (docs/re/help-areas.md)
    }
    const TacticalRun& r = *run_;
    const int shown = r.state.current;
    const bool listed = listed_specials();
    TacticalPanel panel =
        tactical_panel(r.state, battle_.get(), *r.combat, r.design, r.panel->texts, shown, listed, target());
    // A hidden ship's lists have no help either: it would name them.
    const bool secret = r.comforts != nullptr && r.comforts->battle_hide_cloaked &&
                        hide_battle_turn(panel, r.state, shown, setup_.viewer, r.language);
    std::vector<std::int16_t> lines;
    for (const TacticalPanelLine& line : panel.lines) {
        // Out of the tables: a damaged save can hold any number.
        const auto row = static_cast<std::size_t>(
            listed ? line.slot : r.state.combat.ships.i16(shown, sim::sf::weapon(line.slot, sim::sf::w_id)));
        const bool known = r.design != nullptr && row < (listed ? r.design->special.size() : r.design->weapon.size());
        const int tech = !known ? 0 : listed ? r.design->special.at(row)[0] : r.design->weapon.at(row)[0];
        lines.resize(static_cast<std::size_t>(line.row), -1);  // an empty slot has no help
        lines.push_back(static_cast<std::int16_t>(tech == 0 ? -1 : tech));
    }
    const BattleTilePlan plan = tiles();
    const TacticalPanelPlaces parts = TacticalPanelPlaces::for_tiles({canvas_width(), canvas_height()}, plan);
    ScreenHelp out = parts.on_canvas(help::battle(lines, r.state.step_word == 1));
    if (!plan.tiles.empty()) {
        std::vector<std::int16_t> systems;
        const auto specials =
            secret ? std::vector<TacticalPanelLine>{} : tactical_special_lines(r.state, r.panel->texts, shown);
        for (const TacticalPanelLine& line : specials) {
            const int tech = r.design == nullptr ? 0 : r.design->special.at(static_cast<std::size_t>(line.slot))[0];
            systems.push_back(static_cast<std::int16_t>(tech == 0 ? -1 : tech));
        }
        add_battle_tiles_help(out, plan, open_tabs_, lines, systems, parts.down, listed_.at(shown));
    }
    // Nothing under the options panel is explained: an enlarged one (#1920), or the plate between the tiles (#2569).
    if (options_.is_open() && options_zoom_) {
        out.own.push_back(box_scale().to_whole(options_zoom_->dest));
    } else if (options_.shown() && !plan.tiles.empty()) {
        out.own.push_back(box_scale().to_whole(options_plate(options_shift(box_scale().picture), options_.y())));
    }
    return out;
}

// The quiet line in the middle above the buttons, over the edge of the panel.
void TacticalScreen::draw_wait_line(Surface& surface, const BattleTilePlan& plan) const {
    if (wait_line_.empty() || !run_->panel->fonts) {
        return;
    }
    constexpr std::int32_t kLowest = 345;  // the panel's metal begins five rows below
    constexpr render::Size kRoom{300, 24};
    const TacticalPanelPlaces places = TacticalPanelPlaces::for_tiles({canvas_width(), canvas_height()}, plan);
    const std::int32_t middle =
        (places.on_canvas(kTacticalButtons[0].hit.x1) + places.on_canvas(kTacticalButtons[1].hit.x2)) / 2;
    draw_quiet_line(surface, *run_->panel->fonts, wait_line_,
                    {middle - kRoom.w / 2, kLowest - kRoom.h + down(), kRoom.w, kRoom.h});
}

// Draws an animation frame or the battle's state, then the options panel.
void TacticalScreen::draw(Surface& surface) {
    // Classic keeps the black edge of the original's panel.
    const auto draw_scene = [&](const std::function<void(Surface&)>& scene) {
        if (remake_input()) {
            panel_edge_ = draw_behind_panel_edge(surface, higher_, scene);
        } else {
            panel_edge_.clear();
            scene(surface);
        }
    };
    if (!run_ || !run_->panel || run_->combat == nullptr) {
        draw_scene([&](Surface& on) { draw_tactical(on, *art_, setup_); });
        return;
    }
    const TacticalRun& r = *run_;
    TacticalFrameArt art{art_.get(), r.panel.get(), r.combat, r.design, listed_specials()};
    art.tab = specials_;
    art.clock = r.time_of_day.value_or(static_cast<std::int32_t>(ticks_));
    art.hide_cloaked = r.comforts != nullptr && r.comforts->battle_hide_cloaked;
    art.shorten_names = r.shorten_names;
    const BattleTilePlan plan = tiles();
    art.windows = {
        plan.tiles.empty() ? nullptr : &plan, &open_tabs_, battle_.get(), r.language, waiting_.at(r.state.current),
        listed_.at(r.state.current)};
    art.boxes = box_scale();
    art.canvas = {canvas_width(), canvas_height()};
    if (animating()) {
        art.box_apart = true;
        draw_scene([&](Surface& on) { draw_tactical_frame(on, art, player_->front()); });
        draw_tactical_frame_box(surface, art, player_->front());
    } else {
        const int shown = r.state.current;
        const auto still = [&](Surface& on) {
            draw_tactical_state(on, art, setup_, r.state, shown, battle_.get(), target());
            if (player_ && art_->beams) {
                draw_beam_frame(on, *art_, nullptr, setup_,
                                {.colours = player_->colours()});  // the last beams' colours
            }
        };
        draw_scene(still);
    }
    draw_wait_line(surface, plan);
    draw_light_words(surface);
    options_zoom_.reset();
    if (r.panel->options && options_.shown()) {
        const auto panel = [&](Surface& on) { draw_tactical_options(on, *r.panel->options, options_); };
        draw_over(surface, box_scale(), [&](Surface& on) {
            if (access_look().large_boxes && options_.is_open()) {
                options_zoom_ = draw_zoomed_box(on, panel, ZoomCopy::painted);
                if (options_zoom_) {
                    return;
                }
            }
            panel(on);
        });
    }
}

}  // namespace openmoo2::ui
