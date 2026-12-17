// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/tactical_screen.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <set>
#include <sstream>
#include <utility>

#include "openmoo2/formats/picture.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kCombatArchive = "COMBAT.LBX";
constexpr std::string_view kShipArchive = "CMBTSHP.LBX";
constexpr std::string_view kPlanetArchive = "CMBTPLNT.LBX";
constexpr std::size_t kEntryPanel = 0;
constexpr std::size_t kEntryPalette = 11;  // a 1 x 1 picture that carries the whole combat palette
constexpr std::size_t kEntryRing = 32;     // 32 + size class: the ring round the selected ship (4 frames)
constexpr std::size_t kEntryNebula = 35;
constexpr std::size_t kEntrySpace = 46;
constexpr std::size_t kEntryStars = 47;
constexpr std::size_t kEntrySmallStars = 48;
constexpr std::size_t kShipsPerColour = 45;
constexpr std::size_t kShipPaletteEntry = 44;  // inside a colour block: the 1 x 2 picture with colours 32..63
constexpr std::size_t kPlanetsPerType = 6;     // sizes 0..4, then the palette picture (colours 224..255)
constexpr std::size_t kFontPalette = 0;
constexpr std::uint8_t kClearColour = 1;  // black in the combat palette; index 0 is not
constexpr std::uint8_t kScanLineColour = 199;
constexpr std::uint8_t kCellBoxColour = 177;
constexpr std::int32_t kPictureW = 640;
constexpr std::int32_t kPictureH = 480;
constexpr std::int32_t kDefenderShift = 0x40;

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

std::int32_t wrap(std::int32_t v, std::int32_t m) {
    const std::int32_t r = v % m;
    return r < 0 ? r + m : r;
}

// The picture of `frame` as the game shows it (delta frames composed) as a raw sprite: value 0 stays transparent.
Expected<std::shared_ptr<const render::Sprite>, std::string> composed_sprite(Assets& assets, std::string_view archive,
                                                                             std::size_t entry, std::size_t frame,
                                                                             bool flip_x, bool flip_y,
                                                                             std::int32_t shift_from,
                                                                             std::int32_t shift_to) {
    auto bytes = assets.files().entry(archive, entry);
    if (!bytes) {
        return Unexpected<std::string>{bytes.error()};
    }
    const std::string name = std::format("{}:{}", archive, entry);
    auto pic = formats::parse_picture(*bytes, name);
    if (!pic) {
        return Unexpected<std::string>{pic.error().message};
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
            const std::int32_t dx = flip_x ? s.size.w - 1 - x : x;
            const std::int32_t dy = flip_y ? s.size.h - 1 - y : y;
            std::int32_t v = f->pixels[from];
            if (shift_to != 0 && v >= shift_from && v < shift_from + 0x20) {
                v += shift_to;  // the defender's colours: 32..63 -> 96..127
            }
            s.bytes[static_cast<std::size_t>(dy) * pic->width + static_cast<std::size_t>(dx)] =
                static_cast<std::uint8_t>(v);
        }
    }
    return std::shared_ptr<const render::Sprite>{std::make_shared<const render::Sprite>(std::move(s))};
}

void put_part(formats::Vga6Palette& palette, const formats::PalettePart& part, std::int32_t shift) {
    for (std::size_t k = 0; k < part.colours.size(); ++k) {
        const std::size_t at = static_cast<std::size_t>(part.start) + k + static_cast<std::size_t>(shift);
        if (at < palette.size()) {
            palette[at] = part.colours[k];
        }
    }
}

std::size_t ring_size(std::int32_t hull) {
    return hull == 0 ? 0 : (hull < 3 ? 1 : 2);
}

render::Point ring_offset(std::int32_t hull) {
    if (hull == 0) {
        return {-3, -3};
    }
    return hull < 3 ? render::Point{-5, -4} : render::Point{-8, -8};
}

