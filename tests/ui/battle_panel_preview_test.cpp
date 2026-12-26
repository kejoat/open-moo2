// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The small picture of a battle's panel on the page of its tiles (#1099): where it stands, that it follows every
// change, what it marks, and that nothing of it is there without tiles (640 columns).
#include "openmoo2/ui/battle_panel_preview.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/battle_panel_screen.hpp"
#include "openmoo2/ui/battle_windows.hpp"
#include "openmoo2/ui/native_look.hpp"

using namespace openmoo2;
using Content = ui::BattlePanelPreview::Content;

namespace {

constexpr std::array<std::int32_t, 7> kWidths{658, 854, 960, 1280, 1536, 1720, 2560};

const std::shared_ptr<const ui::PreviewRules>& rules() {
    static const auto loaded = [] {
        const auto all = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(all.has_value());
        return std::make_shared<const ui::PreviewRules>(ui::PreviewRules{all->combat, all->tactical, all->design, {}});
    }();
    return loaded;
}

// Without the player's data: no pictures and no letters, but the tiles with their tabs in a grey palette.
ui::BattlePanelPreview bare_preview() {
    auto map = std::make_shared<ui::TacticalArt>();
    for (std::size_t k = 0; k < map->palette.size(); ++k) {
        const auto v = static_cast<std::uint8_t>(k / 4);
        map->palette[k] = {v, v, v};
    }
    auto panel = std::make_shared<ui::TacticalPanelArt>();
    panel->fonts = std::make_shared<render::FontSet>();
    return {map, panel, rules(), Language::english};
}

ui::Surface grey_surface() {
    ui::Surface s;
    formats::Vga6Palette p{};
    for (std::size_t k = 0; k < p.size(); ++k) {
        const auto v = static_cast<std::uint8_t>(k / 4);
        p[k] = {v, v, v};
    }
    // Colours for the two kinds of frames that nothing else has.
    p[200] = ui::BattlePanelPreview::kNoRoom;
    p[201] = {0, 63, 0};
    s.set_palette(p);
    s.fill(201);
    return s;
}

std::vector<std::uint8_t> pixels(const ui::Surface& s) {
    const auto all = s.pixels().pixels();
    return {all.begin(), all.end()};
}

// Compared as one word: a failed list of all pixels would fill the log.
bool same(const ui::Surface& a, const ui::Surface& b) {
    return pixels(a) == pixels(b);
}

bool inside(render::Rect outer, render::Rect r) {
    return render::intersect(outer, r) == r;
}

}  // namespace

TEST_CASE("battle panel preview: the invented battle fills every tile", "[ui][tactical][wide]") {
    for (const Language language : {Language::english, Language::german}) {
        const sim::TacticalState s = ui::preview_battle(rules()->combat, language);
        CHECK(ui::tactical_weapon_lines(s, nullptr, rules()->combat, {}, 1, {}).size() == 5);
        CHECK(ui::tactical_weapon_lines(s, nullptr, rules()->combat, {}, 2, {}).size() == 5);
        CHECK(ui::tactical_special_lines(s, {}, 1).size() == 4);
        CHECK(ui::battle_ships_to_move(s, 0).size() == 3);
        CHECK(ui::battle_crew_rows(s, 2, language).size() == 4);
        const ui::TacticalPanelShip own = ui::tactical_panel_ship(s, 1, &rules()->design, &rules()->combat);
        const ui::TacticalPanelShip target = ui::tactical_panel_ship(s, 2, &rules()->design, &rules()->combat);
        CHECK_FALSE(own.name.empty());
        CHECK_FALSE(target.name.empty());
        CHECK(own.systems_lost == 0);
        CHECK(target.structure_lost > 0);
        CHECK(s.combat.ships.faults() == 0);
    }
}

TEST_CASE("battle panel preview: the picture stands between the lists and the note at every width",
          "[ui][settings][wide]") {
    const render::Rect room = ui::panel_page_picture_room();
    const render::Rect last = ui::panel_page_line_rect(ui::kPanelPageLines - 1);
    CHECK(room.y >= last.y + last.h);
    CHECK(inside(ui::kPagePanel.list(), room));
    const ui::BattlePanelPreview preview = bare_preview();
    for (std::int32_t width = 658; width <= 2560; width += 2) {
        INFO("width " << width);
        const render::Rect at = ui::BattlePanelPreview::place(room, width);
        REQUIRE(inside(room, at));
        REQUIRE(at.h >= 18);
        for (const ui::BattleTilePlace& t : ui::plan_battle_tiles(width, {}, true).tiles) {
            const render::Rect tile = ui::BattlePanelPreview::tile_place(at, width, t);
            REQUIRE(inside(at, tile));
            for (const BattleContent c : t.tabs) {
                const auto tab = preview.tab_place(at, width, t, c);
                REQUIRE(tab.has_value() == (c != BattleContent::ship));
                REQUIRE((!tab || inside(tile, *tab)));
            }
        }
    }
}

