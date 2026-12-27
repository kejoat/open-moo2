// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which tiles a battle's panel has room for (#1015): the owner's rows at every width, what other lists do, the open
// tabs, and the page that changes the lists.
#include "openmoo2/ui/battle_tiles.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <random>
#include <string>
#include <vector>

#include "lost_press.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/ui/battle_letters.hpp"
#include "openmoo2/ui/battle_panel_screen.hpp"
#include "openmoo2/ui/battle_tiles_view.hpp"

using namespace openmoo2;
using ui::BattleTilePlan;

namespace {

// "H A/C/S | W/C Y H": ship, weapons with (A) and without numbers (W), crew, specials, systems, initiative.
std::string words(const BattleTilePlan& plan, std::string_view without = "") {
    constexpr std::string_view kLetters = "HWCYSI";
    std::array<std::string, 2> sides;
    for (const ui::BattleTilePlace& p : plan.tiles) {
        std::string tile;
        for (const BattleContent c : p.tabs) {
            char letter = kLetters[static_cast<std::size_t>(c)];
            letter = letter == 'W' && p.numbers ? 'A' : letter;
            if (without.find(letter) == std::string_view::npos || !p.own) {
                tile += (tile.empty() ? "" : "/") + std::string{letter};
            }
        }
        if (!tile.empty()) {
            std::string& side = sides[p.own ? 0 : 1];
            side += (side.empty() ? "" : " ") + tile;
        }
    }
    return plan.tiles.empty() ? "" : sides[0] + " | " + sides[1];
}

struct Line {
    std::int32_t from;
    std::string_view tiles;
};

// What must hold for every plan: inside the panel's ends, metal between all parts, nothing over another.
bool sound(const BattleTilePlan& plan, std::int32_t width) {
    struct Part {
        std::int32_t from, to;
    };
    std::vector<Part> parts;
    for (const auto& p : plan.tiles) {
        parts.push_back({p.from, p.to});
        if (p.tabs.empty() || (p.tabs.size() > 1 && p.has(BattleContent::ship))) {
            return false;
        }
    }
    parts.push_back({plan.buttons, plan.buttons + ui::kTileButtonsWide});
    parts.push_back({plan.map, plan.map + ui::kTileMapWide});
    std::ranges::sort(parts, {}, &Part::from);
    std::int32_t x = ui::kTileCap - ui::kTileGap;
    for (const Part& p : parts) {
        if (p.from < x + ui::kTileGap || p.to <= p.from) {
            return false;
        }
        x = p.to;
    }
    return x <= width - ui::kTileCap && plan.buttons + ui::kTileButtonsWide + ui::kTileGap == plan.map;
}

ui::InputEvent press(render::Point at, ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = button;
    e.pos = at;
    return e;
}

}  // namespace

// S120, local rule.md of #1015: the table.
TEST_CASE("battle tiles: the row of every width as the owner wrote them", "[ui][tactical][wide]") {
    constexpr std::array<Line, 13> kTable{{{640, ""},
                                           {658, "H W/Y | H"},
                                           {810, "H W/C/Y | Y H"},
                                           {822, "H W/C/S | Y/W/C H"},
                                           {844, "H W/C/S/Y | Y/W/C H"},
                                           {960, "H A/C/S/Y | Y/W/C H"},
                                           {1112, "H A/C/S/Y | W/C Y H"},
                                           {1138, "H A/C/S/Y/I | W/C Y H"},
                                           {1268, "H A/I C/S/Y | W/C Y H"},
                                           {1400, "H A/I C/S/Y | C W Y H"},
                                           {1532, "H A/I C/Y S | C W Y H"},
                                           {1656, "H A C/Y S I | C W Y H"},
                                           {2562, ""}}};
    // Q76, word for word: without the tabs for SYSTEMS and INITIATIVE, which stand where there is room for them.
    constexpr std::array<Line, 10> kRows{{{640, ""},
                                          {658, "H W | H"},
                                          {810, "H W/C | Y H"},
                                          {822, "H W/C/S | Y/W/C H"},
                                          {960, "H A/C/S | Y/W/C H"},
                                          {1112, "H A/C/S | W/C Y H"},
                                          {1268, "H A C/S | W/C Y H"},
                                          {1400, "H A C/S | C W Y H"},
                                          {1532, "H A C S | C W Y H"},
                                          {2562, ""}}};
    const auto expected = [](const auto& table, std::int32_t width) {
        std::string_view out;
        for (const Line& l : table) {
            out = width >= l.from ? l.tiles : out;
        }
        return std::string{out};
    };
    for (std::int32_t width = 640; width <= 2560; width += 2) {
        INFO("width " << width);
        const BattleTilePlan plan = ui::plan_battle_tiles(width, {}, true);
        REQUIRE(words(plan) == expected(kTable, width));
        REQUIRE(words(plan, "YI") == expected(kRows, width));
        REQUIRE((plan.tiles.empty() || sound(plan, width)));
    }
}

