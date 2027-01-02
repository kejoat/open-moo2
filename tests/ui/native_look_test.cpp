// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The shared parts of the added screens (#233): cutting and stretching pictures, the scroll bar, buttons and the help
// box, with made-up pictures. The last case checks with the player's own data that every text has room in both
// languages (MOO2_LBX_DIR, owner's PC only).
#include "openmoo2/ui/native_look.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../../src/ui/src/info_draw.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/key_texts.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/ui/battle_tiles_view.hpp"
#include "openmoo2/ui/campaign_note.hpp"
#include "openmoo2/ui/editor_keys.hpp"
#include "openmoo2/ui/empire_room.hpp"
#include "openmoo2/ui/galaxy_settings_screen.hpp"
#include "openmoo2/ui/info_own_pages.hpp"
#include "openmoo2/ui/info_screen.hpp"
#include "openmoo2/ui/key_help_screen.hpp"
#include "openmoo2/ui/key_page_screen.hpp"
#include "openmoo2/ui/minefield_help.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/note_screens.hpp"
#include "openmoo2/ui/report_screen.hpp"
#include "openmoo2/ui/rules_screen.hpp"
#include "openmoo2/ui/settings_pages.hpp"
#include "openmoo2/ui/settings_screen.hpp"
#include "openmoo2/ui/star_system_popup.hpp"

using namespace openmoo2;
using ui::PixelImage;

namespace {

// Input events for the screen under test.
ui::InputEvent mouse(ui::InputEvent::Type type, render::Point p, ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = type;
    e.pos = p;
    e.button = button;
    return e;
}
constexpr auto kDown = ui::InputEvent::Type::mouse_down;
constexpr auto kUp = ui::InputEvent::Type::mouse_up;
constexpr auto kMove = ui::InputEvent::Type::mouse_move;

// Pixel value = 10 * row + column.
PixelImage numbered(render::Size size) {
    PixelImage img(size);
    for (std::int32_t y = 0; y < size.h; ++y) {
        for (std::int32_t x = 0; x < size.w; ++x) {
            img.set(x, y, static_cast<std::int16_t>(10 * y + x));
        }
    }
    return img;
}

// One row of pixels as text.
std::string row_text(const PixelImage& img, std::int32_t y) {
    std::string out;
    for (std::int32_t x = 0; x < img.size.w; ++x) {
        out += std::to_string(img.at(x, y)) + " ";
    }
    return out;
}

}  // namespace

TEST_CASE("native look: a sprite becomes pixels with its gaps transparent", "[ui][native]") {
    render::Sprite raw;
    raw.size = {3, 1};
    raw.coding = render::Sprite::Coding::raw;
    raw.bytes = {5, 0, 7};
    CHECK(row_text(ui::to_pixels(raw), 0) == "5 -1 7 ");
    render::Sprite rle;
    rle.size = {4, 2};
    rle.runs = {{1, 0, 2, 0, 2}};
    rle.bytes = {8, 9};
    const PixelImage img = ui::to_pixels(rle);
    CHECK(row_text(img, 0) == "-1 -1 -1 -1 ");
    CHECK(row_text(img, 1) == "-1 -1 8 9 ");
}

TEST_CASE("native look: pictures grow by repeating the part before the cut", "[ui][native]") {
    const PixelImage img = numbered({6, 3});
    const PixelImage wide = ui::stretched(img, {5, 0}, {4, 0}, {2, 0});
    CHECK(wide.size == render::Size{11, 3});
    CHECK(row_text(wide, 0) == "0 1 2 3 2 3 2 3 2 4 5 ");
    const PixelImage tall = ui::stretched(img, {0, 2}, {0, 2}, {0, 1});
    CHECK(tall.size == render::Size{6, 5});
    CHECK(tall.at(0, 1) == 10);
    CHECK(tall.at(0, 2) == 10);
    CHECK(tall.at(0, 3) == 10);
    CHECK(tall.at(0, 4) == 20);
    // Narrower: the middle columns go, both ends stay.
    CHECK(row_text(ui::with_width(img, 4), 0) == "0 1 4 5 ");
    CHECK(ui::with_width(img, 9).size.w == 9);
    CHECK(ui::with_width(img, 9).at(8, 0) == 5);
}

