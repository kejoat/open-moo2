// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The panels of mods beside a screen (#2846) without the player's data: their place in every window, at most twelve
// lines, the sheets, and that they take no click and show no word while something lies over the screen.
#include "openmoo2/ui/mod_panels.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/ui/game_scripts_screen.hpp"

using namespace openmoo2;
using namespace openmoo2::ui;

namespace {

using Type = InputEvent::Type;

std::int32_t six_wide(const TextLook& /*look*/, std::string_view text) {
    return static_cast<std::int32_t>(text.size()) * 6;
}
ModPage page_of(std::size_t texts, const std::string& words = "a") {
    ModPage out{.whose = "Mod \"One\""};
    for (std::size_t i = 0; i < texts; ++i) {
        out.parts.push_back({.kind = ModPagePart::Kind::text, .text = std::format("{}{}", words, i)});
    }
    return out;
}
// The Escape key.
InputEvent leave() {
    return {.type = Type::key_down, .key = Key::escape};
}

// Panels with art that has no pictures, beside the map.
struct Beside {
    ModPanels panels{};
    render::Size stage{1280, 540};
    Beside() { panels.set_art(std::make_shared<const MetalArt>()); }
    void look(bool on = true, bool free = true, std::string_view screen = "galaxy-map") {
        panels.look(screen, on, free, stage, 1);
    }
    // Where an event is in the picture of the screens, which begins behind the strip.
    bool event(Type type, render::Point at, MouseButton button = MouseButton::left) {
        InputEvent e;
        e.type = type;
        e.button = button;
        return panels.mouse(e, at, {at.x - panels.strip(), at.y});
    }
    // True when the panel has taken both halves of a click.
    bool click(render::Point at) {
        const bool down = event(Type::mouse_down, at);
        const bool up = event(Type::mouse_up, at);
        look();
        CHECK(down == up);
        return down && up;
    }
};
render::Point middle(const render::Rect& r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}

}  // namespace

// The screen beside a strip has at least the original's 640 columns and its 4:3, else there is only the tab.
TEST_CASE("panels of a mod: a strip only where the screen keeps its room", "[ui][mods][panel]") {
    struct Case {
        render::Size stage;
        bool strip;
    };
    for (const auto& [stage, strip] : {Case{{640, 480}, false},
                                       {{768, 480}, false},
                                       {{852, 480}, false},
                                       {{854, 480}, true},
                                       {{960, 540}, true},
                                       {{960, 720}, false},
                                       {{1024, 576}, true},
                                       {{1280, 540}, true},
                                       {{1280, 720}, true},
                                       {{1706, 480}, true}}) {
        INFO(stage.w << "x" << stage.h);
        CHECK(mod_panel_strip(stage, 1) == (strip ? kModPanelWidth : 0));
    }
    for (std::int32_t w = 640; w <= 2560; w += 2) {
        for (const std::int32_t h : {480, 540, 600, 720, 1080}) {
            for (const std::int32_t factor : {1, 2, 3}) {
                if (const std::int32_t strip = mod_panel_strip({w, h}, factor); strip > 0) {
                    REQUIRE(strip == kModPanelWidth * factor);
                    REQUIRE(w - strip >= 640);
                    REQUIRE((w - strip) * 3 >= h * 4);
                }
            }
        }
    }
}