TEST_CASE("battle panel preview: it follows the lists and marks the tabs without room", "[ui][settings][wide]") {
    ui::BattlePanelPreview preview = bare_preview();
    const render::Rect room = ui::panel_page_picture_room();
    const auto drawn = [&](std::int32_t width, const BattlePanelTiles& tiles, std::optional<Content> focus = {}) {
        ui::Surface s = grey_surface();
        preview.draw(s, room, width, ui::plan_battle_tiles(width, tiles, true), tiles, focus);
        return s;
    };
    CHECK(same(drawn(640, {}), grey_surface()));  // no tiles, no picture
    for (const std::int32_t width : kWidths) {
        INFO("width " << width);
        const ui::Surface now = drawn(width, {});
        const render::Rect at = ui::BattlePanelPreview::place(room, width);
        // Only its own place is drawn, and all of it.
        bool own_place = true;
        for (std::int32_t y = 0; y < now.height(); ++y) {
            for (std::int32_t x = 0; x < now.width(); ++x) {
                own_place = own_place && (now.pixels().at({x, y}) != 201) == at.contains({x, y});
            }
        }
        CHECK(own_place);
        // Every change is seen at once, and gone with it.
        BattlePanelTiles changed;
        changed.own[1].as = TileState::hidden;  // the weapons, which every width has room for
        CHECK_FALSE(same(drawn(width, changed), now));
        CHECK(same(drawn(width, {}), now));
        CHECK_FALSE(same(drawn(width, {}, Content{true, BattleContent::ship}), now));
        // An orange frame at each tab that would be a tile, and nowhere else.
        const auto check = [&](const BattlePanelTiles& tiles) {
            const ui::Surface s = drawn(width, tiles);
            const ui::BattleTilePlan plan = ui::plan_battle_tiles(width, tiles, true);
            int wanting = 0;
            const auto side = [&](bool own, const auto& list) {
                for (const BattleTile& t : list) {
                    if (ui::tab_for_want_of_room(plan, own, t)) {
                        ++wanting;
                        const auto tab = preview.tab_place(at, width, *plan.find(own, t.what), t.what);
                        REQUIRE(tab.has_value());
                        CHECK(s.pixels().at({tab->x, tab->y}) == 200);
                        CHECK(s.pixels().at({tab->x + tab->w - 1, tab->y + tab->h - 1}) == 200);
                    }
                }
            };
            side(true, tiles.own);
            side(false, tiles.target);
            CHECK((std::ranges::count(pixels(s), std::uint8_t{200}) > 0) == (wanting > 0));
            return wanting;
        };
        const int wanting = check({});
        // From 1656 columns on every tile has its place; at 658 the crew is not seen at all, not even as a tab.
        CHECK((wanting > 0) == (width > 658 && width < 1656));
        check(changed);
    }
}

// The whole page with the player's pictures: at 640 columns not a pixel is other than without the picture; on wide
// ones only the picture, its note and the marked words are.
TEST_CASE("battle panel preview: the page with it in English and German (needs MOO2_LBX_DIR)", "[ui][native][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto art = ui::load_metal_art(assets);
    REQUIRE(art.has_value());
    for (const Language language : {Language::english, Language::german}) {
        const auto preview = ui::load_battle_panel_preview(assets, rules(), language);
        REQUIRE(preview.has_value());
        const auto page = [&](std::int32_t width, bool with) {
            ui::BattlePanelScreen screen(*art, {}, 854, true, language, {});
            screen.set_width_now([width] { return width; });  // the window has changed since the page was opened
            screen.set_preview(with ? *preview : nullptr);
            ui::Surface s;
            s.set_palette((*art)->palette);
            screen.draw(s);
            const ui::NativePainter painter(s, (*art)->palette, (*art)->fonts.get());
            CHECK(painter.wrap({.font = 2}, screen.note(), ui::kPageTextWidth).size() <= 3);
            const bool explained = screen.note().find("Orange") != std::string::npos;
            CHECK(explained == (with && width > 640 && width < 1656));
            return s;
        };
        CHECK(same(page(640, true), page(640, false)));
        for (const std::int32_t width : kWidths) {
            INFO("width " << width);
            const ui::Surface with = page(width, true), without = page(width, false);
            const render::Rect room = ui::panel_page_picture_room();
            bool changed = false, elsewhere = false;
            for (std::int32_t y = 0; y < room.y + room.h; ++y) {
                for (std::int32_t x = 0; x < with.width(); ++x) {
                    const bool other = with.pixels().at({x, y}) != without.pixels().at({x, y});
                    const bool pictured = room.contains({x, y});
                    changed = changed || (other && pictured);
                    // The words with "!" are orange: only the column of the states.
                    elsewhere = elsewhere || (other && !pictured && x < ui::panel_page_arrow_rect(1, false).x - 90);
                }
            }
            CHECK(changed);
            CHECK_FALSE(elsewhere);
        }
    }
}