TEST_CASE("native look: tiles and blank button faces wipe lettering", "[ui][native]") {
    PixelImage img = numbered({6, 1});
    ui::fill_with_tile(img, {2, 0, 4, 1}, {0, 0, 2, 1});
    CHECK(row_text(img, 0) == "0 1 0 1 0 1 ");
    PixelImage button = numbered({4, 6});
    button.set(1, 2, 99);
    button.set(1, 3, 99);
    const PixelImage blank = ui::blank_face(button, {1, 1, 2, 4});
    CHECK(blank.at(1, 2) == 1);   // upper half: the row above
    CHECK(blank.at(1, 3) == 51);  // lower half: the row below
    CHECK(blank.at(0, 2) == 20);  // outside the lettering nothing changes
}

TEST_CASE("native look: a wiped face has no seam between the rows above and below", "[ui][native]") {
    formats::Vga6Palette greys{};
    for (std::uint8_t i = 0; i < 64; ++i) {
        greys[i] = {i, i, i};
    }
    PixelImage button({4, 6}, 60);
    for (std::int32_t x = 0; x < 4; ++x) {
        button.set(x, 0, 20);
        button.set(x, 5, 30);
    }
    const PixelImage blank = ui::blank_face(button, {1, 1, 2, 4}, greys);
    CHECK(row_text(blank, 0) == "20 20 20 20 ");
    CHECK(row_text(blank, 1) == "60 22 22 60 ");
    CHECK(row_text(blank, 4) == "60 28 28 60 ");
    CHECK(row_text(blank, 5) == "30 30 30 30 ");
}

TEST_CASE("native look: the scroll bar follows wheel, arrows, track and thumb", "[ui][native]") {
    ui::ListScroller s({100, 50, ui::kScrollBarWidth, 200}, 10);
    s.set_total(8);
    CHECK_FALSE(s.scrolls());
    CHECK(s.handle(mouse(kDown, {105, 60})));  // still the bar's click, but nothing moves
    CHECK(s.first() == 0);
    CHECK_FALSE(s.pressed_arrow());

    s.set_total(30);
    ui::InputEvent wheel;
    wheel.type = ui::InputEvent::Type::mouse_wheel;
    wheel.wheel = -2;
    CHECK(s.handle(wheel));
    CHECK(s.first() == 2 * ui::ListScroller::kWheelRows);
    wheel.wheel = 9;
    s.handle(wheel);
    CHECK(s.first() == 0);

    const render::Rect down = s.arrow(1);
    s.handle(mouse(kDown, {down.x + 3, down.y + 3}));
    CHECK(s.first() == 1);
    CHECK(s.pressed_arrow() == 1);
    s.handle(mouse(kUp, {down.x + 3, down.y + 3}));
    CHECK_FALSE(s.pressed_arrow());
    s.handle(mouse(kDown, {s.arrow(0).x + 3, s.arrow(0).y + 3}));
    CHECK(s.first() == 0);
    s.handle(mouse(kUp, {0, 0}));

    // The thumb covers its share of the track, starts at its top and ends at its bottom.
    const render::Rect track = s.track();
    const render::Rect top = s.thumb();
    CHECK(top.y >= track.y);
    s.scroll_to(1000);
    CHECK(s.first() == 20);
    const render::Rect bottom = s.thumb();
    CHECK(bottom.h == top.h);
    CHECK(bottom.y + bottom.h <= track.y + track.h);
    CHECK(bottom.y > top.y);
    // A press on the thumb keeps its place; dragging to the top shows the first row; after the release it rests.
    s.handle(mouse(kDown, {bottom.x + 2, bottom.y + 5}));
    CHECK(s.dragging());
    CHECK(s.first() == 20);
    s.handle(mouse(kMove, {300, track.y - 50}));
    CHECK(s.first() == 0);
    s.handle(mouse(kUp, {300, track.y - 50}));
    CHECK_FALSE(s.dragging());
    CHECK_FALSE(s.handle(mouse(kMove, {bottom.x, bottom.y})));
    CHECK(s.first() == 0);
    // A press in the empty track brings the thumb there.
    s.handle(mouse(kDown, {track.x + 5, track.y + track.h - 2}));
    CHECK(s.first() == 20);
    s.handle(mouse(kUp, {0, 0}));
    CHECK_FALSE(s.handle(mouse(kDown, {90, 60})));  // beside the bar

    s.scroll_to(5);
    s.show(5);
    CHECK(s.first() == 5);
    s.show(15);
    CHECK(s.first() == 6);
    s.show(2);
    CHECK(s.first() == 2);
    s.set_total(4);
    CHECK(s.first() == 0);
}