TEST_CASE("battle tiles: any list a player makes keeps its order, its tiles and the metal between them",
          "[ui][tactical][wide]") {
    std::mt19937 random{1015};
    for (int round = 0; round < 100; ++round) {
        BattlePanelTiles tiles;
        std::ranges::shuffle(tiles.own, random);
        std::ranges::shuffle(tiles.target, random);
        const auto choose = [&](BattleTile& t) { t.as = static_cast<TileState>(random() % 3); };
        std::ranges::for_each(tiles.own, choose);
        std::ranges::for_each(tiles.target, choose);
        mend_tiles(tiles);
        const bool numbers = random() % 4 != 0;
        INFO("own " << tiles_text(tiles.own) << " target " << tiles_text(tiles.target));
        std::size_t before = 0;
        for (std::int32_t width = 640; width <= 2560; width += 2) {
            const BattleTilePlan plan = ui::plan_battle_tiles(width, tiles, numbers);
            INFO("width " << width);
            if (plan.tiles.empty()) {
                REQUIRE(before == 0);  // more room never takes the tiles away
                continue;
            }
            REQUIRE(sound(plan, width));
            const auto last = static_cast<std::size_t>(plan.tiles.size());
            REQUIRE(last >= before);
            before = last;
        }
        REQUIRE(before > 0);
        // With all the room there is, every tile is what the player made it.
        const BattleTilePlan wide = ui::plan_battle_tiles(2560, tiles, numbers);
        for (const bool own : {true, false}) {
            const auto check = [&](const BattleTile& t) {
                REQUIRE((wide.find(own, t.what) != nullptr) == (t.as != TileState::hidden));
                REQUIRE((t.as != TileState::tile || wide.find(own, t.what)->tabs.front() == t.what ||
                         t.what == BattleContent::initiative));
            };
            if (own) {
                std::ranges::for_each(tiles.own, check);
            } else {
                std::ranges::for_each(tiles.target, check);
            }
        }
    }
}

TEST_CASE("battle tiles: the words of the tabs have the widths the rule counts with", "[ui][tactical][wide]") {
    for (std::size_t k = 1; k < kBattleContentCount; ++k) {
        const auto what = static_cast<BattleContent>(k);
        std::int32_t full = 0, brief = 0;
        for (const Language l : {Language::english, Language::german}) {
            full = std::max(full, ui::tab_word_columns(ui::tab_word(what, false, l)));
            brief = std::max(brief, ui::tab_word_columns(ui::tab_word(what, true, l)));
        }
        INFO(ui::tab_word(what, false, Language::english));
        CHECK(ui::tab_word_width(what).full == full);
        CHECK(ui::tab_word_width(what).brief == brief);
    }
    // Every tab stands in its tile and clear of the heads over the numbers, whichever is open.
    for (std::int32_t width = 658; width <= 1700; width += 2) {
        for (const ui::BattleTilePlace& p : ui::plan_battle_tiles(width, {}, true).tiles) {
            for (const BattleContent open : p.tabs) {
                for (const Language l : {Language::english, Language::german}) {
                    const auto tabs = ui::battle_tabs(p, open, l);
                    const bool heads = p.numbers && open == BattleContent::weapons;
                    INFO("width " << width);
                    REQUIRE((tabs.empty() || tabs.back().to <= p.to - 4 - (heads ? ui::kTileHeadsWide : 0)));
                }
            }
        }
    }
}

TEST_CASE("battle tiles: the tab a player opened stays when tiles join or part", "[ui][tactical][wide]") {
    ui::BattleOpenTabs tabs;
    const auto open_at = [&](std::int32_t width, BattleContent what) {
        const BattleTilePlan plan = ui::plan_battle_tiles(width, {}, true);
        return tabs.open(*plan.find(true, what));
    };
    CHECK(open_at(960, BattleContent::crew) == BattleContent::weapons);
    CHECK(open_at(1280, BattleContent::crew) == BattleContent::crew);
    tabs.click(true, BattleContent::specials);
    CHECK(open_at(960, BattleContent::crew) == BattleContent::specials);
    CHECK(open_at(1280, BattleContent::crew) == BattleContent::specials);
    CHECK(open_at(1280, BattleContent::weapons) == BattleContent::weapons);
    // The key goes through all that is not seen, and round again.
    const BattleTilePlan plan = ui::plan_battle_tiles(1280, {}, true);
    std::vector<BattleContent> seen;
    for (int k = 0; k < 8; ++k) {
        REQUIRE(tabs.next(plan, true));
        for (const auto& p : plan.tiles) {
            if (p.own) {
                seen.push_back(tabs.open(p));
            }
        }
    }
    for (const BattleTile& t : BattlePanelTiles{}.own) {
        CHECK(std::ranges::count(seen, t.what) > 0);
    }
    const BattleTilePlan whole = ui::plan_battle_tiles(1800, {}, true);
    CHECK_FALSE(tabs.next(whole, false));  // every tile of the target has one tab only
}

