// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The small picture of a battle's panel on the page of its tiles (ui/battle_panel_preview.hpp).
#include "openmoo2/ui/battle_panel_preview.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <map>
#include <string_view>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/combat.hpp"
#include "openmoo2/ui/battle_tiles_view.hpp"
#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/wide_tactical.hpp"

namespace openmoo2::ui {
namespace {

namespace sf = sim::sf;

constexpr std::int32_t kPanelTop = kTacticalPanelAt.y, kPanelRows = kScreenSize.h - kPanelTop;
constexpr std::int32_t kTileTop = 360, kTileBottom = 470, kTabTop = 361, kTabBottom = 375;  // rows of the panel
constexpr int kOwnShip = 1, kTarget = 2;                                                    // records of the battle

// ---- the invented battle -------------------------------------------------------------------------------------------

struct InventedShip {
    int side, x, y, facing, hull, picture;
};
constexpr std::array<InventedShip, 7> kShips{{{0, 27, 33, 0, 4, 34},
                                              {1, 47, 33, 8, 4, 35},
                                              {0, 26, 26, 0, 2, 12},
                                              {0, 25, 39, 0, 2, 12},
                                              {0, 24, 45, 0, 1, 6},
                                              {1, 48, 27, 8, 2, 12},
                                              {1, 48, 39, 8, 1, 6}}};
// Kind of the weapon (the first column of the rules' table), how many of that kind stand before it, mounts, arc, shots.
struct InventedWeapon {
    int kind, skip, count, arc, ammo;
};
constexpr std::array<InventedWeapon, 5> kWeapons{
    {{0, 2, 5, 1, -1}, {0, 0, 8, 15, -1}, {1, 1, 4, 15, 5}, {3, 0, 6, 15, 10}, {4, 0, 2, 15, 1}}};

// The weapon of the rules, 0 when they have none of the kind.
int weapon_of(const sim::CombatRules& rules, int kind, int skip) {
    for (std::size_t id = 1; id < rules.weapons.size(); ++id) {
        if (rules.weapons[id][0] == kind && skip-- == 0) {
            return static_cast<int>(id);
        }
    }
    return 0;
}

void name_ship(sim::RecordTable& ships, int i, std::string_view name) {
    for (std::size_t k = 0; k < name.size() && static_cast<int>(k) + 1 < sf::owner; ++k) {
        ships.w8(i, static_cast<int>(k), static_cast<unsigned char>(name[k]));
    }
}

// One frame, a column thick, inside `r`.
void frame(Surface& surface, render::Rect r, std::uint8_t colour) {
    surface.pixels().fill_rect({r.x, r.y, r.w, 1}, colour);
    surface.pixels().fill_rect({r.x, r.y + r.h - 1, r.w, 1}, colour);
    surface.pixels().fill_rect({r.x, r.y, 1, r.h}, colour);
    surface.pixels().fill_rect({r.x + r.w - 1, r.y, 1, r.h}, colour);
}

// The part of the small picture that shows these columns and rows of the panel.
render::Rect scaled(render::Rect picture, std::int32_t width, std::int32_t from, std::int32_t to, std::int32_t top,
                    std::int32_t bottom) {
    const auto x = [&](std::int32_t v) { return picture.x + v * picture.w / width; };
    const auto y = [&](std::int32_t v) { return picture.y + (v - kPanelTop) * picture.h / kPanelRows; };
    constexpr std::int32_t kLeast = 3;  // a frame needs so much
    return {x(from), y(top), std::max(x(to) - x(from), kLeast), std::max(y(bottom) - y(top), kLeast)};
}

}  // namespace

sim::TacticalState preview_battle(const sim::CombatRules& rules, Language language) {
    constexpr int kFacing = 0x23, kPicture = 0xC4, kColour = 0x26, kHuman = 0x64, kFree = 0xFF, kSpecialOn = 0xB8;
    constexpr std::array<int, 4> kSpecials{sim::sp::jammer_a, sim::sp::defence_a, sim::sp::missile_field,
                                           sim::sp::security};
    const bool german = language == Language::german;
    sim::TacticalState s;
    sim::CombatState& c = s.combat;
    c.count = static_cast<int>(kShips.size()) + 1;
    c.ships = sim::RecordTable(sim::kCombatShipRecord, c.count);
    c.attacker_player = 0;
    c.defender_player = 1;
    c.players.w8(0, sim::pf::control, kHuman);
    c.players.w8(1, kColour, 3);
    sim::RecordTable& S = c.ships;
    S.w8(0, sf::removed, 1);  // no planet
    for (int i = 1; i < c.count; ++i) {
        const InventedShip& ship = kShips[static_cast<std::size_t>(i) - 1];
        const bool large = i <= kTarget;
        name_ship(S, i,
                  i == kOwnShip  ? (german ? "Eigenes Schiff" : "Your ship")
                  : i == kTarget ? (german ? "Ziel" : "Target")
                                 : (german ? "Schiff " : "Ship ") + std::to_string(i));
        for (const int field : {sf::owner, sf::original_owner}) {
            S.w8(i, field, ship.side);
        }
        S.w8(i, sf::grid_x, ship.x);
        S.w8(i, sf::grid_y, ship.y);
        S.w8(i, kFacing, ship.facing);
        S.w8(i, sf::hull_class, ship.hull);
        S.w16(i, kPicture, ship.picture);
        for (const int field : {sf::stasis_by, sf::tractor_target, sf::black_hole_by}) {
            S.w8(i, field, kFree);
        }
        S.w16(i, sf::leader, -1);
        S.w8(i, sf::crew_level, large ? 3 : 1);
        S.w16(i, sf::beam_attack, 100);
        S.w16(i, sf::beam_defence, 75);
        S.w16(i, sf::missile_defence, 50);
        S.w8(i, sf::marines, 20);
        S.w8(i, sf::drive, 3);
        S.w16(i, sf::drive_max, 60);
        S.w16(i, sf::drive_hp, 60);
        S.w16(i, sf::computer_max, 25);
        S.w16(i, sf::computer_hp, 25);
        S.w16(i, sf::shield_hp_max, 40);
        S.w16(i, sf::shield_hp, 40);
        S.w8(i, sf::shield_type, 2);
        S.w16(i, sf::shield_max, 100);
        for (int side = 0; side < 4; ++side) {
            S.w16(i, sf::shield_facing + 2 * side, 100);
        }
        S.w16(i, sf::structure_max, 200);
        S.w16(i, sf::structure_damage, i == kTarget ? 40 : 0);
        S.w16(i, sf::armour, 200);
        S.w16(i, sf::speed, 15);
        S.w16(i, sf::moves_left, 15);
        // Weapons and special systems.
        for (std::size_t k = 0; k < kWeapons.size(); ++k) {
            const InventedWeapon& w = kWeapons[k];
            const int slot = static_cast<int>(k);
            S.w16(i, sf::weapon(slot, sf::w_id), weapon_of(rules, w.kind, w.skip));
            S.w8(i, sf::weapon(slot, sf::w_count), w.count);
            S.w8(i, sf::weapon(slot, sf::w_shots), w.count);
            S.w8(i, sf::weapon(slot, sf::w_arc), w.arc);
            S.w16(i, sf::weapon(slot, sf::w_ammo), w.ammo);
            S.w8(i, sf::weapon(slot, sf::w_state), 1);
        }
        for (std::size_t k = 0; k < kSpecials.size(); ++k) {
            const int at = sf::specials + kSpecials[k] / 8;
            S.w8(i, at, S.u8(i, at) | (1 << (kSpecials[k] % 8)));
            S.w8(i, kSpecialOn + static_cast<int>(k), 1);
        }
    }
    // Whose turn it is, and the view of the small map.
    s.current = kOwnShip;
    s.turn_list.fill(-10);
    for (int i = 1; i < c.count; ++i) {
        s.turn_list[static_cast<std::size_t>(i) - 1] = static_cast<std::int16_t>(i);
    }
    s.view_x = 21;
    s.view_y = 25;
    return s;
}

// ---- places --------------------------------------------------------------------------------------------------------

BattlePanelPreview::BattlePanelPreview(std::shared_ptr<const TacticalArt> map,
                                       std::shared_ptr<const TacticalPanelArt> panel,
                                       std::shared_ptr<const PreviewRules> rules, Language language)
    : map_(std::move(map)), panel_(std::move(panel)), rules_(std::move(rules)), language_(language) {}

render::Rect BattlePanelPreview::place(render::Rect room, std::int32_t width) noexcept {
    std::int32_t w = std::min(room.w, width);
    std::int32_t h = (kPanelRows * w + width / 2) / width;
    if (h > room.h) {
        h = room.h;
        w = width * h / kPanelRows;
    }
    return {room.x + (room.w - w) / 2, room.y + (room.h - h) / 2, w, h};
}

render::Rect BattlePanelPreview::tile_place(render::Rect picture, std::int32_t width, const BattleTilePlace& tile) {
    return scaled(picture, width, tile.from, tile.to, kTileTop, kTileBottom);
}

std::optional<render::Rect> BattlePanelPreview::tab_place(render::Rect picture, std::int32_t width,
                                                          const BattleTilePlace& tile, BattleContent what) const {
    for (const BattleTab& t : battle_tabs(tile, tabs_.open(tile), language_)) {
        if (t.what == what) {
            return scaled(picture, width, t.from, t.to, kTabTop, kTabBottom);
        }
    }
    return std::nullopt;
}

// ---- drawing -------------------------------------------------------------------------------------------------------

// The panel at its own size, then every small pixel as the mean of those it stands for.
void BattlePanelPreview::make(std::int32_t width, const BattleTilePlan& plan, render::Size size) {
    sim::TacticalState state = preview_battle(rules_->combat, language_);
    const sim::TacticalBattle battle(state, rules_->combat, rules_->tactical, {}, rules_->battle);
    const TacticalSetup setup = tactical_setup_from_state(state, 0);
    const TacticalTarget target{.ship = kTarget};
    TacticalPanel panel =
        tactical_panel(state, &battle, rules_->combat, &rules_->design, panel_->texts, kOwnShip, false, target);
    panel.viewer = 0;
    panel.view = render::Point{state.view_x, state.view_y};
    const TacticalPortrait portrait = [&](int ship) { return tactical_portrait(*map_, setup, ship); };

    Surface large;
    large.set_width(width);
    large.set_palette(map_->palette);
    // Buttons and small map, then the tiles, as the battle screen does it.
    TacticalPanel middle = panel;
    middle.left = {};
    middle.right = {};
    middle.tabs = false;
    draw_between_tiles(large, plan, [&](Surface& on) {
        draw_tactical_panel_frame(on, *map_);
        draw_tactical_panel(on, *panel_, middle, state, rules_->combat, 0, portrait);
    });
    draw_battle_tiles(large,
                      {.plan = plan,
                       .tabs = tabs_,
                       .map = *map_,
                       .art = *panel_,
                       .panel = panel,
                       .state = state,
                       .in_portrait = state,
                       .rules = rules_->combat,
                       .design = &rules_->design,
                       .battle = &battle,
                       .shown = kOwnShip,
                       .target = target,
                       .viewer = 0,
                       .language = language_},
                      portrait);

    colours_.clear();
    colours_.reserve(static_cast<std::size_t>(size.w) * static_cast<std::size_t>(size.h));
    const formats::Vga6Palette& palette = large.palette();
    for (std::int32_t y = 0; y < size.h; ++y) {
        const std::int32_t top = kPanelTop + y * kPanelRows / size.h;
        const std::int32_t bottom = std::max(kPanelTop + (y + 1) * kPanelRows / size.h, top + 1);
        for (std::int32_t x = 0; x < size.w; ++x) {
            const std::int32_t from = x * width / size.w, to = std::max((x + 1) * width / size.w, from + 1);
            std::array<std::int32_t, 3> sum{};
            for (std::int32_t at = top; at < bottom; ++at) {
                const auto row = std::as_const(large).pixels().row(at);
                for (std::int32_t k = from; k < to; ++k) {
                    const formats::Vga6& p = palette[row[static_cast<std::size_t>(k)]];
                    sum[0] += p.r;
                    sum[1] += p.g;
                    sum[2] += p.b;
                }
            }
            const std::int32_t n = (bottom - top) * (to - from);
            const auto mean = [n](std::int32_t v) { return static_cast<std::uint8_t>((v + n / 2) / n); };
            colours_.push_back({mean(sum[0]), mean(sum[1]), mean(sum[2])});
        }
    }
    plan_ = plan;
    size_ = size;
    width_ = width;
    palette_.reset();
    OPENMOO2_LOG_DEBUG("ui", "battle panel preview: {} tiles, {} columns shown as {} x {}", plan.tiles.size(), width,
                       size.w, size.h);
}

// The nearest colours of the page's palette, each searched once.
void BattlePanelPreview::match(const formats::Vga6Palette& palette) {
    const ColourFinder finder(palette);
    std::map<std::array<std::uint8_t, 3>, std::uint8_t> known;
    pixels_.clear();
    pixels_.reserve(colours_.size());
    for (const formats::Vga6& c : colours_) {
        const auto [at, fresh] = known.try_emplace({c.r, c.g, c.b});
        if (fresh) {
            at->second = finder.closest(c);
        }
        pixels_.push_back(at->second);
    }
    palette_ = palette;
}

void BattlePanelPreview::draw(Surface& surface, render::Rect room, std::int32_t width, const BattleTilePlan& plan,
                              const BattlePanelTiles& wanted, std::optional<Content> focus) {
    if (plan.tiles.empty() || !map_ || !panel_ || !panel_->fonts || !rules_) {
        return;
    }
    const render::Rect at = place(room, width);
    if (width != width_ || size_ != render::Size{at.w, at.h} || !(plan == plan_)) {
        make(width, plan, {at.w, at.h});
    }
    if (!palette_ || *palette_ != surface.palette()) {
        match(surface.palette());
    }
    for (std::int32_t y = 0; y < at.h; ++y) {
        const auto from = pixels_.begin() + static_cast<std::ptrdiff_t>(y) * at.w;
        std::copy(from, from + at.w, surface.pixels().row(at.y + y).begin() + at.x);
    }

    // The frames: first the line under the pointer, then the tabs without room for a tile, which are never covered.
    const ColourFinder finder(surface.palette());
    if (const BattleTilePlace* tile = focus ? plan.find(focus->own, focus->what) : nullptr) {
        const std::uint8_t light = finder.closest(kFocus);
        frame(surface, tile_place(at, width, *tile), light);
        if (const auto tab = tile->tabs.size() > 1 ? tab_place(at, width, *tile, focus->what) : std::nullopt) {
            frame(surface, *tab, light);
        }
    }
    const auto mark = [&](bool own, const BattleTile& t) {
        if (tab_for_want_of_room(plan, own, t)) {
            if (const auto tab = tab_place(at, width, *plan.find(own, t.what), t.what)) {
                frame(surface, *tab, finder.closest(kNoRoom));
            }
        }
    };
    std::ranges::for_each(wanted.own, [&](const BattleTile& t) { mark(true, t); });
    std::ranges::for_each(wanted.target, [&](const BattleTile& t) { mark(false, t); });
}

Expected<std::shared_ptr<BattlePanelPreview>, std::string> load_battle_panel_preview(
    Assets& assets, std::shared_ptr<const PreviewRules> rules, Language language) {
    TacticalSetup setup = tactical_setup_from_state(preview_battle(rules->combat, language), 0);
    setup.all_pictures = false;  // the ships only as they stand
    auto map = load_tactical_art(assets, setup);
    if (!map) {
        return Unexpected<std::string>{map.error()};
    }
    auto panel = load_tactical_panel_art(assets);
    if (!panel) {
        return Unexpected<std::string>{panel.error()};
    }
    return std::make_shared<BattlePanelPreview>(*std::move(map), *std::move(panel), std::move(rules), language);
}

}  // namespace openmoo2::ui