TEST_CASE("native look: buttons act on the release over the pressed button", "[ui][native]") {
    ui::ButtonRow b({{0, 0, 10, 10}, {20, 0, 10, 10}});
    CHECK_FALSE(b.handle(mouse(kDown, {5, 5})));
    CHECK(b.held() == 0);
    b.handle(mouse(kMove, {25, 5}));  // off the button: drawn up again, but still active
    CHECK_FALSE(b.held());
    CHECK(b.active());
    b.handle(mouse(kMove, {5, 5}));
    CHECK(b.held() == 0);
    CHECK(b.handle(mouse(kUp, {5, 5})) == 0);
    CHECK_FALSE(b.active());
    // Released elsewhere, pressed with another mouse button, or disabled: no click.
    b.handle(mouse(kDown, {5, 5}));
    CHECK_FALSE(b.handle(mouse(kUp, {25, 5})));
    b.handle(mouse(kDown, {5, 5}, ui::MouseButton::right));
    CHECK_FALSE(b.handle(mouse(kUp, {5, 5}, ui::MouseButton::right)));
    b.enable(1, false);
    b.handle(mouse(kDown, {25, 5}));
    CHECK_FALSE(b.held());
    CHECK_FALSE(b.handle(mouse(kUp, {25, 5})));
    // A release without a press before it (the press closed another screen) is nobody's click.
    CHECK_FALSE(b.handle(mouse(kUp, {5, 5})));
}

TEST_CASE("native look: capitals with umlauts", "[ui][native]") {
    CHECK(ui::upper_utf8("Accept") == "ACCEPT");
    CHECK(ui::upper_utf8("Zurück, Öl, größer") == "ZURÜCK, ÖL, GRÖSSER");
}

TEST_CASE("native look: the help box closes with the next click or key", "[ui][native]") {
    ui::HelpBoxScreen box(nullptr, "Title", "Text");
    CHECK_FALSE(box.opaque());
    CHECK(box.handle(mouse(kMove, {5, 5})).kind == ui::Transition::Kind::stay);
    CHECK(box.handle(mouse(kUp, {5, 5}, ui::MouseButton::right)).kind == ui::Transition::Kind::stay);
    CHECK(box.handle(mouse(kDown, {5, 5})).kind == ui::Transition::Kind::pop);
    ui::InputEvent key;
    key.key = ui::Key::escape;
    CHECK(box.handle(key).kind == ui::Transition::Kind::pop);
    ui::Surface s;
    box.draw(s);  // without pictures it draws nothing
    CHECK(s.pixels().at({320, 240}) == 0);
}

namespace {

// The greatest step of the brightness (0 .. 255) from a pixel to its right neighbour in the rows and columns given.
std::int32_t greatest_step(const PixelImage& face, const formats::Vga6Palette& palette, render::Rect part) {
    const auto light = [&](std::int32_t x, std::int32_t y) {
        const formats::Vga6& c = palette[static_cast<std::size_t>(std::max<std::int16_t>(face.at(x, y), 0))];
        return 4 * (c.r * 30 + c.g * 59 + c.b * 11) / 100;
    };
    std::int32_t most = 0;
    for (std::int32_t y = part.y; y < part.y + part.h; ++y) {
        for (std::int32_t x = part.x; x < part.x + part.w; ++x) {
            most = std::max(most, std::abs(light(x + 1, y) - light(x, y)));
        }
    }
    return most;
}

}  // namespace