TEST_CASE("battle tiles: Classic and a switched-off panel have none", "[ui][tactical][classic]") {
    CHECK(ui::battle_tiles_for(1280, ComfortFeatures::none()).tiles.empty());
    const ComfortSettings stored;  // all on
    CHECK_FALSE(ui::battle_tiles_for(1280, stored.comforts).tiles.empty());
    CHECK(effective_comfort_settings(stored, true).comforts == ComfortFeatures::none());
    CHECK(ui::battle_tiles_for(640, stored.comforts).tiles.empty());
    ComfortFeatures off;
    off.battle_tiles = false;
    CHECK(ui::battle_tiles_for(1280, off).tiles.empty());
    CHECK(ui::battle_tiles_note("battle_tiles", 640, off).has_value());
    CHECK_FALSE(ui::battle_tiles_note("battle_tiles", 854, off).has_value());
    CHECK(ui::battle_tiles_note("battle_numbers", 854, off).has_value());
    CHECK_FALSE(ui::battle_tiles_note("battle_numbers", 960, off).has_value());
    CHECK_FALSE(ui::battle_tiles_note("quick_save", 640, off).has_value());
}

// The third sketch of Q81: a click on the state, the arrows, and the three buttons.
TEST_CASE("battle tiles: the page changes the lists at once and gives them back", "[ui][settings]") {
    BattlePanelTiles told;
    int changes = 0;
    ui::BattlePanelScreen page(nullptr, {}, 1280, true, Language::english, [&](const BattlePanelTiles& t) {
        told = t;
        ++changes;
    });
    const auto middle = [](render::Rect r) { return render::Point{r.x + r.w / 2, r.y + r.h / 2}; };
    constexpr std::size_t kShip = 1, kWeapons = 2, kCrew = 3, kTargetCrew = 8;
    page.handle(press(middle(ui::panel_page_line_rect(kCrew))));
    CHECK(told.own[2] == BattleTile{BattleContent::crew, TileState::tab});
    page.handle(press(middle(ui::panel_page_line_rect(kCrew)), ui::MouseButton::right));
    CHECK(told == BattlePanelTiles{});
    page.handle(press(middle(ui::panel_page_arrow_rect(kCrew, false))));
    CHECK(told.own[1].what == BattleContent::crew);
    CHECK(told.own[2].what == BattleContent::weapons);
    const int now = changes;
    page.handle(press(middle(ui::panel_page_arrow_rect(kShip, false))));  // the first one stays
    page.handle(press(middle(ui::panel_page_line_rect(0))));              // a heading
    CHECK(changes == now);
    page.handle(press(middle(ui::panel_page_line_rect(kShip))));  // a picture is never a tab
    CHECK(told.own[0].as == TileState::hidden);
    page.handle(press(middle(ui::panel_page_line_rect(kTargetCrew))));
    CHECK(told.target[0].as == TileState::tab);
    // Cancel: as it was when the page opened.
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    page.handle(escape);
    CHECK(told == BattlePanelTiles{});

    // One tile beside the ship always stays, by the page and from the file.
    BattlePanelTiles one;
    for (BattleTile& t : one.own) {
        t.as = t.what == BattleContent::crew ? TileState::tile : TileState::hidden;
    }
    CHECK(next_tile_state(one.own, 2, true) == TileState::tab);
    CHECK(next_tile_state(one.own, 2, true, -1) == TileState::tab);
    one.own[2].as = TileState::hidden;
    mend_tiles(one);
    CHECK(one.own[1] == BattleTile{BattleContent::weapons, TileState::tile});
    // What the page says about tiles that have no room.
    ui::BattlePanelScreen narrow(nullptr, {}, 854, true, Language::english, {});
    ui::InputEvent over = press(middle(ui::panel_page_line_rect(kCrew)));
    over.type = ui::InputEvent::Type::mouse_move;
    narrow.handle(over);
    CHECK(narrow.note().starts_with("A tab for now"));
    over.pos = middle(ui::panel_page_line_rect(kWeapons));
    narrow.handle(over);
    CHECK(narrow.note().starts_with("Click"));
}

TEST_CASE("lost press: battle numbers page (#1507)", "[ui][lost-press]") {
    int acts = 0;
    lost_press::check<ui::BattlePanelScreen>(
        [&] {
            return std::make_unique<ui::BattlePanelScreen>(nullptr, BattlePanelTiles{}, 854, true, Language::english,
                                                           [&acts](const BattlePanelTiles&) { ++acts; });
        },
        {.acts = [&acts] { return acts; }});
}