std::array<std::int32_t, 7> ship_key(const TacticalShip& s, std::int32_t anim, bool defender) {
    const TacticalFacing f = tactical_facing(s.facing);
    return {s.colour, s.picture, f.step, anim, f.flip_x ? 1 : 0, f.flip_y ? 1 : 0, defender ? 1 : 0};
}

}  // namespace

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
            setup.ships.push_back({v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8] != 0});
        } else {
            return fail(std::format("unknown line '{}' or wrong number of values ({})", key, v.size()));
        }
    }
    if (setup.view_x < 0 || setup.view_x > kTacticalMaxViewX || setup.view_y < 0 || setup.view_y > kTacticalMaxViewY) {
        return Unexpected<std::string>{std::format("tactical set-up: view {},{} is outside 0..{} x 0..{}", setup.view_x,
                                                   setup.view_y, kTacticalMaxViewX, kTacticalMaxViewY)};
    }
    for (const TacticalShip& s : setup.ships) {
        if (s.colour < 0 || s.colour > 7 || s.hull < 0 || s.hull > 5 || s.facing < 0 || s.facing > 16 ||
            s.picture < 0 || s.picture > 43) {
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
    if (auto combat = assets.picture(kCombatArchive, kEntryPalette); combat && (*combat)->palette) {
        put_part(art->palette, *(*combat)->palette, 0);
    } else {
        fail(combat ? "COMBAT.LBX:11 has no palette part" : combat.error());
    }
    art->panel = load(kCombatArchive, kEntryPanel);
    art->layers[0] = load(kCombatArchive, setup.nebula ? kEntryNebula : kEntrySpace);
    art->layers[1] = load(kCombatArchive, kEntryStars);
    art->layers[2] = load(kCombatArchive, kEntrySmallStars);
    for (std::size_t size = 0; size < art->rings.size(); ++size) {
        for (std::size_t frame = 0; frame < 4; ++frame) {
            auto ring = composed_sprite(assets, kCombatArchive, kEntryRing + size, frame, false, false, 0, 0);
            if (ring) {
                art->rings[size][frame] = *ring;
            } else {
                fail(ring.error());
            }
        }
    }
    if (setup.planet_type >= 0) {
        const std::size_t block = static_cast<std::size_t>(setup.planet_type) * kPlanetsPerType;
        art->planet = load(kPlanetArchive, block + static_cast<std::size_t>(setup.planet_size));
        if (auto p = assets.picture(kPlanetArchive, block + 5); p && (*p)->palette) {
            put_part(art->palette, *(*p)->palette, 0);
        } else {
            fail(p ? "a planet palette picture has no palette part" : p.error());
        }
    }
    std::set<std::pair<std::int32_t, bool>> palette_done;  // (colour, defender): one palette part each
    for (const TacticalShip& s : setup.ships) {
        if (s.slot == 0) {
            continue;
        }
        const bool defender = s.owner != setup.attacker;
        const std::size_t block = static_cast<std::size_t>(s.colour) * kShipsPerColour;
        for (std::int32_t anim = 1; anim <= 3; ++anim) {
            const auto key = ship_key(s, anim, defender);
            if (art->ships.contains(key)) {
                continue;
            }
            auto sprite = composed_sprite(assets, kShipArchive, block + static_cast<std::size_t>(s.picture),
                                          static_cast<std::size_t>(key[2] * 4 + anim), key[4] != 0, key[5] != 0, 32,
                                          defender ? kDefenderShift : 0);
            if (sprite) {
                art->ships.emplace(key, *sprite);
            } else {
                fail(sprite.error());
            }
        }
        if (palette_done.emplace(s.colour, defender).second) {
            if (auto p = assets.picture(kShipArchive, block + kShipPaletteEntry); p && (*p)->palette) {
                put_part(art->palette, *(*p)->palette, defender ? kDefenderShift : 0);
            } else {
                fail(p ? "a ship colour block has no palette picture" : p.error());
            }
        }
    }
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    return std::shared_ptr<const TacticalArt>{std::move(art)};
}

void draw_tactical(Surface& surface, const TacticalArt& art, const TacticalSetup& setup) {
    surface.clear_clip();
    surface.set_palette(art.palette);
    surface.set_pointer_images(art.pointer_images);
    surface.fill(kClearColour);
    surface.set_clip(kTacticalMapClip);

    // Three layers, each at its offset and the three wrapped copies (-640, -480): the nebula or space, the stars and
    // the small stars move at different speeds when the view scrolls.
    for (std::size_t k = 0; k < kTacticalLayerCount; ++k) {
        if (!art.layers[k]) {
            continue;
        }
        const std::int32_t x = setup.layers[2 * k];
        const std::int32_t y = setup.layers[2 * k + 1];
        surface.draw(*art.layers[k], {x, y});
        surface.draw(*art.layers[k], {x - kPictureW, y});
        surface.draw(*art.layers[k], {x - kPictureW, y - kPictureH});
        surface.draw(*art.layers[k], {x, y - kPictureH});
    }

    const auto cell_x = [&](std::int32_t x) { return (x - setup.view_x) * kTacticalCell; };
    const auto cell_y = [&](std::int32_t y) { return (y - setup.view_y) * kTacticalCell; };
    for (const TacticalShip& s : setup.ships) {
        if (s.removed) {
            continue;
        }
        if (s.slot == 0) {
            if (art.planet) {
                const bool offset = setup.planet_size == 2;
                surface.draw(*art.planet, {cell_x(s.x) + (offset ? 9 : 0), cell_y(s.y) + (offset ? 7 : 0)});
            }
            continue;
        }
        const bool defender = s.owner != setup.attacker;
        const std::int32_t anim = tactical_engine_frame(setup.tick, s.slot);
        const auto key = ship_key(s, anim, defender);
        if (const auto it = art.ships.find(key); it != art.ships.end() && it->second) {
            const render::Point o = tactical_ship_offset(s.hull, s.facing);
            surface.draw(*it->second, {cell_x(s.x) + o.x, cell_y(s.y) + o.y});
        }
    }

    // The ring round the selected ship of the viewer.
    if (setup.selected > 0) {
        for (const TacticalShip& s : setup.ships) {
            if (s.slot != setup.selected || s.removed || s.owner != setup.viewer) {
                continue;
            }
            const auto& ring = art.rings[ring_size(s.hull)][static_cast<std::size_t>(wrap(setup.tick / 2, 4))];
            if (ring) {
                const render::Point o = ring_offset(s.hull);
                surface.draw(*ring, {cell_x(s.x) + o.x, cell_y(s.y) + o.y});
            }
        }
    }

    // The pointer's cell: a box of 20 x 20 pixels (clipped to the map).
    if (setup.hover_x >= 0 && setup.hover_y >= 0 && setup.hover_x < kTacticalViewCells &&
        setup.hover_y < kTacticalViewRows) {
        const std::int32_t x0 = setup.hover_x * kTacticalCell;
        const std::int32_t y0 = setup.hover_y * kTacticalCell;
        for (std::int32_t k = 0; k < kTacticalCell; ++k) {
            for (const render::Point p : {render::Point{x0 + k, y0}, render::Point{x0 + k, y0 + kTacticalCell - 1},
                                          render::Point{x0, y0 + k}, render::Point{x0 + kTacticalCell - 1, y0 + k}}) {
                if (p.y <= kTacticalMapClip.y2 && p.x <= kTacticalMapClip.x2) {
                    surface.pixels().put(p, kCellBoxColour);
                }
            }
        }
    }
    surface.clear_clip();

    // The panel: black windows with scan lines behind the picture's holes, then the frame and the buttons.
    for (const PanelWindow& w : kPanelWindows) {
        for (std::int32_t y = w.rect.y; y < w.rect.y + w.rect.h; ++y) {
            const bool line = y > w.rect.y && ((y % 2 != 0) == w.odd_rows);
            for (std::int32_t x = w.rect.x; x < w.rect.x + w.rect.w; ++x) {
                surface.pixels().put({x, y}, line ? kScanLineColour : kClearColour);
            }
        }
    }
    if (art.panel) {
        surface.draw(*art.panel, kTacticalPanelAt);
    }
}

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
    s.selected = state.current >= 0 && state.current < c.count ? state.current : -1;
    if (c.colony_slot >= 0 && c.colony_slot < c.colony_tab.count()) {
        const int planet = c.colony_tab.u16(c.colony_slot, 2);
        if (planet < state.planets.count()) {
            s.planet_type = state.planets.u8(planet, 8);
            s.planet_size = state.planets.u8(planet, 5);
        }
    }
    for (int i = 0; i < c.count && i < c.ships.count(); ++i) {
        TacticalShip t;
        t.slot = i;
        t.owner = c.ships.u8(i, sim::sf::owner);
        t.colour = t.owner < 8 && t.owner < c.players.count() ? c.players.u8(t.owner, 0x26) : 0;
        t.x = c.ships.u8(i, sim::sf::grid_x);
        t.y = c.ships.u8(i, sim::sf::grid_y);
        t.facing = c.ships.u8(i, 0x23);
        t.hull = c.ships.u8(i, sim::sf::hull_class);
        t.picture = c.ships.i16(i, 0xC4);
        t.removed = c.ships.u8(i, sim::sf::removed) != 0;
        s.ships.push_back(t);
    }
    return s;
}