TEST_CASE("native look: the light of the brown button runs on behind the word without an edge (#3034)",
          "[ui][native]") {
    formats::Vga6Palette greys{};
    for (std::size_t i = 0; i < 64; ++i) {
        const auto v = static_cast<std::uint8_t>(i);
        greys[i] = {v, v, v};
    }
    // Metal with light that fades from both ends into the place of the word, and dark strokes on it.
    PixelImage button({68, 21});
    PixelImage plain = button;
    for (std::int32_t y = 0; y < button.size.h; ++y) {
        for (std::int32_t x = 0; x < button.size.w; ++x) {
            const std::int32_t from_end = std::min(x, button.size.w - 1 - x);
            const std::int32_t rows = std::min(y, button.size.h - 1 - y);
            plain.set(x, y, static_cast<std::int16_t>(24 + std::max(20 - from_end, 0) * rows / 10));
            const bool stroke = y >= 7 && y < 16 && x >= 13 && x < 56 && (x / 3) % 2 == 1;
            button.set(x, y, stroke ? std::int16_t{2} : plain.at(x, y));
        }
    }
    const PixelImage blank = ui::clear_button_face(button, false, greys);
    constexpr render::Rect kWord{11, 7, 46, 9};
    CHECK(greatest_step(blank, greys, kWord) <= 12);  // three greys; a box filled from above and below has more
    CHECK(greatest_step(ui::blank_face(button, {12, 7, 44, 9}, greys), greys, kWord) > 12);
    std::int32_t dark = 0, changed = 0;
    for (std::int32_t y = 0; y < button.size.h; ++y) {
        for (std::int32_t x = 0; x < button.size.w; ++x) {
            dark += blank.at(x, y) < 20 ? 1 : 0;
            const bool beside = x < 10 || x >= 60 || y < 5 || y >= 19;
            changed += beside && blank.at(x, y) != button.at(x, y) ? 1 : 0;
        }
    }
    CHECK(dark == 0);
    CHECK(changed == 0);
}

TEST_CASE("native look: no line on the brown buttons of the player's data (#3034, needs MOO2_LBX_DIR)",
          "[ui][native][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto console = ui::load_console_art(assets);
    REQUIRE(console);
    // Where the painted word began and ended; before, the light fell by up to 22, held by up to 38 from pixel to pixel.
    for (const render::Rect edge : {render::Rect{10, 8, 5, 7}, render::Rect{53, 8, 5, 7}}) {
        CAPTURE(edge.x);
        CHECK(greatest_step((*console)->button.faces[0], (*console)->palette, edge) <= 14);
        CHECK(greatest_step((*console)->button.faces[1], (*console)->palette, {edge.x + 1, 9, 5, 9}) <= 14);
    }
}