TEST_CASE("panels of a mod: at most twelve lines, and the last one says that there is more", "[ui][mods][panel]") {
    const auto lines = [](const ModPage& page) { return mod_panel_block(page, six_wide).lines; };
    CHECK(lines(page_of(0)).empty());
    CHECK(lines(page_of(12)).size() == 12);
    CHECK(lines(page_of(12)).back().row.pieces.at(0).text == "a11");
    const auto more = lines(page_of(13));
    REQUIRE(more.size() == 12);
    CHECK(more.back().row.pieces.at(0).text == "...");
    CHECK(more[10].row.pieces.at(0).text == "a10");
    // One long text and a table: the same end.
    ModPage table{.parts = {{.kind = ModPagePart::Kind::table, .columns = {"a", "b"}}}};
    for (int i = 0; i < 500; ++i) {
        table.parts[0].rows.push_back({{.text = "colony"}, {.text = "12", .number = true}});
    }
    CHECK(lines(table).size() == 12);
    CHECK(lines(page_of(1, std::string(20'000, 'w'))).size() == 12);
    // Parts without a line, tables that name no column, make it no higher than twelve lines and the gaps between.
    ModPage hollow = page_of(1);
    hollow.parts.resize(199, {.kind = ModPagePart::Kind::table});
    hollow.parts.push_back({.kind = ModPagePart::Kind::text, .text = "b"});
    CHECK(mod_panel_block(hollow, six_wide).lines.size() == 2);
    CHECK(mod_panel_block(hollow, six_wide).height <= mod_panel_block(page_of(2), six_wide).height);
    CHECK(mod_panel_block(page_of(12), six_wide).height <= 24 + 12 * kModPagePitch + 11 * 6);
    // Every line stands below the one before it, within the block.
    const ModPanelBlock block = mod_panel_block(page_of(9), six_wide);
    std::int32_t last = kModPagePitch;  // the line that says whose it is
    for (const ModPanelBlock::Line& line : block.lines) {
        CHECK(line.y >= last);
        last = line.y + kModPagePitch;
    }
    CHECK(last == block.height);
}

// Words before bars take up to about half of the width before anything of them is cut; a cut one says all of itself at
// the pointer, and a whole one nothing.
TEST_CASE("panels of a mod: a name has its room, and a cut one its hint", "[ui][mods][panel]") {
    const auto bar = [](const std::string& words) {
        ModPage page{.parts = {{.kind = ModPagePart::Kind::bar, .text = words, .value = 3, .most = 6}}};
        return mod_panel_block(page, six_wide).lines.at(0).row;
    };
    const std::string fits(kModPanelText * 55 / 100 / 6, 'n');  // six pixels a letter
    const ModPageRow whole = bar(fits), cut = bar(fits + "n");
    CHECK(whole.pieces.at(0).text == fits);
    CHECK(whole.pieces.at(0).whole.empty());
    CHECK(whole.bar_width >= 40);
    CHECK(cut.pieces.at(0).text.ends_with("..."));
    CHECK(whole_text_at(whole, {5, 5}).empty());
    CHECK(whole_text_at(cut, {5, 5}) == fits + "n");
    CHECK(whole_text_at(cut, {5, -1}).empty());
    CHECK(whole_text_at(cut, {5, kModPagePitch}).empty());
    CHECK(whole_text_at(cut, {cut.pieces.at(0).width, 5}).empty());  // behind it
    // On the screen: the second of two panels, in both kinds of windows.
    for (const render::Size stage : {render::Size{1280, 540}, {640, 480}}) {
        INFO(stage.w);
        Beside b;
        b.stage = stage;
        b.look();
        ModPage page{.parts = {{.kind = ModPagePart::Kind::table,
                                .columns = {"", ""},
                                .rows = {{{.text = std::string(80, 'w')}, {.text = "12", .number = true}}}}}};
        b.panels.set_pages({page_of(2), page}, 1);
        if (!b.panels.open()) {
            CHECK(b.panels.next());
        }
        // The art of this test has no letters, so every text has the width 0 and nothing is cut: no hint anywhere.
        for (std::int32_t y = 0; y < stage.h; y += 7) {
            CHECK(b.panels.tooltip({40, y}, {40 - b.panels.strip(), y}).empty());
        }
        b.look(true, false);
        CHECK(b.panels.tooltip({40, 60}, {40 - b.panels.strip(), 60}).empty());
    }
}

TEST_CASE("panels of a mod: what does not fit stands on the next sheet, whole", "[ui][mods][panel]") {
    std::vector<ModPanelBlock> blocks;
    for (int i = 0; i < 8; ++i) {
        blocks.push_back(mod_panel_block(page_of(12), six_wide));
    }
    for (const std::int32_t height : {100, 300, 460, 520, 2000}) {
        const auto sheets = mod_panel_sheets(blocks, height);
        std::size_t next = 0;
        for (const auto& sheet : sheets) {
            REQUIRE_FALSE(sheet.empty());
            std::int32_t taken = 0;
            for (const std::size_t b : sheet) {
                CHECK(b == next);
                ++next;
                taken += blocks[b].height;
            }
            CHECK((taken <= height || sheet.size() == 1));
        }
        CHECK(next == blocks.size());
    }
    CHECK(mod_panel_sheets({}, 500).empty());
}

// The key opens, turns the sheets and closes; closed, the screen has the whole window again.
TEST_CASE("panels of a mod: the key and the clicks in a wide window", "[ui][mods][panel]") {
    Beside b;
    b.look(false);
    CHECK(b.panels.strip() == 0);
    CHECK_FALSE(b.panels.next());
    CHECK_FALSE(b.panels.tab());
    b.look();
    CHECK(b.panels.strip() == kModPanelWidth);
    b.panels.set_pages({page_of(8), page_of(8), page_of(8)}, 1);
    CHECK(b.panels.next());
    CHECK(b.panels.sheets() == 2);
    CHECK(b.panels.sheet() == 1);
    CHECK(b.panels.next());
    CHECK_FALSE(b.panels.open());
    b.look();
    CHECK(b.panels.strip() == 0);
    REQUIRE(b.panels.tab());
    CHECK(b.click(middle(*b.panels.tab())));
    CHECK(b.panels.strip() == kModPanelWidth);
    CHECK(b.click(middle(b.panels.more_button())));
    CHECK(b.panels.sheet() == 1);
    CHECK(b.click(middle(b.panels.more_button())));
    CHECK(b.panels.sheet() == 0);
    CHECK(b.click({50, 300}));  // its ground takes the click and does nothing
    CHECK(b.panels.strip() == kModPanelWidth);
    CHECK_FALSE(b.click({600, 300}));  // the screen's
    CHECK(b.click(middle(b.panels.fold_button())));
    CHECK(b.panels.strip() == 0);
}

TEST_CASE("panels of a mod: in a narrow window it opens over the picture", "[ui][mods][panel]") {
    Beside b;
    b.stage = {640, 480};
    b.look();
    b.panels.set_pages({page_of(4)}, 1);
    CHECK(b.panels.strip() == 0);
    CHECK_FALSE(b.panels.wants_pages());  // nothing is filled for a tab
    CHECK_FALSE(b.panels.body());
    const render::Rect tab = *b.panels.tab();
    CHECK(tab.w == 8);
    CHECK_FALSE(b.click({tab.w, tab.y + 10}));  // right beside it the screen begins
    CHECK(b.click(middle(tab)));
    REQUIRE(b.panels.wants_pages());
    REQUIRE(b.panels.body());
    const render::Rect body = *b.panels.body();
    CHECK(body.x > tab.w);
    CHECK(body.y >= 24);
    CHECK(body.y + body.h <= 480 - 24);
    CHECK(b.click(middle(body)));
    CHECK(b.panels.open());
    CHECK(b.click({600, 400}));  // beside it: closes, and the screen does not get the click
    CHECK_FALSE(b.panels.open());
    CHECK(b.panels.next());
    CHECK(b.panels.escape(leave()));
    CHECK_FALSE(b.panels.escape(leave()));
    // Another screen begins without it.
    CHECK(b.panels.next());
    b.look(true, true, "fleets");
    CHECK_FALSE(b.panels.open());
}

// The switches in the list of the game's mods stand side by side within its dark field, below three lines of text.
TEST_CASE("panels of a mod: the switches stand inside of their field", "[ui][mods][panel]") {
    const render::Rect field = kGameScriptsPanel.list();
    std::int32_t last = field.x + 90;  // the words before them
    for (std::size_t p = 0; p < kModPanelScreens.size(); ++p) {
        const render::Rect r = game_scripts_panel_rect(p);
        CHECK(r.x >= last);
        last = r.x + r.w;
        CHECK(r.y >= game_script_row_rect(kGameScriptRows - 1).y + 2 * kMetalRowPitch + 3 * 14);
        CHECK(r.y + r.h <= field.y + field.h - 6);
    }
    CHECK(last <= field.x + field.w - 6);
}

// A box, a turn: no word, no click, no key.
TEST_CASE("panels of a mod: nothing of them reacts while something lies over the screen",
          "[ui][mods][panel][security]") {
    for (const render::Size stage : {render::Size{640, 480}, {1280, 540}}) {
        INFO(stage.w);
        Beside b;
        b.stage = stage;
        b.look();
        b.panels.set_pages({page_of(12), page_of(12), page_of(12)}, 1);
        if (!b.panels.open()) {
            CHECK(b.panels.next());
        }
        REQUIRE(b.panels.body());
        const render::Point fold = middle(b.panels.fold_button()), next = middle(b.panels.more_button());
        // A press that began before the box came is not a click any more.
        CHECK(b.event(Type::mouse_down, fold));
        b.look(true, false);
        CHECK_FALSE(b.event(Type::mouse_up, fold));
        CHECK(b.panels.open());
        for (const render::Point at : {fold, next, render::Point{4, 210}, {60, 200}}) {
            CHECK_FALSE(b.event(Type::mouse_down, at));
            CHECK_FALSE(b.event(Type::mouse_up, at));
        }
        CHECK_FALSE(b.panels.next());
        CHECK_FALSE(b.panels.escape(leave()));
        CHECK_FALSE(b.panels.wants_pages());
        CHECK_FALSE(b.panels.tab());
        CHECK(b.panels.strip() == mod_panel_strip(stage, 1));  // the screen beside it does not move
    }
}

// Nothing under a panel answers: it covers the point, has a sound of its own, and the wheel turns nothing there.
TEST_CASE("panels of a mod: what lies under one is silent", "[ui][mods][panel]") {
    const auto event = [](Type type, MouseButton button = MouseButton::left) {
        InputEvent e;
        e.type = type;
        e.button = button;
        return e;
    };
    for (const render::Size stage : {render::Size{640, 480}, {1280, 540}}) {
        INFO(stage.w);
        Beside b;
        b.stage = stage;
        b.look();
        b.panels.set_pages({page_of(6)}, 1);
        if (!b.panels.open()) {
            const render::Point on_tab = middle(*b.panels.tab());
            CHECK(b.panels.covers(on_tab, on_tab));
            CHECK(b.panels.sound(event(Type::mouse_down), on_tab, on_tab) == ClickSound::field);
            CHECK_FALSE(b.panels.covers({400, 300}, {400, 300}));
            CHECK_FALSE(b.panels.sound(event(Type::mouse_down), {400, 300}, {400, 300}));
            CHECK(b.panels.next());
        }
        const auto at = [&b](render::Point p) { return render::Point{p.x - b.panels.strip(), p.y}; };
        const render::Rect body = *b.panels.body();
        const render::Point inside{body.x + 30, body.y + 50}, fold = middle(b.panels.fold_button());
        CHECK(b.panels.covers(inside, at(inside)));
        CHECK(b.panels.sound(event(Type::mouse_down), inside, at(inside)) == ClickSound::none);
        CHECK(b.panels.sound(event(Type::mouse_down), fold, at(fold)) == ClickSound::field);
        CHECK(b.panels.sound(event(Type::mouse_down, MouseButton::right), fold, at(fold)) == ClickSound::none);
        CHECK(b.event(Type::mouse_wheel, inside));
        CHECK_FALSE(b.event(Type::mouse_wheel, {600, 400}));
        // A click beside it closes the one over the picture and has the sound of that; beside a strip it is the
        // screen's.
        const auto beside = b.panels.sound(event(Type::mouse_down), {600, 400}, at({600, 400}));
        CHECK(beside == (stage.w == 640 ? std::optional{ClickSound::field} : std::nullopt));
        CHECK_FALSE(b.panels.covers({600, 400}, at({600, 400})));
        // Under a box nothing of it is there.
        b.look(true, false);
        CHECK_FALSE(b.panels.covers(inside, at(inside)));
        CHECK_FALSE(b.panels.sound(event(Type::mouse_down), inside, at(inside)));
        CHECK_FALSE(b.event(Type::mouse_wheel, inside));
    }
}

// What was dragged on the screen goes on over the panel.
TEST_CASE("panels of a mod: a drag that began on the screen is the screen's", "[ui][mods][panel]") {
    Beside b;
    b.look();
    b.panels.set_pages({page_of(4)}, 1);
    CHECK_FALSE(b.event(Type::mouse_down, {600, 300}));
    CHECK_FALSE(b.event(Type::mouse_move, {100, 300}));
    CHECK_FALSE(b.event(Type::mouse_up, {100, 300}));
    CHECK(b.event(Type::mouse_down, {100, 300}));
    // At 4:3 over the tab: the map that is dragged hears of every step, and the release opens nothing.
    Beside narrow;
    narrow.stage = {640, 480};
    narrow.look();
    const render::Point tab = middle(*narrow.panels.tab());
    CHECK(narrow.event(Type::mouse_move, tab));  // without a drag it is the tab's
    CHECK_FALSE(narrow.event(Type::mouse_down, {300, 300}));
    CHECK_FALSE(narrow.event(Type::mouse_move, tab));
    CHECK_FALSE(narrow.event(Type::mouse_up, tab));
    CHECK_FALSE(narrow.panels.open());
    CHECK(narrow.event(Type::mouse_move, tab));
}

// The strip is drawn when something of it is another one, not for each picture, and nothing of it on the screen.
TEST_CASE("panels of a mod: the strip is kept between two changes", "[ui][mods][panel]") {
    Beside b;
    b.look();
    b.panels.set_pages({page_of(4)}, 1);
    constexpr std::size_t kPitch = std::size_t{1280} * 4, kRows = 540;
    render::Rgba32Image stage{b.stage, std::vector<std::uint8_t>(kPitch * kRows, 7)};
    for (int n = 0; n < 5; ++n) {
        b.look();
        b.panels.set_pages({page_of(4)}, 1);
        b.panels.draw_strip(stage, 10);
    }
    CHECK(b.panels.drawings() == 1);
    std::size_t touched = 0;
    for (std::size_t y = 0; y < kRows; ++y) {
        for (std::size_t x = static_cast<std::size_t>(kModPanelWidth) * 4; x < kPitch; ++x) {
            touched += stage.bytes[y * kPitch + x] != 7 ? 1U : 0U;
        }
    }
    CHECK(touched == 0);
    b.panels.set_pages({page_of(5)}, 2);
    b.panels.draw_strip(stage, 10);
    CHECK(b.panels.drawings() == 2);
}

// ---- the goals of a campaign in the same strip (#2927) ----

TEST_CASE("goals beside the map: only in a wide window, and never a tab where there is no room",
          "[ui][campaign][goals][panel]") {
    Beside b;
    b.panels.set_goals("Goals");
    for (const render::Size stage : {render::Size{640, 480}, {768, 480}, {960, 720}}) {
        b.stage = stage;
        b.look();
        CHECK(b.panels.strip() == 0);
        CHECK_FALSE(b.panels.tab().has_value());
        CHECK_FALSE(b.panels.wants_pages());
        CHECK_FALSE(b.panels.next());  // the key stays free
        CHECK_FALSE(b.click({4, 220}));
    }
    b.stage = {1280, 540};
    b.look();
    CHECK(b.panels.strip() == kModPanelWidth);
    CHECK(b.panels.next());
    b.look();
    CHECK(b.panels.strip() == 0);
    CHECK(b.panels.tab().has_value());  // there the strip comes back
    CHECK(b.panels.next());
    b.look();
    CHECK(b.panels.strip() == kModPanelWidth);
}

TEST_CASE("goals beside the map: all the height, and its end stays above the button", "[ui][campaign][goals][panel]") {
    for (const std::size_t texts : {std::size_t{1}, std::size_t{20}, std::size_t{60}}) {
        for (const std::int32_t height : {300, 406, 646}) {
            const ModPanelBlock block = mod_panel_block(page_of(texts), six_wide, height);
            CAPTURE(texts, height, block.lines.size());
            CHECK(block.height <= height);
            CHECK((block.lines.back().row.pieces.at(0).text == "...") ==
                  (texts * 20 + 22 > static_cast<std::size_t>(height)));
        }
    }
    CHECK(mod_panel_block(page_of(60), six_wide, 646).lines.size() > kModPanelLines);
    CHECK(mod_panel_block(page_of(60), six_wide).lines.size() == kModPanelLines);  // a mod has its twelve as before
}

TEST_CASE("goals beside the map: the button tells once, and nothing under a box", "[ui][campaign][goals][panel]") {
    Beside b;
    b.look();
    CHECK(b.panels.goals_button().empty());  // the panels of mods have none
    b.panels.set_goals("Goals");
    b.look();
    b.panels.set_pages({page_of(3)}, 1);
    const render::Rect button = b.panels.goals_button();
    REQUIRE_FALSE(button.empty());
    CHECK(render::intersect(button, *b.panels.body()) == button);
    CHECK(b.click(middle(button)));
    CHECK(b.panels.take_goals_click());
    CHECK_FALSE(b.panels.take_goals_click());
    // Let go beside it: no click.
    CHECK(b.event(Type::mouse_down, middle(button)));
    CHECK(b.event(Type::mouse_up, {100, 100}));
    CHECK_FALSE(b.panels.take_goals_click());
    CHECK(b.event(Type::mouse_down, middle(button), MouseButton::right));
    CHECK(b.event(Type::mouse_up, middle(button), MouseButton::right));
    CHECK_FALSE(b.panels.take_goals_click());
    // A box lies over the map: the words stay, clicks go past it.
    b.look(true, false);
    CHECK(b.panels.strip() == kModPanelWidth);
    CHECK(b.panels.wants_pages());
    CHECK_FALSE(b.event(Type::mouse_down, middle(button)));
    CHECK_FALSE(b.panels.covers(middle(button), {0, 0}));
    b.panels.set_goals({});
    b.look(true, false);
    CHECK_FALSE(b.panels.wants_pages());  // a word of a mod is never below a box
}