TacticalScreen::TacticalScreen(TacticalSetup setup, std::shared_ptr<const TacticalArt> art,
                               std::unique_ptr<TacticalRun> run)
    : setup_(std::move(setup)), art_(std::move(art)), run_(std::move(run)) {}

TacticalScreen::~TacticalScreen() = default;

void TacticalScreen::play_round() {
    TacticalRun& r = *run_;
    if (!battle_) {
        battle_ = std::make_unique<sim::TacticalBattle>(r.state, *r.combat, *r.rules, r.pictures, r.options);
        // AUTO hands both sides to the computer for the rest of the battle (the same as AUTO from the start, #187).
        r.state.auto_attacker = 1;
        r.state.auto_defender = 1;
    }
    result_ = battle_->play_round();
    ++rounds_;
    const std::string unsupported = battle_->unsupported();
    ended_ = result_ != 0 || rounds_ >= r.max_rounds || !unsupported.empty();
    // The drawn set-up follows the state; the screen's own words (tick, pointer box) stay.
    TacticalSetup next = tactical_setup_from_state(r.state, setup_.viewer);
    next.tick = setup_.tick;
    next.hover_x = setup_.hover_x;
    next.hover_y = setup_.hover_y;
    setup_ = std::move(next);
    if (ended_ && r.on_end) {
        r.on_end(r, result_, rounds_, unsupported);
    }
}