TEST_CASE("native look: every text has room in English and German (needs MOO2_LBX_DIR)", "[ui][native][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto metal = ui::load_metal_art(assets);
    REQUIRE(metal);
    const auto console = ui::load_console_art(assets);
    REQUIRE(console);
    ui::Surface surface;
    surface.set_palette((*metal)->palette);
    const ui::NativePainter painter(surface, (*metal)->palette, (*metal)->fonts.get());
    const ui::TextLook body{.font = 2};
    KeyBindings long_keys;
    for (auto& keys : long_keys.keys) {
        keys = {KeyChord{KeyChord::Kind::tab, 0, true}, KeyChord{}};
    }
    for (const Language lang : {Language::english, Language::german}) {
        const ui::SettingsLayout at;
        const std::int32_t value_left = at.volume(0).x;
        const std::int32_t label_left = at.panel().at.x + ui::kMetalLabelX;
        for (const ui::SettingRow& row : ui::settings_rows()) {
            INFO("setting: " << row.label.in(lang));
            const std::int32_t label = painter.width(body, row.label.in(lang));
            std::int32_t room = at.line(0).x + at.line(0).w - label_left - 8;
            if (row.kind == ui::SettingKind::volume) {
                room = value_left - label_left - 8;
            }
            for (const ui::SettingChoice& c : row.choices) {
                CHECK(label + 10 + painter.width(body, c.label.in(lang)) <= room);
            }
            if (row.other) {
                CHECK(label + 10 + painter.width(body, row.other->in(lang)) <= room);
            }
            CHECK(label <= room);
            const auto lines = [&](const KeyBindings& keys, KeyForm form, std::string_view more = {}) {
                return painter
                    .wrap(body, with_keys(row.help.in(lang), keys, lang, form) + std::string{more}, ui::kPageTextWidth)
                    .size();
            };
            CHECK(lines(KeyBindings{}, KeyForm::full) <= 3);
            CHECK(lines(long_keys, KeyForm::brief) <= 3);  // what a page writes when the player's keys are long (#892)
            // With what is said about the tiles of a battle that have no room (#891).
            for (const std::int32_t width : {640, 854}) {
                if (const auto more = ui::battle_tiles_note(row.key, width, ComfortFeatures{})) {
                    CHECK(lines(KeyBindings{}, KeyForm::full, " " + std::string{more->in(lang)}) <= 3);
                }
            }
        }
        CHECK(painter.width(body, ui::note_strip_words(lang, long_keys)) <= ui::kPopupSize.w - 8);
        for (const ui::SettingsPageInfo& page : ui::kSettingsPages) {
            INFO("page: " << page.name);
            CHECK(painter.width(body, page.title.in(lang)) <= at.line(0).x + at.line(0).w - label_left - 8);
            CHECK(painter.wrap(body, page.about.in(lang), ui::kPageTextWidth).size() <= 3);
        }
        // The three buttons of every page stand in the frame, and that clear of the picture's edges at 640 columns.
        for (const ui::PageButton button : ui::kPageButtons) {
            const render::Rect at_page = ui::page_button_rect(ui::kPagePanel, button);
            CHECK(render::intersect(at_page, ui::kPagePanel.rect()) == at_page);
            CHECK_FALSE(ui::page_button_word(button).in(lang).empty());
        }
        CHECK(ui::kPagePanel.rect().x >= 100);
        CHECK(ui::kPagePanel.rect().x + ui::kPagePanel.rect().w <= 540);
        // The page of the keys: a name ends before its first key, a key before the next cell, also with the marks.
        const render::Rect first = ui::key_page_cell_rect(0, 0);
        CHECK(first.x + first.w <= ui::key_page_cell_rect(0, 1).x);
        for (const KeyAction& action : kKeyActions) {
            INFO("action: " << action.id);
            CHECK(ui::kKeyPageNameLeft +
                      painter.width(body, lang == Language::german ? action.german : action.english) + 4 <=
                  first.x - at.panel().at.x);
            for (const KeyChord& chord : action.keys) {
                CHECK(painter.width(body, "(" + ui::key_cell_text(chord, lang) + ")") <= first.w);
            }
        }
        // Also the longest keys with Shift, chosen and used twice (#2577).
        const std::int32_t next_key = ui::key_page_cell_rect(0, 1).x - first.x;
        for (const KeyChord& chord :
             {KeyChord{KeyChord::Kind::space, 0, true}, KeyChord{KeyChord::Kind::tab, 0, true}, key_of('w')}) {
            const std::string text = ui::key_cell_text(chord, lang);
            INFO("key: " << text);
            CHECK(painter.width(body, "(" + text + " !)") <= next_key);
        }
        // The Remake's words about the minefield stay in their box of the race report (#2576).
        {
            sim::CombatRules rules;
            rules.net_chance = {20, 30, 40, 50, 80, 100};
            const std::array<std::string, 6> hulls{"Mmmmmmm", "Mmmmmmm", "Mmmmmmm", "Mmmmmmm", "Mmmmmmm", "Mmmmmmm"};
            ui::ReportArt report;
            report.fonts = (*metal)->fonts;
            ui::ReportListGroup group;
            group.entries.resize(1);
            group.entries[0].help = ui::minefield_help(rules, hulls, lang);
            group.entries[0].own_help = true;
            report.lists[0] = {group};
            for (const std::int32_t width : {640, 854, 1138}) {
                INFO("race report, width " << width);
                ui::ReportState state;
                state.places = ui::TechnologyPlaces::for_width(width, 1);
                ui::Surface page;
                page.set_size({width, 480});
                ui::draw_technology_lists(page, report, state);
                int below = 0;
                for (std::int32_t y = 413; y < 480; ++y) {
                    below += static_cast<int>(width - std::ranges::count(std::as_const(page).pixels().row(y), 0));
                }
                CHECK(below == 0);
            }
        }
        // The table of the wars, with a line for everybody there can be (#2578).
        for (const render::Size canvas : {render::Size{640, 480}, render::Size{1138, 480}, render::Size{1280, 540}}) {
            for (std::size_t wars = 0; wars <= 15; ++wars) {
                INFO("wars: " << wars << ", width " << canvas.w);
                ui::InfoArt info;
                info.fonts = (*metal)->fonts;
                info.german = lang == Language::german;
                auto own = std::make_shared<ui::OwnPages>();
                own->turns = {{.turn = 1}};
                own->game.assign(6, ui::OwnFact{"Label", "Value"});
                own->counts = own->game;
                own->wars.assign(wars, ui::OwnWar{.name = "Somebody", .won = 1});
                ui::InfoState state;
                state.own = own;
                state.places = ui::InfoPlaces::for_canvas(canvas);
                ui::Surface page;
                page.set_size(canvas);
                ui::info::draw_game_page(page, info, state);
                int below = 0;
                for (std::int32_t y = 414 + state.places.down(); y < canvas.h; ++y) {
                    below += static_cast<int>(canvas.w - std::ranges::count(std::as_const(page).pixels().row(y), 0));
                }
                CHECK(below == 0);
            }
        }
        // What the page says of a key used twice, for every letter on every action (#1298).
        std::size_t note_lines = 0;
        for (std::size_t row = 0; row < kKeyActions.size(); ++row) {
            for (std::size_t slot = 0; slot < 2; ++slot) {
                for (char c = 'a'; c <= 'z'; ++c) {
                    KeyBindings keys;
                    keys.keys[row][slot] = key_of(c);
                    ui::KeyPageScreen page(nullptr, keys, lang, {});
                    ui::InputEvent press;
                    press.key = ui::Key::down;
                    for (std::size_t n = 0; n <= row; ++n) {
                        (void)page.handle(press);
                    }
                    press.key = ui::Key::right;
                    for (std::size_t n = 0; n < slot; ++n) {
                        (void)page.handle(press);
                    }
                    REQUIRE(page.focus() == std::pair{row, slot});
                    note_lines = std::max(note_lines, painter.wrap(body, page.note(), ui::kPageTextWidth).size());
                }
            }
        }
        CHECK(note_lines <= 3);
        std::vector<ui::KeyHelp> all_keys(ui::key_help().begin(), ui::key_help().end());
        for (std::size_t page = 0; page < ui::kEditorKeyLists; ++page) {  // and those of the campaign editor (#2446)
            const auto own = ui::editor_key_help(static_cast<ui::EditorKeys>(page));
            all_keys.insert(all_keys.end(), own.begin(), own.end());
        }
        for (const ui::KeyHelp& line : all_keys) {
            INFO("key: " << line.english);
            const bool german = lang == Language::german;
            CHECK(painter.width(ui::kHelpBoxText, german ? line.keys_german : line.keys_english) + 8 <=
                  ui::kKeyHelpMeaningX);
            CHECK(ui::kKeyHelpMeaningX + painter.width(ui::kHelpBoxText, german ? line.german : line.english) <=
                  ui::kHelpBoxTextWidth);
        }
        for (const sim::RuleOptionDef& def : sim::rule_option_registry()) {
            INFO("rule: " << def.id);
            const bool german = lang == Language::german;
            CHECK(22 + painter.width(body, german ? def.name_de : def.name_en) <= ui::rules_line_rect(0).w);
            CHECK(painter.wrap(body, german ? def.help_de : def.help_en, 528).size() <= 6);
        }
        // The rules with more than two ways (#756): the name with its longest way on one line, the help.
        for (const sim::RuleChoice& choice : sim::rule_choices()) {
            const bool german = lang == Language::german;
            INFO("rule with several ways: " << choice.name_en);
            for (const sim::RuleChoice::Way& way : choice.ways) {
                CHECK(22 + painter.width(body, german ? choice.name_de : choice.name_en) + 8 +
                          painter.width(body, german ? way.name_de : way.name_en) <=
                      ui::rules_line_rect(0).w);
            }
            CHECK(painter.wrap(body, german ? choice.help_de : choice.help_en, 528).size() <= 6);
        }
        // The number of empires (#647): the sentence as one line of the rules and the galaxy window, the words beside
        // the arrows, the help, and the limits of a random number on the plate of the options window (#705).
        for (const auto& [wanted, most] : {std::pair{13, 8}, {13, 11}, {8, 8}, {11, 11}}) {
            const sim::EmpireRoom room{.wanted = static_cast<std::uint8_t>(wanted),
                                       .most = static_cast<std::uint8_t>(most)};
            const std::string note = ui::empire_note(room, lang);
            INFO(note);
            CHECK(painter.width(body, note) <= 528);
            const std::string name =
                std::string{ui::kEmpireTitle.in(lang)} + " (" + ui::empire_room_words(room, lang) + ")";
            CHECK(painter.width(body, name) <= ui::galaxy_arrow_rect(0).x - 58 - 8);
        }
        // The settings of the galaxy (#1693 to #1698): name and longest value on one line of both windows, the help
        // with its reason, the sentences.
        for (const sim::GalaxySetting& s : sim::galaxy_settings()) {
            const bool german = lang == Language::german;
            const std::string_view name = german ? s.name_de : s.name_en;
            CHECK(58 + painter.width(body, name) + 8 <= ui::galaxy_row_arrow_rect(0, 0).x);
            for (std::size_t k = 0; k < s.count; ++k) {
                const std::string_view value = german ? s.steps.at(k).name_de : s.steps.at(k).name_en;
                INFO(name << ": " << value);
                CHECK(painter.width(body, value) + 4 <= ui::galaxy_value_rect(0).w);
                const std::string marked = std::string{ui::kYourChoice.in(lang)} + ": " + std::string{value};
                CHECK(22 + painter.width(body, name) + 8 + painter.width(body, marked) <= ui::rules_line_rect(0).w);
            }
            CHECK(painter
                      .wrap(body,
                            std::string{ui::kGalaxyIdle.in(lang)} + ' ' + std::string{german ? s.help_de : s.help_en},
                            528)
                      .size() <= 5);
            CHECK(painter.width(body, german ? s.line_de : s.line_en) <= ui::kRulesTextWidth);
        }
        CHECK(painter.width(body, ui::kGalaxyIdle.in(lang)) <= ui::kRulesTextWidth);
        {
            const auto options = ui::load_new_game_options_art(assets);
            REQUIRE(options);
            sim::NewGameSettings random;
            random.players = 13;
            random.random_players = true;
            CHECK(painter.width(body, (*options)->texts.value_text(random, sim::OptionKind::players)) <= 95);
            // Between the two buttons the window shows the original's bare metal, also when the number went down (S95).
            const auto shown = [&](std::uint8_t size, std::uint8_t wanted) {
                ui::NewGameOptionsScreen screen(*options, nullptr);
                const auto room = std::make_shared<sim::EmpireRoom>();
                screen.offer_more_empires(room, sim::GalaxyOptions{}, lang);
                room->wanted = wanted;
                ui::InputEvent click;
                click.type = ui::InputEvent::Type::mouse_down;
                click.button = ui::MouseButton::left;
                click.pos = {325, 155};
                for (int k = 0; k < size; ++k) {
                    screen.handle(click);
                }
                CHECK(room->lowered() == (wanted == 13));
                ui::Surface picture;
                screen.draw(picture);
                std::vector<std::uint8_t> metal_there;
                for (std::int32_t y = 383; y < 415; ++y) {
                    for (std::int32_t x = 216; x < 427; ++x) {
                        metal_there.push_back(picture.pixels().at({x, y}));
                    }
                }
                return metal_there;
            };
            CHECK(shown(3, 13) == shown(3, 5));  // three clicks: the smallest galaxy
        }
        CHECK(painter.wrap(body, ui::kEmpireHelp.in(lang), 528).size() <= 5);
        // The shape of the galaxy with its longest sentence (#1083); the sixth line belongs to the empires.
        {
            ui::GalaxySettingsScreen shapes(nullptr, {"opt.galaxy.shape_32_9"}, nullptr, lang);
            shapes.follow_dimensions([](std::uint8_t, const sim::GalaxyOptions&) {
                sim::GalaxyDimensions d;
                d.stars = 254;
                d.stars_wanted = 652;
                return d;
            });
            shapes.offer_empires(sim::EmpireRoom{}, 3, [](const sim::EmpireRoom&) {});
            const sim::GalaxySetting& shape = *sim::galaxy_setting_of("opt.galaxy.shape_32_9");
            const std::string help{lang == Language::german ? shape.help_de : shape.help_en};
            const sim::GalaxySetting& number = *sim::galaxy_setting_of("opt.galaxy.double_stars");
            const std::string stars{lang == Language::german ? number.help_de : number.help_en};
            // With a mod that has set it, the longest title there is room for stands in front (#2942).
            const std::string by = ui::set_by_mod({.name = "Ruhige Grenzen und viele Sterne am Rand!"}, lang) + ' ';
            CHECK(by.find("Rand!") != std::string::npos);  // 40 letters: it is not shortened
            for (const std::string& words :
                 {help + ' ' + shapes.shape_note(), stars, by + help + ' ' + shapes.shape_note(), by + stars}) {
                const std::string whole = words + ' ' + shapes.full_note() + ' ' + shapes.council_note();
                INFO(whole);
                CHECK(painter.wrap(body, whole, 528).size() <= 5);
            }
        }
        // The titles of the help boxes (#514): at most two lines, each inside the box.
        const bool german = lang == Language::german;
        std::vector<std::string> titles;
        for (const sim::RuleOptionDef& def : sim::rule_option_registry()) {
            titles.emplace_back(german ? def.name_de : def.name_en);
        }
        for (const sim::RuleChoice& choice : sim::rule_choices()) {
            titles.emplace_back(german ? choice.name_de : choice.name_en);
        }
        for (const sim::GalaxySetting& s : sim::galaxy_settings()) {
            titles.emplace_back(german ? s.name_de : s.name_en);
        }
        for (const ui::SettingRow& row : ui::settings_rows()) {
            titles.emplace_back(row.label.in(lang));
        }
        titles.emplace_back(ui::kEmpireTitle.in(lang));
        ui::TextLook head = ui::kHelpBoxText;
        head.font = 4;
        for (const std::string& title : titles) {
            INFO("help box title: " << title);
            const auto lines = ui::help_title_lines(painter, title);
            CHECK(lines.size() <= 2);
            for (const std::string& line : lines) {
                CHECK(painter.line_width(head, line) <= ui::kHelpBoxTextWidth);
            }
        }
    }
}