Transition TacticalScreen::tick() {
    ++setup_.tick;
    if (auto_on_ && !ended_ && ++wait_ >= kTacticalTicksPerRound) {
        wait_ = 0;
        play_round();
    }
    if (ended_ && run_ && run_->in_turn && ++since_end_ >= run_->close_after) {
        return Transition::pop();  // the turn goes on
    }
    return Transition::stay();
}

Transition TacticalScreen::handle(const InputEvent& event) {
    const bool locked = run_ && run_->in_turn && !ended_;  // a battle of the turn must be fought to its end
    if (event.type == InputEvent::Type::key_down && (event.key == Key::escape || event.key == Key::enter) && !locked) {
        return Transition::pop();
    }
    if (event.type == InputEvent::Type::mouse_down && run_ && run_->in_turn && ended_) {
        return Transition::pop();
    }
    if (event.type == InputEvent::Type::mouse_move) {
        // The pointer's cell box follows the pointer over the map.
        const bool over_map =
            event.pos.x >= 0 && event.pos.y >= 0 && event.pos.y <= kTacticalMapClip.y2 + kTacticalCell;
        setup_.hover_x = over_map ? event.pos.x / kTacticalCell : -1;
        setup_.hover_y = over_map ? event.pos.y / kTacticalCell : -1;
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left && run_ &&
        run_->combat != nullptr && run_->rules != nullptr && !auto_on_) {
        const auto& b = kTacticalAutoButton;
        if (event.pos.x >= b.x1 && event.pos.x <= b.x2 && event.pos.y >= b.y1 && event.pos.y <= b.y2) {
            auto_on_ = true;
            wait_ = 0;
        }
    }
    return Transition::stay();
}

void TacticalScreen::draw(Surface& surface) {
    draw_tactical(surface, *art_, setup_);
}

}  // namespace openmoo2::ui
