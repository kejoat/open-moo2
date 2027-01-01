// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The encyclopedia (#305): the book's lists and search, the window's links, history and keys, the key and the switch.
// No game data: without pictures the window works the same and draws nothing.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <optional>
#include <set>

#include "book_words.hpp"
#include "field_stack.hpp"
#include "key_walk.hpp"
#include "lost_press.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/comfort_keys.hpp"
#include "openmoo2/ui/encyclopedia_screen.hpp"
#include "openmoo2/ui/key_map.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/stop_picture.hpp"
#include "openmoo2/ui/tech_tree_screen.hpp"
#include "openmoo2/ui/turning_picture.hpp"
#include "width_change.hpp"

using namespace openmoo2;
using Kind = ui::Transition::Kind;
using Area = ui::BookArea;

namespace {

// Input events for the screen under test.
ui::InputEvent key(ui::Key k, char c = 0, bool shift = false) {
    ui::InputEvent e;
    e.key = k;
    e.character = c;
    e.shift = shift;
    return e;
}

// A small made-up encyclopedia.
std::shared_ptr<const ui::Book> book() {
    auto b = std::make_shared<ui::Book>();
    b->pages = {{.area = Area::technologies, .name = "Beta Drive", .key = "Beta Drive", .record = 7},
                {.area = Area::technologies, .name = "Alpha Beam", .key = "Alpha Beam", .record = 9},
                {.area = Area::buildings, .name = "Alpha Hall", .key = "Alpha Hall", .record = 7},
                {.area = Area::planets, .name = "Zeta", .key = "Zeta", .record = 339},
                {.area = Area::planets, .name = "Gramm", .key = "Gramm", .record = 340}};
    test::add_link(b->pages[0], "Alpha Hall", 2);
    return b;
}

}  // namespace

TEST_CASE("encyclopedia: areas are sorted by name where the data has no order of its own", "[ui][book]") {
    const auto b = book();
    CHECK(b->in_area(Area::technologies) == std::vector<std::size_t>{1, 0});
    CHECK(b->in_area(Area::planets) == std::vector<std::size_t>{3, 4});
    CHECK(b->in_area(Area::rules).empty());
    CHECK(b->matches("alpha") == std::vector<std::size_t>{1, 2});
    CHECK(b->matches("am") == std::vector<std::size_t>{1, 4});
    ui::Book spelled = *b;
    spelled.pages[3].also = "Alphazeta";  // another spelling is found like the name (#1051)
    CHECK(spelled.matches("alpha") == std::vector<std::size_t>{1, 2, 3});
    CHECK(spelled.matches("zeta") == std::vector<std::size_t>{3});
    CHECK(b->page_of_record(7) == 0);
    CHECK(b->page_of_record(339) == 3);
    CHECK_FALSE(b->page_of_record(0));
    CHECK_FALSE(b->page_of_record(100));
}

TEST_CASE("encyclopedia: a divided word has one hyphen, at the end of its line (#877)", "[ui][book]") {
    auto fonts = std::make_shared<render::FontSet>();
    for (render::FontFace& face : fonts->faces) {  // every letter 6 pixels wide
        face.height = 7;
        face.advance.fill(6);
    }
    auto art = std::make_shared<ui::MetalArt>();
    art->fonts = std::move(fonts);
    std::string marked;  // as the data has it: code 8 where the word may be divided
    std::string whole;
    for (int n = 0; n < 60; ++n) {
        marked += "AB\bCDEFG\bHI\bJKLMN\bOP ";
        whole += "ABCDEFGHIJKLMNOP ";
    }
    auto b = std::make_shared<ui::Book>();
    b->pages = {{.area = Area::rules, .name = "A", .key = "A", .text = marked}};
    b->pages[0].name.assign(21, 'A');  // it makes the list so wide that a line of the page does not end with a word
    ui::EncyclopediaScreen s(art, b, Language::german, 0);
    for (const std::int32_t width : {640, 960, 1280}) {
        s.set_canvas_width(width);
        ui::Surface surface;
        surface.set_width(width);
        s.draw(surface);
        INFO("canvas " << width);
        std::string read;  // the lines put together again
        std::size_t divided = 0;
        for (const std::string& line : s.text_lines()) {
            REQUIRE_FALSE(line.empty());
            if (line.back() == '-') {
                read += line.substr(0, line.size() - 1);
                ++divided;
            } else {
                read += line + (line.back() == ' ' ? "" : " ");
            }
        }
        CHECK(divided > 0);
        CHECK(read == whole);
    }
}

TEST_CASE("encyclopedia: a value is divided only with a hyphen and uses the free room first (#889)", "[ui][book]") {
    using Lines = std::vector<std::string>;
    const auto letters = [](std::string_view text) { return static_cast<std::int32_t>(text.size()); };
    CHECK(ui::value_lines("ABC DEF", 7, 9, letters) == Lines{"ABC DEF"});
    CHECK(ui::value_lines("ABC DEF", 6, 9, letters) == Lines{"ABC", "DEF"});
    CHECK(ui::value_lines("", 6, 9, letters) == Lines{""});
    CHECK(ui::value_lines("AB\bCD\bEF", 6, 9, letters) == Lines{"ABCDEF"});
    CHECK(ui::value_lines("AB\bCD\bEF", 5, 9, letters) == Lines{"ABCD-", "EF"});    // at the last mark that fits
    CHECK(ui::value_lines("X AB\bCDEF", 5, 9, letters) == Lines{"X AB-", "CDEF"});  // behind another word
    CHECK(ui::value_lines("ABC-DEF", 5, 9, letters) == Lines{"ABC-", "DEF"});       // its own hyphen is enough
    CHECK(ui::value_lines("ABCDEFGH", 5, 9, letters) == Lines{"", "ABCDEFGH"});     // whole below the label
    CHECK(ui::value_lines("BCDFGHJKLMNP", 5, 9, letters) == Lines{"", "BCDFGHJK-", "LMNP"});  // no line can hold it
    CHECK(ui::value_lines("BCDFGH", 5, 5, letters) == Lines{"BCDF-", "GH"});
    CHECK(ui::value_lines("ABC", 0, 0, letters) == Lines{"A-", "B-", "C"});  // no room at all still ends
    // A number and its sign are not torn from their word (#2810), unless no line could hold them.
    CHECK(ui::value_lines("AB 0, CDEF 25 %", 12, 12, letters) == Lines{"AB 0,", "CDEF 25 %"});
    CHECK(ui::value_lines("ABCDE 5", 6, 9, letters) == Lines{"", "ABCDE 5"});
    CHECK(ui::value_lines("ABCDEFGH 25 %", 8, 9, letters) == Lines{"ABCDEFGH", "25 %"});
    CHECK(ui::value_lines("50 AB, 7 CD", 20, 20, letters) == Lines{"50 AB, 7 CD"});
}

// A long word without a mark of the data: at the joint of a compound, else at a syllable, never two letters alone.
TEST_CASE("encyclopedia: a long German word is divided where a reader would do it (#2601)", "[ui][book]") {
    using Lines = std::vector<std::string>;
    const auto divided = [](std::string_view word, std::int32_t room) {
        return ui::value_lines(render::utf8_to_font_text(word), room, room,
                               [](std::string_view text) { return static_cast<std::int32_t>(text.size()); });
    };
    CHECK(divided("Arbeitsgemeinschaft", 16) == Lines{"Arbeits-", "gemeinschaft"});
    CHECK(divided("Versicherungstarife", 18) == Lines{"Versicherungs-", "tarife"});
    CHECK(divided("Verwaltungsschreiben", 19) == Lines{"Verwaltungs-", "schreiben"});
    CHECK(divided("Verteidigungsanlage", 15) == Lines{"Verteidigungs-", "anlage"});  // before a vowel, too
    CHECK(divided("Verteidigungsanlage", 14) == Lines{"Verteidigungs-", "anlage"});
    CHECK(divided("Verteidigungsanlage", 13) == Lines{"Verteidi-", "gungsanlage"});  // never "-sanlage"
    CHECK(divided("Leitsatzsammlung", 9) == Lines{"Leitsatz-", "sammlung"});
    CHECK(divided("Dienstagabend", 12) == Lines{"Dienstaga-", "bend"});  // no linking s; the rules know no words
    CHECK(divided("Internationale", 13) == Lines{"Internatio-", "nale"});
    CHECK(divided("Zimmertemperatur", 15) == Lines{"Zimmertempera-", "tur"});
    CHECK(divided("Kaffeekannen", 11) == Lines{"Kaffeekan-", "nen"});
    CHECK(divided("Taschentuecher", 13) == Lines{"Taschentue-", "cher"});
    CHECK(divided("Einschließung", 8) == Lines{"Ein-", "schlie-", render::utf8_to_font_text("ßung")});
    CHECK(divided("Kompressor", 9) == Lines{"Kompres-", "sor"});
    CHECK(divided("Kompressor", 10) == Lines{"Kompressor"});
}

TEST_CASE("encyclopedia: links, back and search", "[ui][book]") {
    ui::EncyclopediaScreen s(nullptr, book(), Language::english);
    CHECK(s.page() == 1);  // the first of the list
    s.open(0);
    s.open(book()->pages[0].links[0].page);
    CHECK(s.page() == 2);
    CHECK(s.area() == Area::buildings);
    CHECK(s.handle(key(ui::Key::left)).kind == Kind::stay);
    CHECK(s.page() == 0);
    CHECK(s.area() == Area::technologies);
    CHECK(s.handle(key(ui::Key::backspace)).kind == Kind::stay);
    CHECK(s.page() == 1);
    CHECK(s.handle(key(ui::Key::left)).kind == Kind::pop);  // nothing left to go back to

    s.handle(key(ui::Key::character, 'z'));
    CHECK(s.query() == "z");
    CHECK(s.shown() == std::vector<std::size_t>{3});
    CHECK(s.page() == 3);
    s.handle(key(ui::Key::backspace));
    CHECK(s.query().empty());
    CHECK(s.handle(key(ui::Key::escape)).kind == Kind::pop);
}

// Each letter may open another page; Back leads to the one before the search (#2918).
TEST_CASE("encyclopedia: Back after a search leads to the page before it (#2918)", "[ui][book]") {
    auto many = std::make_shared<ui::Book>();
    for (const std::string name : {"abd", "abc", "axx", "zzz"}) {
        many->pages.push_back({.area = Area::technologies, .name = name, .key = name, .text = "text"});
    }
    ui::EncyclopediaScreen s(nullptr, many, Language::english);
    const auto open = [&] { return many->pages[*s.page()].name; };
    const auto type = [&s](std::string_view letters) {
        for (const char c : letters) {
            s.handle(key(ui::Key::character, c));
        }
    };
    const auto back = [&s] {  // the right button goes back, whatever is typed
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::mouse_down;
        e.button = ui::MouseButton::right;
        return s.handle(e).kind;
    };
    s.open(3);
    REQUIRE(open() == "zzz");
    type("a");
    CHECK(open() == "abc");
    type("x");
    CHECK(open() == "axx");
    s.handle(key(ui::Key::backspace));
    type("bd");
    CHECK(open() == "abd");
    CHECK(back() == Kind::stay);
    CHECK(open() == "zzz");
    // A page that was opened on purpose stays in the history, also the one the search had found.
    for (int k = 0; k < 3; ++k) {
        s.handle(key(ui::Key::backspace));
    }
    REQUIRE(s.query().empty());
    type("a");
    CHECK(open() == "abc");
    s.handle(key(ui::Key::down));
    CHECK(open() == "abd");
    CHECK(back() == Kind::stay);
    CHECK(open() == "abc");
    CHECK(back() == Kind::stay);
    CHECK(open() == "zzz");
    // So does the one that Enter has chosen while it was open already.
    while (!s.query().empty()) {
        s.handle(key(ui::Key::backspace));
    }
    REQUIRE(open() == "zzz");
    type("a");
    REQUIRE(open() == "abc");
    s.handle(key(ui::Key::enter));
    type("x");
    CHECK(open() == "axx");
    CHECK(back() == Kind::stay);
    CHECK(open() == "abc");
    CHECK(back() == Kind::stay);
    CHECK(open() == "zzz");
}

// A chosen link: the four arrows go round the links of the page, and nothing leaves it (#2916).
TEST_CASE("encyclopedia: Left and Right go from link to link as Up and Down do (#2916)", "[ui][book]") {
    using Key = ui::Key;
    using Part = ui::EncyclopediaScreen::BookPart;
    auto linked = std::make_shared<ui::Book>(*book());
    linked->pages[0].text = "one two three";
    linked->pages[0].links = {
        {.page = 1, .at = 0, .size = 3}, {.page = 2, .at = 4, .size = 3}, {.page = 3, .at = 8, .size = 5}};
    const auto at_links = [&linked] {
        auto s = std::make_unique<ui::EncyclopediaScreen>(nullptr, linked, Language::english);
        s->open(0);
        for (int n = 0; n < 6 && s->part() != Part::links; ++n) {
            s->handle(key(Key::tab));
        }
        REQUIRE(s->part() == Part::links);
        return s;
    };
    for (const auto& [forward, backward] : {std::pair{Key::right, Key::left}, {Key::down, Key::up}}) {
        const auto s = at_links();
        for (const Key k : {forward, forward, backward}) {
            CHECK(s->handle(key(k)).kind == Kind::stay);
        }
        CHECK(s->page() == 0);
        CHECK(s->part() == Part::links);
        s->handle(key(Key::enter));
        CHECK(s->page() == 2);
        const auto round = at_links();  // from the first one back to the last one
        CHECK(round->handle(key(backward)).kind == Kind::stay);
        round->handle(key(Key::enter));
        CHECK(round->page() == 3);
    }
}

TEST_CASE("encyclopedia: a held Backspace or Left only empties the search, a press of its own goes back (#2555)",
          "[ui][book]") {
    for (const ui::Key k : {ui::Key::backspace, ui::Key::left}) {
        CAPTURE(static_cast<int>(k));
        ui::EncyclopediaScreen s(nullptr, book(), Language::english);
        s.open(0);
        s.open(2);
        s.handle(key(ui::Key::character, 'z'));
        s.handle(key(ui::Key::backspace));
        REQUIRE(s.query().empty());
        const auto page = s.page();
        ui::InputEvent held = key(k);
        held.repeat = true;
        for (int n = 0; n < 40; ++n) {
            REQUIRE(s.handle(held).kind == Kind::stay);
        }
        CHECK(s.page() == page);
        CHECK(s.handle(key(k)).kind == Kind::stay);
        CHECK(s.page() == 2);
    }
}

TEST_CASE("encyclopedia: without the search word the list is that of the open page (#1387)", "[ui][book]") {
    ui::EncyclopediaScreen s(nullptr, book(), Language::english);
    REQUIRE(s.area() == Area::technologies);
    s.handle(key(ui::Key::character, 'z'));
    REQUIRE(s.page() == 3);  // of another area
    s.handle(key(ui::Key::backspace));
    CHECK(s.page() == 3);
    CHECK(s.area() == Area::planets);
    CHECK(s.shown() == std::vector<std::size_t>{3, 4});
    s.handle(key(ui::Key::down));
    CHECK(s.page() == 4);  // the one below it
    // The open page stays marked where it is not the first of its list.
    s.handle(key(ui::Key::character, 'g'));
    s.handle(key(ui::Key::backspace));
    CHECK(s.page() == 4);
    s.handle(key(ui::Key::up));
    CHECK(s.page() == 3);
}

TEST_CASE("encyclopedia: opens at the page of a record, Tab goes through the parts of the window (#1970)",
          "[ui][book][mark]") {
    using Part = ui::EncyclopediaScreen::BookPart;
    ui::EncyclopediaScreen s(nullptr, book(), Language::german, 4);
    CHECK(s.page() == 4);
    CHECK(s.area() == Area::planets);
    CHECK(s.part() == Part::list);
    s.handle(key(ui::Key::tab));  // the page has no link
    CHECK(s.part() == Part::chapters);
    s.handle(key(ui::Key::down));
    CHECK(s.area() == Area::planets);  // Enter presses
    s.handle(key(ui::Key::enter));
    CHECK(s.area() == Area::races);
    CHECK(s.shown().empty());
    CHECK(s.part() == Part::chapters);
    s.handle(key(ui::Key::up));
    s.handle(key(ui::Key::enter));
    CHECK(s.area() == Area::planets);
    s.handle(key(ui::Key::tab, 0, true));
    CHECK(s.part() == Part::list);
    s.handle(key(ui::Key::tab, 0, true));
    CHECK(s.part() == Part::buttons);
    s.handle(key(ui::Key::character, 'g'));  // letters search from everywhere
    CHECK(s.part() == Part::list);
    CHECK(s.query() == "g");
}

TEST_CASE("encyclopedia with keys: links and buttons (#1970)", "[ui][book][mark]") {
    using Part = ui::EncyclopediaScreen::BookPart;
    using ui::Key;
    int trees = 0;
    auto made = std::make_unique<ui::EncyclopediaScreen>(nullptr, book(), Language::english, 0,
                                                         [&trees](const std::shared_ptr<bool>&) {
                                                             ++trees;
                                                             return ui::Transition::stay();
                                                         });
    const auto& s = *made;
    test::KeyWalk walk(std::move(made));
    walk.press({Key::tab});
    CHECK(s.part() == Part::links);
    CHECK(s.mark_fields().light == ui::MarkLight::green);
    walk.press({Key::enter});
    CHECK(s.page() == 2);
    CHECK(s.part() == Part::list);  // the links of the page before are gone
    walk.press_quickly(Key::enter);
    CHECK(s.page() == 2);
    walk.press({Key::tab, Key::tab});  // chapters, then Back
    CHECK(s.part() == Part::buttons);
    CHECK(s.mark_fields().light == ui::MarkLight::metal);  // a grey plate (#2546)
    walk.press({Key::enter});
    CHECK(s.page() == 0);
    CHECK(s.part() == Part::list);  // there is nothing more to go back to
    walk.press({Key::tab, Key::tab, Key::tab, Key::enter});
    CHECK(trees == 1);
    // Backspace goes back, too: the light leaves the dead button, and Enter does not close the window (#1970).
    walk.press({Key::tab, Key::tab, Key::enter, Key::tab, Key::tab});
    CHECK(s.part() == Part::buttons);
    walk.press({Key::backspace, Key::enter});
    CHECK(s.part() == Part::list);
    CHECK_FALSE(walk.stack.finished());
    // What the mouse has put out is not pressed.
    walk.point({5, 5});
    walk.press({Key::enter});
    CHECK(trees == 1);
    CHECK_FALSE(walk.stack.finished());
    walk.press({Key::tab, Key::tab, Key::tab, Key::left, Key::enter});
    CHECK(walk.stack.finished());
}

TEST_CASE("encyclopedia: the parts stand inside the canvas, wider with it", "[ui][book]") {
    for (const std::int32_t width : {640, 854, 1120}) {
        const ui::EncyclopediaLayout l = ui::encyclopedia_layout({width, 480});
        CHECK(l.panel.rect().x >= 0);
        CHECK(l.panel.rect().x + l.panel.rect().w <= width);
        CHECK(l.list.x + l.list.w < l.page.x);
        CHECK(l.page.x + l.page.w <= l.page_bar.x);
        CHECK(l.page_bar.x + l.page_bar.w < (l.side.w > 0 ? l.side.x : width));
        CHECK(l.side.x + l.side.w < width);
        CHECK(l.page.y + l.page.h <= l.back.y);
        CHECK(l.back.x + l.back.w < l.tree.x);
        CHECK(l.page.w >= 250);
    }
}

// The owner's window has 1280x540 (21:9), a 16:9 one 960x540, the original's 640x480.
TEST_CASE("encyclopedia: the columns use the width, the scroll bar of the list stands at its right (#2411, #2468)",
          "[ui][book][wide]") {
    const auto right = [](const render::Rect& r) { return r.x + r.w; };
    const auto bottom = [](const render::Rect& r) { return r.y + r.h; };
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{854, 480}, render::Size{960, 540},
                                      render::Size{1138, 480}, render::Size{1280, 540}, render::Size{1280, 720}}) {
        const ui::EncyclopediaLayout l = ui::encyclopedia_layout(canvas);
        CAPTURE(canvas.w, canvas.h);
        const render::Rect field = l.panel.list();
        // The search begins at the edge and is as wide as the column, the bar stands beside the page (#2468).
        CHECK(l.search.x - field.x < 10);
        CHECK(l.list.x > l.search.x);
        CHECK(right(l.list) < l.entry_bar.x);
        CHECK(l.page.x - right(l.entry_bar) < 20);
        CHECK(right(l.search) >= right(l.list));
        // The search is a box of its own, with a line between it and the list (#2807).
        CHECK(l.search.h >= 17);
        CHECK(bottom(l.search) < l.list_rule);
        CHECK(l.list_rule + 3 < l.list.y);
        CHECK(l.known.w == 0);
        // The button beside it takes a part of the same row, and nothing else moves (#2808).
        ui::BookMeasures with_button;
        with_button.known = 50;
        const ui::EncyclopediaLayout known = ui::encyclopedia_layout(canvas, with_button);
        CHECK(known.known.w > 50);
        CHECK(known.known.y == known.search.y);
        CHECK(known.known.h == known.search.h);
        CHECK(right(known.known) == right(l.search));
        CHECK(right(known.search) < known.known.x);
        CHECK(known.search.w >= 60);
        CHECK(known.list == l.list);
        // Nothing is left empty: list and page end at the bottom, the last column at the bar of the page.
        CHECK(bottom(field) - bottom(l.list) < 4 + ui::kBookRow);
        CHECK(bottom(field) - bottom(l.page) < 6 + ui::kBookLine);
        CHECK(l.page_bar.x - right(l.page) == 8);
        CHECK((l.side.w > 0 ? right(l.side) : right(l.page_bar) + 4) == right(field));
        // The areas stand in one row above everything, beside each other.
        for (std::size_t a = 0; a < ui::kBookAreaCount; ++a) {
            CHECK(l.areas[a].y == l.areas[0].y);
            CHECK(bottom(l.areas[a]) < l.search.y);
            CHECK(right(l.areas[a]) <= right(field));
            CHECK((a == 0 || l.areas[a].x == right(l.areas[a - 1])));
        }
        // A third column where there is room for it, and lines that are not too long.
        CHECK((l.side.w > 0) == (canvas.w > 640));
        if (l.side.w > 0) {
            CHECK(l.side.x > right(l.page_bar));
            CHECK(l.side.w >= 200);
            // The room goes from wall to wall of the column, with the same distance on all sides (#2810).
            CHECK(right(field) - right(l.room) == 8);
            CHECK(l.room.x - (l.side.x - 13 + 3) == 8);
            CHECK(l.room.y - (l.rule_y + 3) == 8);
            CHECK(bottom(field) - bottom(l.room) >= 8);
            CHECK((l.room.h == l.room.w * 5 / 4 || bottom(field) - bottom(l.room) == 8));
        } else {  // on the page, below its name
            CHECK(right(l.room) == right(l.page));
            CHECK(l.room.y == l.page.y + 2 * ui::kBookLine);
            CHECK(l.page.w - l.room.w >= 150);
        }
        if (l.side.w > 0) {
            CHECK(l.page.w <= 560);
        }
    }
    // The list is as wide as the longest name, but never the greater part of the window.
    ui::BookMeasures words;
    words.name = 140;
    CHECK(ui::encyclopedia_layout({1280, 540}, words).list.w == 142);
    words.name = 5000;
    CHECK(ui::encyclopedia_layout({1280, 540}, words).entry_bar.x < 400);
    CHECK(ui::encyclopedia_layout({640, 480}, words).page.w >= 300);
    CHECK(ui::encyclopedia_layout({854, 480}, words).side.w >= 200);  // one long name takes no column away
    // Words of a language that need more room go on in a second row, and everything below moves down.
    words.areas.fill(120);
    const ui::EncyclopediaLayout two = ui::encyclopedia_layout({640, 480}, words);
    CHECK(two.areas.back().y > two.areas.front().y);
    CHECK(right(two.areas[3]) <= right(two.panel.list()));
    CHECK(two.search.y > bottom(two.areas.back()));
    CHECK(bottom(two.list) <= bottom(two.panel.list()));
}

namespace {

// Letters of 6 pixels and nothing else.
std::shared_ptr<ui::MetalArt> plain_art() {
    auto fonts = std::make_shared<render::FontSet>();
    for (render::FontFace& face : fonts->faces) {
        face.height = 7;
        face.advance.fill(6);
    }
    auto art = std::make_shared<ui::MetalArt>();
    art->fonts = std::move(fonts);
    return art;
}

// A page with a picture of 100x100 in one colour and so many links in its text, and a long name in another area.
constexpr std::uint8_t kPictureColour = 77;
std::shared_ptr<const ui::Book> pictured(std::size_t links) {
    auto sprite = std::make_shared<render::Sprite>();
    sprite->size = {100, 100};
    sprite->coding = render::Sprite::Coding::raw;
    sprite->bytes.assign(std::size_t{100} * 100, kPictureColour);
    auto b = std::make_shared<ui::Book>();
    b->pages.resize(2);
    b->pages[0].name = "Alpha";
    b->pages[0].text = "Text";
    b->pages[0].picture = sprite;
    b->pages[1].area = Area::races;
    b->pages[1].name = std::string(25, 'A');
    for (std::size_t n = 0; n < links; ++n) {
        test::add_link(b->pages[0], "Link", 1);
    }
    return b;
}

// How many pixels of the window show the picture.
std::ptrdiff_t shown_pixels(ui::EncyclopediaScreen& s, render::Size canvas) {
    s.set_canvas(canvas);
    ui::Surface surface;
    surface.set_size(canvas);
    s.draw(surface);
    return std::ranges::count(surface.pixels().pixels(), kPictureColour);
}

}  // namespace

TEST_CASE("encyclopedia: the picture is larger where there is room, the links are words of the text (#2411, #2816)",
          "[ui][book][wide]") {
    ui::EncyclopediaScreen few(plain_art(), pictured(2), Language::english, 0);
    CHECK(few.layout().list.w >= 25 * 6);  // made for the longest name of all areas, whichever is open
    const auto small = shown_pixels(few, {640, 480});
    CHECK(small == std::ptrdiff_t{few.picture_rect().w} * few.picture_rect().h);
    CHECK(few.link_words() == std::vector<std::string>{"Link", "Link"});
    for (const render::Size canvas : {render::Size{1280, 540}, {640, 480}}) {
        CAPTURE(canvas.w);
        CHECK(shown_pixels(few, canvas) >= small);
        REQUIRE(few.link_rect(0));
        REQUIRE(few.link_rect(1));  // "Text Link Link", every letter 6 pixels wide
        CHECK(few.link_rect(0)->x == few.layout().page.x + 5 * 6);
        CHECK(few.link_rect(1)->x == few.layout().page.x + 10 * 6);
        CHECK(few.link_rect(1)->y == few.link_rect(0)->y);
        CHECK(few.link_rect(1)->w == 4 * 6);
    }
    CHECK(shown_pixels(few, {1280, 540}) > 3 * small);
    const std::int32_t list = few.layout().list.w;
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = {few.link_rect(0)->x - 10, few.link_rect(1)->y + 3};  // the word before them is no link
    CHECK(few.click_sound(click.pos) == ui::ClickSound::none);
    few.handle(click);
    CHECK(few.page() == 0);
    click.pos.x = few.link_rect(1)->x + 10;
    CHECK(few.click_sound(click.pos) == ui::ClickSound::field);
    few.handle(click);
    CHECK(few.page() == 1);
    CHECK(few.area() == Area::races);
    CHECK(few.layout().list.w == list);
}

// A name of several words goes on in the next line, a long word is divided: both lines lead to the page.
TEST_CASE("encyclopedia: a link that goes on in the next line is one link, by mouse and keys (#2816)",
          "[ui][book][mark]") {
    using Part = ui::EncyclopediaScreen::BookPart;
    auto made = std::make_shared<ui::Book>();
    made->pages.resize(3);
    made->pages[0].name = "Alpha";
    made->pages[1].name = "Beta";
    made->pages[2].name = "Third";
    const ui::EncyclopediaScreen probe(plain_art(), made, Language::english, 0);
    const auto letters = static_cast<std::size_t>(probe.layout().page.w / 6);
    made->pages[0].text = std::string(letters - 6, 'x');
    test::add_link(made->pages[0], "Two\x1b\x32 Words", 1);  // with a code for a colour in it, as the data may have
    test::add_link(made->pages[0], "ABCD\bEFGH", 2);
    ui::EncyclopediaScreen s(plain_art(), made, Language::english, 0);
    ui::Surface surface;
    s.draw(surface);
    CHECK(s.link_words() == std::vector<std::string>{"Two Words", "ABCDEFGH"});
    REQUIRE(s.link_rect(0));
    const render::Rect first = *s.link_rect(0);
    CHECK(first.x == s.layout().page.x + static_cast<std::int32_t>(letters - 5) * 6);
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = {s.layout().page.x + 5, first.y + ui::kBookLine + 4};  // its second line
    s.handle(click);
    CHECK(s.page() == 1);
    s.handle(key(ui::Key::left));
    REQUIRE(s.page() == 0);
    s.draw(surface);
    s.handle(key(ui::Key::tab));
    REQUIRE(s.part() == Part::links);
    CHECK(s.mark_fields().chosen == s.link_rect(0));
    s.handle(key(ui::Key::down));
    CHECK(s.mark_fields().chosen == s.link_rect(1));
    s.handle(key(ui::Key::enter));
    CHECK(s.page() == 2);
}

namespace {

// The place that shows the light of the pointer: around every pixel in the colour of the band; no width = none.
constexpr std::uint8_t kBandColour = 5;
render::Rect glowing_place(ui::Screen& s, render::Size canvas) {
    s.set_canvas(canvas);
    ui::Surface surface;
    surface.set_size(canvas);
    s.draw(surface);
    render::Rect out{canvas.w, canvas.h, 0, 0};
    render::Point last{-1, -1};
    for (std::int32_t y = 0; y < canvas.h; ++y) {
        for (std::int32_t x = 0; x < canvas.w; ++x) {
            if (surface.pixels().at({x, y}) == kBandColour) {
                out.x = std::min(out.x, x);
                out.y = std::min(out.y, y);
                last = {std::max(last.x, x), std::max(last.y, y)};
            }
        }
    }
    return last.x < 0 ? render::Rect{} : render::Rect{out.x, out.y, last.x - out.x + 1, last.y - out.y + 1};
}

// A tree whose eight branches have so many lines each.
std::vector<ui::TreeBranch> eight_lines(std::size_t lines) {
    std::vector<ui::TreeBranch> out(8);
    for (ui::TreeBranch& b : out) {
        b.lines.resize(lines);
    }
    return out;
}

// The pointer goes to a place of the screen.
void point_at(ui::Screen& s, render::Point at) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_move;
    e.pos = at;
    s.handle(e);
}

}  // namespace

TEST_CASE("technology tree: the line under the pointer glows, and only that one (#2417)", "[ui][book]") {
    auto art = plain_art();
    // Every grey as well: the colour search passes over the highest red a palette has.
    for (std::uint8_t grey = 0; grey < 64; ++grey) {
        art->palette[std::size_t{100} + grey] = {grey, grey, grey};
    }
    art->palette[kBandColour] = {1, 14, 1};
    art->palette[kBandColour + 1] = {34, 50, 24};
    constexpr render::Size kCanvas{1280, 540};
    ui::InputEvent press;
    press.button = ui::MouseButton::left;
    std::vector<ui::TreeBranch> branches(8);
    for (ui::TreeBranch& b : branches) {
        b.lines.push_back({.kind = ui::TreeLineKind::field, .text = "Field"});
        b.lines.push_back({.kind = ui::TreeLineKind::open, .text = "Line", .page = 1});
    }
    ui::TechTreeScreen tree(art, branches, Language::english, [](std::size_t) { return ui::Transition::stay(); });
    CHECK(glowing_place(tree, kCanvas).w == 0);
    const render::Rect body = tree.layout().body;
    const render::Point second{body.x + tree.layout().column_width + 20, body.y + ui::kTreeLine + 4};
    point_at(tree, second);
    const render::Rect lit = glowing_place(tree, kCanvas);
    CHECK(lit.contains(second));
    CHECK(lit.h <= ui::kTreeLine);
    CHECK(lit.w <= tree.layout().column_width);
    point_at(tree, {second.x, body.y + 4});  // a field has no page
    CHECK(glowing_place(tree, kCanvas).w == 0);
    press.type = ui::InputEvent::Type::mouse_down;
    press.pos = {tree.layout().close.x + 5, tree.layout().close.y + 5};
    tree.handle(press);
    point_at(tree, second);
    CHECK(glowing_place(tree, kCanvas).w == 0);
    press.type = ui::InputEvent::Type::mouse_up;
    press.pos = second;
    tree.handle(press);
    CHECK(glowing_place(tree, kCanvas).w > 0);
    tree.shown_again();
    CHECK(glowing_place(tree, kCanvas).w == 0);
}

TEST_CASE("encyclopedia: what is hidden is in no list, no search and no link, and the choice counts at once (#2418)",
          "[ui][book]") {
    using State = ui::BookState;
    CHECK_FALSE(ui::book_hidden(State::future, BookHide::nothing));
    for (const State state : {State::general, State::have}) {
        CHECK_FALSE(ui::book_hidden(state, BookHide::unknown));
        CHECK_FALSE(ui::book_hidden(state, BookHide::future));
    }
    CHECK(ui::book_hidden(State::reachable, BookHide::unknown));
    CHECK_FALSE(ui::book_hidden(State::reachable, BookHide::future));
    CHECK(ui::book_hidden(State::future, BookHide::future));

    // Four technologies "Tech 0" to "Tech 3" in the order of the states; the first one leads to all others.
    auto made = std::make_shared<ui::Book>();
    for (std::size_t i = 0; i < 4; ++i) {
        const std::string name = "Tech " + std::to_string(i);
        ui::BookPage page;
        page.name = name;
        page.key = name;
        page.state = static_cast<State>(i);
        made->pages.push_back(page);
        if (i > 0) {
            test::add_link(made->pages[0], name, i);
        }
    }
    BookHide hide = BookHide::nothing;
    ui::EncyclopediaScreen s(plain_art(), made, Language::english, 3);
    s.set_hides([&hide] { return hide; });
    const auto look = [&s] {  // any event, then a drawing
        point_at(s, {1, 1});
        ui::Surface surface;
        s.draw(surface);
    };
    using Pages = std::vector<std::size_t>;
    look();
    CHECK(s.page() == 3);
    s.open(0);
    s.open(3);
    hide = BookHide::future;
    look();
    CHECK(s.shown() == Pages{0, 1, 2});
    CHECK(s.page() == 0);  // the hidden page gives way to the first one
    CHECK(s.link_rect(1));
    CHECK_FALSE(s.link_rect(2));
    hide = BookHide::unknown;
    look();
    CHECK(s.shown() == Pages{0, 1});
    CHECK(s.link_rect(0));
    CHECK_FALSE(s.link_rect(1));
    for (const char c : {'t', 'e', 'c', 'h'}) {
        s.handle(key(ui::Key::character, c));
    }
    CHECK(s.shown() == Pages{0, 1});
    // A link after a hidden one leads to its own page.
    made->pages[2].state = State::future;
    made->pages[3].state = State::have;
    ui::EncyclopediaScreen t(plain_art(), made, Language::english, 0);
    t.set_hides([] { return BookHide::future; });
    ui::Surface surface;
    t.draw(surface);
    REQUIRE(t.link_rect(1));
    CHECK_FALSE(t.link_rect(2));
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = {t.link_rect(1)->x + 20, t.link_rect(1)->y + 3};
    t.handle(click);
    CHECK(t.page() == 3);
    // Opened at a page that is hidden: the first of the list. Everything hidden: an empty list, no page, no fault.
    made->pages[0].state = made->pages[1].state = made->pages[3].state = State::future;
    ui::EncyclopediaScreen none(plain_art(), made, Language::english, 0);
    none.set_hides([] { return BookHide::future; });
    CHECK(none.shown().empty());
    CHECK_FALSE(none.page());
    none.draw(surface);
    none.handle(key(ui::Key::enter));
    none.handle(key(ui::Key::down));
    CHECK_FALSE(none.page());
}

TEST_CASE("encyclopedia: what the empire has is brighter than what it lacks, in the list and in the links (#2418)",
          "[ui][book]") {
    using State = ui::BookState;
    // Every letter is one pixel in the colour of the letters.
    auto fonts = std::make_shared<render::FontSet>();
    for (render::FontFace& face : fonts->faces) {
        face.height = 7;
        face.advance.fill(6);
        for (auto& glyph : face.glyphs) {
            glyph = {{.x = 2, .y = 3, .slot = 1}};
        }
    }
    auto art = std::make_shared<ui::MetalArt>();
    art->fonts = std::move(fonts);
    for (std::uint8_t grey = 0; grey < 64; ++grey) {
        art->palette[std::size_t{100} + grey] = {grey, grey, grey};
    }
    constexpr std::uint8_t kHas = 6, kLacks = 7;
    art->palette[kHas] = {34, 50, 24};
    art->palette[kLacks] = {15, 33, 12};
    auto made = std::make_shared<ui::Book>();
    const std::array states{State::general, State::general, State::have, State::reachable, State::future};
    for (std::size_t i = 0; i < states.size(); ++i) {
        ui::BookPage page;
        page.name = page.key = "T" + std::to_string(i);
        page.state = states[i];
        made->pages.push_back(page);
        if (i > 0) {
            test::add_link(made->pages[0], "T", i);
        }
    }
    ui::EncyclopediaScreen s(art, made, Language::english, 0);
    ui::Surface surface;
    s.draw(surface);
    const auto shows = [&surface](const render::Rect& place, std::uint8_t colour) {
        for (std::int32_t y = place.y; y < place.y + place.h; ++y) {
            for (std::int32_t x = place.x; x < place.x + place.w; ++x) {
                if (surface.pixels().at({x, y}) == colour) {
                    return true;
                }
            }
        }
        return false;
    };
    for (std::size_t i = 1; i < states.size(); ++i) {  // the first one is the open page
        CAPTURE(i);
        const std::uint8_t wanted = i <= 2 ? kHas : kLacks;  // general things look like what it has (#2809)
        REQUIRE(s.entry_rect(i));
        const render::Rect row = *s.entry_rect(i);
        REQUIRE(s.link_rect(i - 1));
        for (const std::uint8_t colour : {kHas, kLacks}) {
            CHECK(shows(row, colour) == (colour == wanted));
            CHECK(shows(*s.link_rect(i - 1), colour) == (colour == wanted));
        }
    }
}

TEST_CASE("turning picture: cut to what is seen in any frame, its colours at their new place (#2471)", "[ui][book]") {
    // Two frames of 640x480: a piece of three pixels in one row, and one pixel two rows below it.
    const auto frame = [](std::int32_t column, std::int32_t row, std::vector<std::uint8_t> bytes) {
        auto sprite = std::make_shared<render::Sprite>();
        sprite->size = {640, 480};
        render::SpriteRun run{};
        run.column = static_cast<decltype(run.column)>(column);
        run.row = static_cast<decltype(run.row)>(row);
        run.count = static_cast<decltype(run.count)>(bytes.size());
        sprite->runs = {run};
        sprite->bytes = std::move(bytes);
        return std::shared_ptr<const render::Sprite>{std::move(sprite)};
    };
    formats::PalettePart colours;
    colours.start = 149;
    colours.colours.assign(43, formats::Vga6{1, 2, 3});
    using Frames = std::vector<std::shared_ptr<const render::Sprite>>;
    const auto made = ui::make_turning_picture(Frames{frame(300, 100, {149, 150, 191}), frame(301, 102, {7})}, colours);
    REQUIRE(made);
    const ui::TurningPicture& p = **made;
    REQUIRE(p.frames.size() == 2);
    for (const ui::PixelImage& image : p.frames) {
        CHECK(image.size == render::Size{3, 3});
    }
    CHECK(p.frames[0].at(0, 0) == 192);
    CHECK(p.frames[0].at(2, 0) == 192 + 42);
    CHECK(p.frames[0].at(1, 2) == ui::PixelImage::kClear);
    CHECK(p.frames[1].at(1, 2) == 7);  // no colour of its own
    CHECK(p.palette.start == 192);
    CHECK(p.palette.colours.size() == 43);
    // A colour outside the picture's part is the scene's: it gets one place behind the 43 own ones. One that the scene
    // does not have either stays.
    formats::PalettePart scene;
    scene.start = 192;
    scene.colours.assign(64, formats::Vga6{9, 9, 9});
    scene.colours[252 - 192] = {7, 13, 50};
    const auto blue = ui::make_turning_picture(Frames{frame(300, 100, {149, 252, 7, 252})}, colours, scene);
    REQUIRE(blue);
    CHECK((*blue)->frames[0].at(1, 0) == 192 + 43);
    CHECK((*blue)->frames[0].at(2, 0) == 7);
    CHECK((*blue)->frames[0].at(3, 0) == 192 + 43);
    REQUIRE((*blue)->palette.colours.size() == 44);
    CHECK((*blue)->palette.colours[43] == formats::Vga6{7, 13, 50});
    CHECK((*ui::make_turning_picture(Frames{frame(300, 100, {149, 252})}, colours))->frames[0].at(1, 0) == 252);
    CHECK_FALSE(ui::make_turning_picture(Frames{}, colours));
    CHECK_FALSE(ui::make_turning_picture(Frames{frame(0, 0, {})}, colours));
    // The original's 30 frames are a whole turn (#2811): every step leads to the next one, also from the last to the
    // first. Frame n is the colour 149 + n here; the clear ones keep theirs.
    Frames whole;
    for (std::uint8_t n = 0; n < 30; ++n) {
        whole.push_back(frame(300, 100, {static_cast<std::uint8_t>(149 + n)}));
    }
    const auto turning = ui::make_turning_picture(whole, colours);
    REQUIRE(turning);
    CHECK((*turning)->turns);
    CHECK((*turning)->whole);
    CHECK((*turning)->frames.size() == 30);
    CHECK((*turning)->round() == 30);
    for (std::size_t step = 0; step < 3 * (*turning)->round(); ++step) {
        CHECK((*turning)->frame_at(step) == step % 30);
    }
    for (std::size_t f = ui::kDisturbedFrames; f < 30; ++f) {
        CHECK((*turning)->frames.at(f).at(0, 0) == 192 + static_cast<int>(f));
    }
    // One of ten dots changes in the clear part: it stands still, however wild the disturbed part is. Three of ten: it
    // turns.
    const auto changing = [&](std::uint8_t dots) {
        Frames out(whole.begin(), whole.begin() + ui::kDisturbedFrames);
        for (std::uint8_t n = 0; n < 21; ++n) {
            std::vector<std::uint8_t> row(10, 149);
            std::fill_n(row.begin(), dots, static_cast<std::uint8_t>(150 + n));
            out.push_back(frame(300, 100, row));
        }
        const auto picture = ui::make_turning_picture(out, colours);
        REQUIRE(picture);
        return (*picture)->turns;
    };
    CHECK_FALSE(changing(1));
    CHECK(changing(3));
    // The nearest frame: the still picture shows a bar that falls to the right, twice as large and in other colours. Of
    // three frames the second one does so, too.
    const auto bar = [](std::int32_t size, bool falls, std::int16_t colour) {
        ui::PixelImage image({size, size});
        for (std::int32_t y = 0; y < size; ++y) {
            for (std::int32_t x = 0; x < size; ++x) {
                if (std::abs((falls ? x : size - 1 - x) - y) < size / 8) {
                    image.set(x, y, colour);
                }
            }
        }
        return image;
    };
    ui::TurningPicture three;
    three.palette = {.start = 192, .colours = {formats::Vga6{20, 20, 20}}};
    three.frames = {bar(40, false, 192), bar(40, true, 192), bar(40, false, 192)};
    CHECK(ui::nearest_frame(three, bar(80, true, 5), {.start = 5, .colours = {formats::Vga6{40, 30, 20}}}) == 1);
    CHECK(ui::nearest_frame(three, bar(80, false, 5), {.start = 5, .colours = {formats::Vga6{40, 30, 20}}}) == 0);
    CHECK(ui::nearest_frame(three, ui::PixelImage({8, 8}), {}) == 0);  // an empty one
    colours.colours.assign(65, {});
    CHECK_FALSE(ui::make_turning_picture(Frames{frame(300, 100, {149})}, colours));
}

// Stripes and noise go out of the disturbed frames, their light goes evenly from the last clear frame to the first one,
// and the outline stays as it was (#2811, S190).
TEST_CASE("turning picture: the disturbed frames are made calm (#2811)", "[ui][book]") {
    constexpr std::int32_t kSide = 24;
    formats::PalettePart greys{.start = 192, .colours = {}};
    for (std::uint8_t v = 0; v < 64; ++v) {
        greys.colours.push_back({v, v, v});
    }
    // A disc with a dark and a bright half on 640x480; kind 1 has stripes of four rows, kind 2 noise.
    const auto frame = [&](int kind, int brighter) {
        auto sprite = std::make_shared<render::Sprite>();
        sprite->size = {640, 480};
        for (std::int32_t y = 0; y < kSide; ++y) {
            for (std::int32_t x = 0; x < kSide; ++x) {
                const std::int32_t dx = 2 * x + 1 - kSide;
                const std::int32_t dy = 2 * y + 1 - kSide;
                if (dx * dx + dy * dy > kSide * kSide) {
                    continue;
                }
                int light = (x < kSide / 2 ? 20 : 36) + brighter;
                light += kind == 1 ? (y % 4 < 2 ? 9 : -9) : kind == 2 ? ((x * 7 + y * 13) % 5 < 2 ? 9 : -6) : 0;
                render::SpriteRun run{};
                run.column = static_cast<decltype(run.column)>(300 + x);
                run.row = static_cast<decltype(run.row)>(100 + y);
                run.count = 1;
                run.offset = static_cast<decltype(run.offset)>(sprite->bytes.size());
                sprite->runs.push_back(run);
                sprite->bytes.push_back(static_cast<std::uint8_t>(192 + light));
            }
        }
        return std::shared_ptr<const render::Sprite>{std::move(sprite)};
    };
    std::vector<std::shared_ptr<const render::Sprite>> frames;
    for (int f = 0; f < 30; ++f) {
        frames.push_back(frame(f < 9 ? 1 + f % 2 : 0, f < 9 ? -8 : f % 2 == 0 ? 0 : 8));
    }
    const auto made = ui::make_turning_picture(frames, greys);
    REQUIRE(made);
    const auto& out = (*made)->frames;
    REQUIRE(out.size() == 30);
    // The mean step from a dot to the one below it, and the mean light.
    const auto rough = [&](const ui::PixelImage& image) {
        double steps = 0;
        double light = 0;
        double count = 0;
        for (std::int32_t y = 0; y + 1 < image.size.h; ++y) {
            for (std::int32_t x = 0; x < image.size.w; ++x) {
                if (image.at(x, y) != ui::PixelImage::kClear && image.at(x, y + 1) != ui::PixelImage::kClear) {
                    steps += std::abs(image.at(x, y) - image.at(x, y + 1));
                    light += image.at(x, y) - 192;
                    count += 1;
                }
            }
        }
        return std::pair{steps / count, light / count};
    };
    const double last = rough(out[29]).second;
    const double first = rough(out[9]).second;
    for (std::size_t f = 0; f < 9; ++f) {
        CAPTURE(f);
        CHECK(rough(out[f]).first < 2.6);  // with stripes 9 and more
        const double wanted = last + (first - last) * static_cast<double>(f + 1) / 10;
        CHECK(std::abs(rough(out[f]).second - wanted) < 1.5);
        std::size_t outline = 0;
        for (std::size_t i = 0; i < out[f].pixels.size(); ++i) {
            const bool clear = out[f].pixels[i] == ui::PixelImage::kClear;
            outline += clear != (out[20].pixels[i] == ui::PixelImage::kClear) ? std::size_t{1} : std::size_t{0};
        }
        CHECK(outline == 0);
    }
    CHECK(rough(out[9]).first < 0.1);
}

TEST_CASE("encyclopedia: the open page's picture turns, held when animations are off or calm (#2471, #2811)",
          "[ui][book]") {
    struct Back {
        ~Back() { ui::set_access_look({}, Language::english); }
    } back;
    ui::set_access_look({}, Language::english);
    const auto book_of_two = std::make_shared<ui::Book>(*pictured(1));
    book_of_two->pages[0].turns = 12;
    std::vector<int> asked;
    bool moves = true;
    ui::EncyclopediaScreen s(plain_art(), book_of_two, Language::english, 0);
    CHECK_FALSE(s.turning_frame());  // nobody gives any: the still picture stays
    CHECK(shown_pixels(s, {640, 480}) > 0);
    s.set_turning(
        [&asked](int app) {
            asked.push_back(app);
            auto turning = std::make_shared<ui::TurningPicture>();
            turning->whole = true;
            for (std::int32_t f = 0; f < 30; ++f) {  // frame f is a bar f + 1 dots wide
                ui::PixelImage image({30, 20});
                for (std::int32_t x = 0; x <= f; ++x) {
                    for (std::int32_t y = 0; y < 20; ++y) {
                        image.set(x, y, kPictureColour);
                    }
                }
                turning->frames.push_back(std::move(image));
            }
            return std::shared_ptr<const ui::TurningPicture>{std::move(turning)};
        },
        [&moves] { return moves; });
    CHECK(asked == std::vector<int>{12});
    CHECK(s.turning_frame() == 0);
    const auto first = shown_pixels(s, {640, 480});
    CHECK(first > 0);
    CHECK(shown_pixels(s, {1280, 540}) >= first);
    // One second of the screen clock is 12 pictures, so a whole turn takes 2.5 seconds: slower than the scene's 18.
    const auto wait = [&s](int ticks) {
        for (int tick = 0; tick < ticks; ++tick) {
            CHECK(s.tick().kind == Kind::stay);
        }
    };
    wait(60);
    CHECK(s.turning_frame() == 12);
    CHECK(shown_pixels(s, {640, 480}) > 8 * first);
    wait(85);
    CHECK(s.turning_frame() == 29);
    wait(5);
    CHECK(s.turning_frame() == 0);  // on and on the same way round
    wait(60);
    // Without motion the same frame stays, whatever time goes by, and it goes on from there: no jump (#2499).
    const auto held = [&s, &wait] {
        const auto pixels = shown_pixels(s, {640, 480});
        wait(60);
        return pixels == shown_pixels(s, {640, 480}) && s.turning_frame() == 12;
    };
    moves = false;
    CHECK(held());
    ui::set_access_look({.calm = true}, Language::english);
    CHECK(held());
    moves = true;
    CHECK(held());  // still calm
    ui::set_access_look({}, Language::english);
    CHECK(shown_pixels(s, {640, 480}) > 8 * first);
    wait(5);
    CHECK(s.turning_frame() == 13);
    // Another page without one: nothing turns there; back again it begins anew.
    s.open(1);
    CHECK_FALSE(s.turning_frame());
    s.open(0);
    CHECK(s.turning_frame() == 0);
    CHECK(asked == std::vector<int>{12, 12});
}

TEST_CASE("encyclopedia: the second half of the double click that opened it presses nothing (#2480)", "[ui][book]") {
    ui::EncyclopediaScreen s(plain_art(), pictured(1), Language::english, 0);
    s.set_canvas({640, 480});
    ui::Surface surface;
    s.draw(surface);
    ui::InputEvent press;
    press.type = ui::InputEvent::Type::mouse_down;
    press.pos = {500, 446};  // Close, and CODEX of the information screen
    press.clicks = 2;
    const auto let_go = [&] {
        ui::InputEvent up = press;
        up.type = ui::InputEvent::Type::mouse_up;
        return s.handle(up);
    };
    CHECK(s.handle(press).kind == Kind::stay);
    CHECK(let_go().kind == Kind::stay);
    // Once the window has had a click of its own, a quick second one counts as well.
    press.pos = {500, 446};
    press.clicks = 2;
    const auto down = s.handle(press);
    CHECK((down.kind == Kind::pop || let_go().kind == Kind::pop));
}

TEST_CASE("encyclopedia: a click on the turning picture holds it and lets it go on, by mouse and keys (#2499, #2839)",
          "[ui][book][mark]") {
    struct Back {
        ~Back() { ui::set_access_look({}, Language::english); }
    } back;
    ui::set_access_look({}, Language::english);
    using Part = ui::EncyclopediaScreen::BookPart;
    const auto book_of_two = std::make_shared<ui::Book>(*pictured(1));
    book_of_two->pages[0].turns = 12;
    for (int n = 0; n < 60; ++n) {  // so long that the page scrolls
        book_of_two->pages[0].text += "\nline";
    }
    const auto art = plain_art();
    for (const render::Size canvas : {render::Size{640, 480}, {854, 480}, {1138, 480}, {1280, 540}, {1280, 720}}) {
        CAPTURE(canvas.w, canvas.h);
        bool moves = true;
        bool there = true;
        int pressed = 0;
        ui::EncyclopediaScreen s(art, book_of_two, Language::english, 0);
        s.set_turning(
            [](int) {
                auto turning = std::make_shared<ui::TurningPicture>();
                turning->frames.assign(15, ui::PixelImage({208, 100}, kPictureColour));  // as wide as the widest
                return std::shared_ptr<const ui::TurningPicture>{std::move(turning)};
            },
            [&moves] { return moves; });
        ui::Surface surface;
        const auto look = [&] {
            s.set_canvas(canvas);
            surface.set_size(canvas);
            s.draw(surface);
        };
        const auto click = [&s](render::Point at) {
            ui::InputEvent e;
            e.type = ui::InputEvent::Type::mouse_down;
            e.button = ui::MouseButton::left;
            e.pos = at;
            s.handle(e);
        };
        look();
        const render::Rect picture = s.picture_rect();
        const render::Point middle{picture.x + picture.w / 2, picture.y + picture.h / 2};
        CHECK_FALSE(s.motion_rect());  // nobody has given a click anything to do
        CHECK(s.click_sound(middle) == ui::ClickSound::none);
        s.set_motion_switch({.there = [&there] { return there; },
                             .press =
                                 [&] {
                                     moves = !moves;
                                     ++pressed;
                                 }});
        look();
        REQUIRE(s.motion_rect());
        const render::Rect place = *s.motion_rect();
        CHECK(place == s.room_rect());
        CHECK(place.contains(middle));
        CHECK(s.click_sound(middle) == ui::ClickSound::field);
        click(middle);
        CHECK(pressed == 1);
        CHECK_FALSE(s.moving());
        look();
        CHECK(s.motion_rect() == place);  // it does not move away under the pointer
        click(middle);
        CHECK(pressed == 2);
        CHECK(s.moving());
        click({place.x - 3, place.y + 5});  // beside its room is no picture
        CHECK(pressed == 2);
        // The keys reach it once on the way round, Enter leaves the light there.
        int reached = 0;
        for (int tab = 0; tab < 6; ++tab) {
            s.handle(key(ui::Key::tab));
            if (s.part() == Part::motion) {
                ++reached;
                CHECK(s.mark_fields().chosen == place);
                s.handle(key(ui::Key::enter));
                CHECK(s.part() == Part::motion);
            }
        }
        CHECK(reached >= 1);
        CHECK(pressed == 2 + reached);
        // Scrolled: in the third column it stays where it is; on the page the part in sight takes the click, and what
        // has left the page takes none.
        ui::InputEvent wheel;
        wheel.type = ui::InputEvent::Type::mouse_wheel;
        wheel.wheel = -1;
        wheel.pos = {s.layout().page.x + 5, s.layout().page.y + 5};
        const int before = pressed;
        if (s.layout().side.w > 0) {
            s.handle(wheel);
            CHECK(s.page_scroll() > 0);
            CHECK(s.motion_rect() == place);
            std::size_t read = 0;
            do {  // the Tab that reaches the picture beside the text leaves the text where it is
                read = s.page_scroll();
                s.handle(key(ui::Key::tab));
            } while (s.part() != Part::motion);
            CHECK(read > 0);
            CHECK(s.page_scroll() == read);
        } else {
            for (int n = 0; n < 3; ++n) {
                s.handle(wheel);
            }
            REQUIRE(s.motion_rect());
            const render::Rect left = *s.motion_rect();
            CHECK(left.y == s.layout().page.y);
            CHECK(left.h < place.h);
            CHECK(left.h > 0);
            click({left.x + 5, left.y + left.h - 2});
            CHECK(pressed == before + 1);
            click({left.x + 5, left.y + left.h + 2});
            CHECK(pressed == before + 1);
            for (int n = 0; n < 5; ++n) {
                s.handle(wheel);
            }
            CHECK_FALSE(s.motion_rect());
            for (int n = 0; n < 9 && s.part() != Part::motion; ++n) {  // a Tab brings it back into sight
                s.handle(key(ui::Key::tab));
            }
            CHECK(s.page_scroll() == 0);
            CHECK(s.motion_rect() == place);
        }
        // With the animations off, with the calm pictures and on a page whose picture does not turn a click does
        // nothing.
        there = false;
        CHECK_FALSE(s.motion_rect());
        there = true;
        ui::set_access_look({.calm = true}, Language::english);
        CHECK_FALSE(s.motion_rect());
        ui::set_access_look({}, Language::english);
        CHECK(s.motion_rect());
        s.open(1);
        look();
        CHECK_FALSE(s.motion_rect());
    }
}

TEST_CASE("encyclopedia, trial: stop changes to the still picture, as large and at the same place (#2499)",
          "[ui][book]") {
    struct Back {
        ~Back() { ui::set_access_look({}, Language::english); }
    } back;
    ui::set_access_look({}, Language::english);
    using Motion = ui::EncyclopediaScreen::Motion;
    // A bar on 40x40 that turns from lying to standing; the still picture shows it half as large, lying or crosswise.
    const auto bar = [](std::int32_t size, double angle, std::int16_t colour) {
        ui::PixelImage image({size, size});
        const double middle = size / 2.0;
        for (std::int32_t y = 0; y < size; ++y) {
            for (std::int32_t x = 0; x < size; ++x) {
                const double dx = x + 0.5 - middle;
                const double dy = y + 0.5 - middle;
                const double along = dx * std::cos(angle) + dy * std::sin(angle);
                const double beside = dy * std::cos(angle) - dx * std::sin(angle);
                if (std::abs(along) < size * 0.4 && std::abs(beside) < size * 0.12) {
                    image.set(x, y, colour);
                }
            }
        }
        return image;
    };
    const auto turning = std::make_shared<ui::TurningPicture>();
    turning->palette = {.start = 192, .colours = {formats::Vga6{20, 20, 20}}};
    for (int f = 0; f < 15; ++f) {
        turning->frames.push_back(bar(40, f * 0.1, 192));  // up to 80 degrees
    }
    const formats::PalettePart colours{.start = 200, .colours = {formats::Vga6{50, 40, 30}}};
    const auto dots = [](const ui::PixelImage& image) {
        return std::ranges::count_if(image.pixels, [](std::int16_t v) { return v != ui::PixelImage::kClear; });
    };
    ui::StopPicture like(turning, bar(20, 0.5, 200), colours, 2);
    CHECK(like.similar());
    CHECK((like.nearest() >= 4 && like.nearest() <= 6));
    CHECK(like.still().image.size == render::Size{80, 80});
    const auto wanted = 4 * dots(turning->frames.at(like.nearest()));
    CHECK(std::abs(dots(like.still().image) - wanted) < wanted / 8);
    ui::StopPicture unlike(turning, bar(20, -0.8, 200), colours, 1);
    CHECK_FALSE(unlike.similar());
    CHECK(unlike.still().image.size == render::Size{40, 40});
    // On the way every dot is one of the joined colours; at its beginning those of the frame, at its end the still
    // ones.
    const auto& start = like.fade(like.nearest(), 0);
    CHECK(start.palette.start == 192);
    CHECK(start.palette.colours.size() == 3);  // of the frame, of the still one, and the ground
    CHECK(dots(start.image) >= wanted);
    CHECK(std::ranges::count(start.image.pixels, 193) <= dots(start.image) - wanted);
    // In the window: it runs on to the like frame, changes, is still; and back.
    const auto book = std::make_shared<ui::Book>(*pictured(1));
    auto small = std::make_shared<render::Sprite>();
    small->size = {20, 20};
    small->coding = render::Sprite::Coding::raw;
    for (const std::int16_t v : bar(20, 0.5, 200).pixels) {
        small->bytes.push_back(v == ui::PixelImage::kClear ? std::uint8_t{0} : static_cast<std::uint8_t>(v));
    }
    book->pages[0].turns = 12;
    book->pages[0].picture = small;
    book->pages[0].palette = colours;
    bool moves = true;
    bool trial = true;
    const auto art = plain_art();
    for (std::uint8_t grey = 0; grey < 64; ++grey) {  // so that the window's own lines find no colour of the picture
        art->palette[std::size_t{100} + grey] = {grey, grey, grey};
    }
    ui::EncyclopediaScreen s(art, book, Language::english, 0);
    s.set_turning([&](int) { return turning; }, [&moves] { return moves; });
    s.set_trial([&trial] { return trial; });
    s.set_motion_switch({.press = [&moves] { moves = !moves; }});
    ui::Surface surface;
    s.set_canvas({640, 480});
    // The window beside the picture never changes with it.
    std::optional<std::vector<formats::Vga6>> beside;
    const auto look = [&] {
        s.draw(surface);
        std::vector<formats::Vga6> now;
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < 200; ++x) {
                now.push_back(surface.palette()[surface.pixels().at({x, y})]);
            }
        }
        if (!beside) {
            beside = now;
        }
        CHECK((now == *beside));
    };
    look();
    CHECK(s.motion() == Motion::turns);
    for (int tick = 0; tick < 30; ++tick) {
        s.tick();
    }
    CHECK(s.turning_frame() != like.nearest());
    moves = false;
    look();
    CHECK(s.motion() == Motion::runs_on);
    int ticks = 0;
    while (s.motion() == Motion::runs_on && ticks < 200) {
        s.tick();
        ++ticks;
    }
    CHECK(s.motion() == Motion::fades_out);
    CHECK(ticks < 150);
    CHECK(s.turning_frame() == like.nearest());
    for (int tick = 0; tick < ui::StopPicture::kFadeTicks; ++tick) {
        look();
        s.tick();
    }
    CHECK(s.motion() == Motion::still);
    CHECK_FALSE(s.turning_frame());
    look();
    CHECK(std::ranges::count(surface.pixels().pixels(), 200) > 0);
    CHECK(std::ranges::count(surface.pixels().pixels(), 192) == 0);
    moves = true;  // back, and a second press in the middle of it
    look();
    CHECK(s.motion() == Motion::fades_in);
    s.tick();
    moves = false;
    look();
    CHECK(s.motion() == Motion::fades_out);
    s.tick();
    CHECK(s.motion() == Motion::still);
    moves = true;
    for (int tick = 0; tick <= ui::StopPicture::kFadeTicks; ++tick) {
        look();
        s.tick();
    }
    CHECK(s.motion() == Motion::turns);
    CHECK(s.turning_frame() == like.nearest());
    // A page opened while the pictures are held shows the still one at once, and the row works while the window is
    // open.
    moves = false;
    beside.reset();  // another line of the list is open for a moment
    s.open(1);
    s.open(0);
    CHECK(s.motion() == Motion::still);
    trial = false;
    look();
    CHECK(s.motion() == Motion::held);
    CHECK(s.turning_frame());
    trial = true;
    look();
    CHECK(s.motion() == Motion::still);
    // With the calm pictures nothing moves on the way.
    moves = true;
    ui::set_access_look({.calm = true}, Language::english);
    look();
    CHECK(s.motion() == Motion::still);
    ui::set_access_look({}, Language::english);
}

TEST_CASE("encyclopedia: the list has groups with headings, the keys go through the entries only (#2469)",
          "[ui][book][mark]") {
    // Forty entries in three groups; the names run against the groups, so that both orders are seen.
    auto made = std::make_shared<ui::Book>();
    made->groups = {"First", "Second", "Third"};
    for (int i = 0; i < 40; ++i) {
        ui::BookPage page;
        page.name = std::string(1, static_cast<char>('A' + i % 26)) + std::to_string(i);
        page.key = page.name;
        page.group = 2 - i % 3;
        made->pages.push_back(page);
    }
    const auto entries = made->in_area(Area::technologies);
    REQUIRE(entries.size() == 40);
    for (std::size_t i = 1; i < entries.size(); ++i) {
        const ui::BookPage& before = made->pages[entries[i - 1]];
        const ui::BookPage& now = made->pages[entries[i]];
        CHECK((before.group < now.group || (before.group == now.group && before.key < now.key)));
    }
    auto art = plain_art();
    // Every grey as well: the colour search passes over the highest red a palette has.
    for (std::uint8_t grey = 0; grey < 64; ++grey) {
        art->palette[std::size_t{100} + grey] = {grey, grey, grey};
    }
    art->palette[kBandColour] = {37, 63, 29};  // the arrow to the open page
    art->palette[kBandColour + 1] = {34, 50, 24};
    art->palette[kBandColour + 2] = {25, 42, 19};
    ui::EncyclopediaScreen s(art, made, Language::english);
    CHECK(s.page() == entries[0]);
    REQUIRE(s.heading_rect(0));
    REQUIRE(s.entry_rect(0));
    CHECK(s.entry_rect(0)->y == s.heading_rect(0)->y + ui::kBookRow);
    // Down goes over a heading to the next entry; a click on a heading opens nothing.
    std::size_t second = 0;
    while (made->pages[entries[second]].group == 0) {
        ++second;
    }
    for (std::size_t n = 0; n < second; ++n) {
        s.handle(key(ui::Key::down));
    }
    CHECK(s.page() == entries[second]);
    REQUIRE(s.heading_rect(1));
    CHECK(s.entry_rect(second)->y == s.heading_rect(1)->y + ui::kBookRow);
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = {s.heading_rect(1)->x + 30, s.heading_rect(1)->y + 4};
    s.handle(click);
    CHECK(s.page() == entries[second]);
    CHECK(s.click_sound(click.pos) == ui::ClickSound::none);
    click.pos.y += ui::kBookRow;
    CHECK(s.click_sound(click.pos) == ui::ClickSound::field);
    // Back to the first entry: its heading comes into sight as well.
    s.handle(key(ui::Key::end));
    CHECK_FALSE(s.heading_rect(0));
    s.handle(key(ui::Key::home));
    CHECK(s.page() == entries[0]);
    CHECK(s.heading_rect(0));
    // The arrow stands left of the open entry and grows from its heading.
    s.handle(key(ui::Key::down));
    s.handle(key(ui::Key::down));
    const render::Rect tip = glowing_place(s, {640, 480});
    const render::Rect line = *s.entry_rect(2);
    CHECK(tip.x > line.x);
    CHECK(tip.x + tip.w < s.layout().list.x);
    CHECK(tip.y + tip.h <= line.y + line.h);
    CHECK(tip.y > s.heading_rect(0)->y);
    // Its heading out of sight: the arrow comes from the upper edge of the list, never from above it.
    for (std::size_t n = 0; n < 6; ++n) {
        ui::InputEvent wheel;
        wheel.type = ui::InputEvent::Type::mouse_wheel;
        wheel.wheel = -1;
        wheel.pos = {s.layout().list.x + 5, s.layout().list.y + 5};
        s.handle(wheel);
    }
    click.pos.y = s.layout().list.y + 5 * ui::kBookRow + 4;
    s.handle(click);
    CHECK(made->pages[*s.page()].group == 1);
    CHECK_FALSE(s.heading_rect(1));
    CHECK(glowing_place(s, {640, 480}).y >= s.layout().list.y);
    // What a search finds has no headings, and everything is still found.
    for (const char c : {'a', '2', '6'}) {
        s.handle(key(ui::Key::character, c));
    }
    CHECK(s.shown().size() == 1);
    CHECK(s.entry_rect(0)->y == s.layout().list.y);
    // A page without a group stands behind all groups.
    made->pages[0].group = -1;
    CHECK(made->in_area(Area::technologies).back() == 0);
}

TEST_CASE("encyclopedia: the button for what is known stays under the pointer, also over a long list (#2415, #2808)",
          "[ui][book][mark]") {
    auto made = std::make_shared<ui::Book>();
    for (int i = 0; i < 80; ++i) {  // every second one is there
        ui::BookPage page;
        page.name = page.key = "Tech " + std::to_string(100 + i);
        page.state = i % 2 == 0 ? ui::BookState::have : ui::BookState::reachable;
        made->pages.push_back(page);
    }
    ui::EncyclopediaScreen s(plain_art(), made, Language::english, 78);
    REQUIRE(s.mine_rect());  // the open page is far down
    const render::Rect place = *s.mine_rect();
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = {place.x + 20, place.y + 4};
    for (const bool wanted : {true, false, true, false}) {  // always the same spot
        s.handle(click);
        CHECK(s.only_mine() == wanted);
        CHECK(s.page() == 78);
        CHECK(s.mine_rect() == place);
        CHECK(s.entry_rect(wanted ? 39 : 78));  // and the open page stays in sight
    }
    // A book about nothing that can be missing has no such button, and the search takes its room.
    for (ui::BookPage& page : made->pages) {
        page.state = ui::BookState::general;
    }
    ui::EncyclopediaScreen all(plain_art(), made, Language::english, 0);
    CHECK_FALSE(all.mine_rect());
    CHECK(all.layout().known.w == 0);
    CHECK(all.layout().search.x + all.layout().search.w == place.x + place.w);
}

TEST_CASE("encyclopedia: every picture stands in the same room, however long the name of the page (#2810)",
          "[ui][book]") {
    auto art = plain_art();  // letters of 6 pixels
    for (const render::Size canvas : {render::Size{640, 480}, {854, 480}, {960, 720}, {1280, 540}, {1280, 720}}) {
        CAPTURE(canvas.w, canvas.h);
        std::optional<render::Rect> room;
        for (const std::size_t letters : {std::size_t{10}, std::size_t{40}}) {
            auto b = std::make_shared<ui::Book>(*pictured(1));
            b->pages[0].name.assign(letters, 'A');
            b->pages[1].name.assign(50, 'A');  // the longest name makes the list's width
            b->pages[0].facts.assign(letters / 3, {"Label:", "a value of several words"});
            ui::EncyclopediaScreen s(art, b, Language::english, 0);
            ui::Surface surface;
            s.set_canvas(canvas);
            surface.set_size(canvas);
            s.draw(surface);
            if (!room) {
                room = s.room_rect();
            }
            CHECK(s.room_rect() == room);
            CHECK(room->w > 0);
            // No value goes into the room; those below it have the whole width of the page.
            const std::int32_t rows = (s.room_rect().h + ui::kBookLine - 1) / ui::kBookLine;
            std::int32_t row = 0;
            for (const auto& lines : s.fact_lines()) {
                const bool beside = s.layout().side.w == 0 && row < rows;
                for (const std::string& line : lines) {
                    CHECK((!beside || s.layout().page.x + static_cast<std::int32_t>(line.size()) * 6 < room->x));
                    ++row;
                }
                CHECK((beside || lines.size() == 1));
            }
        }
    }
}

TEST_CASE("encyclopedia: only what is known, by mouse and by keys, whatever is hidden (#2415, #2808)",
          "[ui][book][mark]") {
    using State = ui::BookState;
    using Part = ui::EncyclopediaScreen::BookPart;
    using Pages = std::vector<std::size_t>;
    auto made = std::make_shared<ui::Book>();
    const std::array states{State::reachable, State::have, State::future, State::have, State::general};
    for (std::size_t i = 0; i < states.size(); ++i) {
        ui::BookPage page;
        page.name = "Tech " + std::to_string(i);
        page.key = page.name;
        page.state = states[i];
        made->pages.push_back(page);
    }
    ui::BookPage planet;
    planet.area = Area::planets;
    planet.name = planet.key = "Planet";
    made->pages.push_back(planet);
    BookHide hide = BookHide::nothing;
    ui::EncyclopediaScreen s(plain_art(), made, Language::english, 2);
    s.set_hides([&hide] { return hide; });
    const auto click = [&s](const render::Rect& at) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::mouse_down;
        e.button = ui::MouseButton::left;
        e.pos = {at.x + 20, at.y + 4};
        CHECK(s.click_sound(e.pos) == ui::ClickSound::field);
        s.handle(e);
    };
    REQUIRE(s.mine_rect());
    const render::Rect button = *s.mine_rect();
    CHECK(s.entry_rect(0)->y == s.layout().list.y);  // the list has no line for it any more
    CHECK(s.shown() == Pages{0, 1, 2, 3, 4});
    click(button);
    CHECK(s.only_mine());
    CHECK(s.shown() == Pages{1, 3, 4});  // general things stay
    CHECK(s.page() == 2);                // the open page as well
    REQUIRE(s.mine_rect());
    // A search still finds everything; the button is dim then and takes no click.
    s.handle(key(ui::Key::character, 't'));
    CHECK(s.shown().size() == made->pages.size());  // the planet has a t as well
    CHECK_FALSE(s.mine_rect());
    CHECK(s.click_sound({button.x + 20, button.y + 4}) == ui::ClickSound::none);
    s.handle(key(ui::Key::backspace));
    CHECK(s.shown() == Pages{1, 3, 4});
    hide = BookHide::future;
    s.handle(key(ui::Key::up));
    CHECK(s.shown() == Pages{1, 3, 4});
    // Everything it would take away is hidden already: dim, the same list.
    hide = BookHide::unknown;
    s.handle(key(ui::Key::up));
    CHECK(s.shown() == Pages{1, 3, 4});
    CHECK_FALSE(s.mine_rect());
    hide = BookHide::nothing;
    s.handle(key(ui::Key::up));
    click(*s.mine_rect());
    CHECK_FALSE(s.only_mine());
    CHECK(s.shown().size() == 5);
    // With the keys: Tab reaches it behind the areas, Enter switches and stays there.
    while (s.part() != Part::mine) {
        s.handle(key(ui::Key::tab));
    }
    CHECK(s.mark_fields().chosen == button);
    s.handle(key(ui::Key::enter));
    CHECK(s.only_mine());
    CHECK(s.part() == Part::mine);
    // Back on a page of another area the light still stands on it, now dim: Enter does nothing, as a click.
    s.open(5);
    s.open(0);
    while (s.part() != Part::mine) {
        s.handle(key(ui::Key::tab));
    }
    s.handle(key(ui::Key::backspace));
    REQUIRE(s.page() == 5);
    REQUIRE(s.part() == Part::mine);
    REQUIRE_FALSE(s.mine_rect());
    const bool only = s.only_mine();
    s.handle(key(ui::Key::enter));
    CHECK(s.only_mine() == only);
    // An area without technologies: Tab passes over it, and it stands where it stood.
    CHECK_FALSE(s.mine_rect());
    CHECK(s.layout().known == button);
    for (int n = 0; n < 6; ++n) {
        s.handle(key(ui::Key::tab));
        CHECK(s.part() != Part::mine);
    }
}

TEST_CASE("encyclopedia: Down begins with the first entry when the open page is not in the list (#2487)",
          "[ui][book][mark]") {
    using State = ui::BookState;
    using Part = ui::EncyclopediaScreen::BookPart;
    auto made = std::make_shared<ui::Book>();
    for (const State state : {State::reachable, State::have, State::have, State::have}) {
        ui::BookPage page;
        page.name = page.key = "Tech " + std::to_string(made->pages.size());
        page.state = state;
        made->pages.push_back(page);
    }
    for (const bool by_mouse : {false, true}) {
        CAPTURE(by_mouse);
        ui::EncyclopediaScreen s(plain_art(), made, Language::english, 0);
        if (by_mouse) {
            REQUIRE(s.mine_rect());
            ui::InputEvent e;
            e.type = ui::InputEvent::Type::mouse_down;
            e.button = ui::MouseButton::left;
            e.pos = {s.mine_rect()->x + 20, s.mine_rect()->y + 4};
            s.handle(e);
        } else {
            while (s.part() != Part::mine) {
                s.handle(key(ui::Key::tab));
            }
            s.handle(key(ui::Key::enter));
        }
        REQUIRE(s.only_mine());
        REQUIRE(s.page() == 0);  // it stays open and is not in the list
        s.handle(key(ui::Key::down));
        CHECK(s.page() == 1);
        s.handle(key(ui::Key::down));
        CHECK(s.page() == 2);
        s.handle(key(ui::Key::up));
        s.handle(key(ui::Key::up));
        CHECK(s.page() == 1);
    }
    // An open page that is in the list: Down goes on from it, as ever.
    ui::EncyclopediaScreen s(plain_art(), made, Language::english, 1);
    s.handle(key(ui::Key::down));
    CHECK(s.page() == 2);
    ui::EncyclopediaScreen first(plain_art(), made, Language::english, 0);
    first.handle(key(ui::Key::down));
    CHECK(first.page() == 1);
}

TEST_CASE("encyclopedia: Down goes on from the entry that was open before a link led out of the list (#2487)",
          "[ui][book][mark]") {
    using State = ui::BookState;
    using Part = ui::EncyclopediaScreen::BookPart;
    auto made = std::make_shared<ui::Book>();
    for (const char* const name : {"Beam A", "Beam B", "Beam C", "Other"}) {
        ui::BookPage page;
        page.name = page.key = name;
        page.state = State::have;
        made->pages.push_back(page);
    }
    made->pages[3].state = made->pages[0].state = State::reachable;
    test::add_link(made->pages[0], "Other", 3);
    const auto press = [](ui::EncyclopediaScreen& s, Part part) {
        for (int n = 0; n < 9 && s.part() != part; ++n) {
            s.handle(key(ui::Key::tab));
        }
        REQUIRE(s.part() == part);
        s.handle(key(ui::Key::enter));
    };
    SECTION("the first result of a search was open: the second one follows") {
        ui::EncyclopediaScreen s(plain_art(), made, Language::english, 3);
        for (const char c : {'b', 'e', 'a', 'm'}) {
            s.handle(key(ui::Key::character, c));
        }
        REQUIRE(s.page() == 0);
        press(s, Part::links);
        REQUIRE(s.page() == 3);
        s.handle(key(ui::Key::down));
        CHECK(s.page() == 1);
    }
    SECTION("nothing of the list was open yet: the first one") {
        ui::EncyclopediaScreen s(plain_art(), made, Language::english, 0);
        press(s, Part::mine);
        REQUIRE(s.only_mine());
        press(s, Part::links);
        REQUIRE(s.page() == 3);
        s.handle(key(ui::Key::down));
        CHECK(s.page() == 1);
        s.handle(key(ui::Key::down));
        CHECK(s.page() == 2);
    }
}

TEST_CASE("technology tree: another choice of what is hidden makes the lines again (#2418)", "[ui][book]") {
    BookHide hide = BookHide::future;
    ui::TechTreeScreen tree(nullptr, eight_lines(3), Language::english, {});
    tree.set_branch_source([&hide] { return eight_lines(hide == BookHide::nothing ? 9 : 3); });
    tree.set_hides([&hide] { return hide; });
    point_at(tree, {1, 1});
    CHECK(tree.branches()[7].lines.size() == 3);
    hide = BookHide::nothing;
    point_at(tree, {1, 1});
    CHECK(tree.branches()[7].lines.size() == 9);
}

TEST_CASE("encyclopedia: the areas stand in a row, so left and right go through them, too (#2411)",
          "[ui][book][mark]") {
    using ui::Key;
    auto made = std::make_unique<ui::EncyclopediaScreen>(nullptr, book(), Language::english);
    const auto& s = *made;
    test::KeyWalk walk(std::move(made));
    walk.press({Key::tab});  // the first page has no links
    REQUIRE(s.part() == ui::EncyclopediaScreen::BookPart::chapters);
    walk.press({Key::right, Key::right, Key::left, Key::enter});
    CHECK(s.area() == Area::buildings);
    CHECK_FALSE(walk.stack.finished());
}

TEST_CASE("encyclopedia: H on the map and over a help box, not with the switch off", "[ui][book][keys]") {
    const ui::InputEvent h = key(ui::Key::character, 'h');
    const ComfortFeatures on;
    for (const char* screen : {"galaxy-map", "colony", "help-box", "research-help"}) {
        CHECK(ui::comfort_action(screen, h, on) == ui::ComfortAction::encyclopedia);
        CHECK_FALSE(ui::comfort_action(screen, h, ComfortFeatures::none()));
    }
    CHECK_FALSE(ui::comfort_action("leaders", h, on));       // hires a waiting leader, as in the original
    CHECK_FALSE(ui::comfort_action("encyclopedia", h, on));  // typing there
    CHECK_FALSE(ui::comfort_action("find", h, on));
    KeyBindings bindings;
    const auto seen = ui::apply_key_bindings("encyclopedia", h, bindings);  // unchanged while typing
    REQUIRE(seen);
    CHECK(seen->character == 'h');
    for (KeyChord& chord : bindings.keys.back()) {  // another key for it: H still reaches the leaders screen
        chord = {};
    }
    const auto hire = ui::apply_key_bindings("leaders", h, bindings);
    REQUIRE(hire);
    CHECK(hire->character == 'h');
}

TEST_CASE("technology tree: as many branches as fit, the others by turning; a line opens its page", "[ui][book]") {
    std::vector<ui::TreeBranch> branches(8);
    for (auto& b : branches) {
        b.heading = "Branch";
        for (std::size_t i = 0; i < 50; ++i) {
            b.lines.push_back({.kind = ui::TreeLineKind::open, .text = "Line", .page = i});
        }
    }
    branches[5].lines[20].kind = ui::TreeLineKind::researching;
    branches[5].lines[10].unfinished = true;
    CHECK(ui::tree_layout({640, 480}, 8).columns == 3);
    CHECK(ui::tree_layout({854, 480}, 8).columns == 4);
    CHECK(ui::tree_layout({1600, 480}, 8).columns == 8);
    std::size_t opened = 99;
    ui::TechTreeScreen s(nullptr, std::move(branches), Language::english, [&](std::size_t n) {
        opened = n;
        return ui::Transition::stay();
    });
    CHECK(s.first_branch() == 3);  // the page of the running project
    CHECK(s.first_row() == 10);
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = {s.layout().body.x + 4, s.layout().body.y + 2 * ui::kTreeLine + 1};
    s.handle(click);
    CHECK(opened == 12);
    CHECK(s.handle(key(ui::Key::escape)).kind == Kind::pop);
}

// The body's width does not divide by its columns: the pixel left over opened the branch out of sight (#2297).
TEST_CASE("technology tree: the blank edge beside the last column opens nothing", "[ui][book]") {
    std::vector<ui::TreeBranch> branches(8);
    for (std::size_t b = 0; b < branches.size(); ++b) {
        branches[b].lines.push_back({.kind = ui::TreeLineKind::open, .text = "Line", .page = b});
    }
    std::size_t opened = 99;
    ui::TechTreeScreen s(nullptr, std::move(branches), Language::english, [&](std::size_t n) {
        opened = n;
        return ui::Transition::stay();
    });
    const ui::TreeLayout l = s.layout();
    const auto columns = static_cast<std::int32_t>(l.columns);
    REQUIRE(columns == 3);
    REQUIRE(l.body.w > columns * l.column_width);
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = {l.body.x + columns * l.column_width, l.body.y + 1};
    s.handle(click);
    CHECK(opened == 99);
    click.pos.x -= 1;
    s.handle(click);
    CHECK(opened == 2);
}

TEST_CASE("technology tree: Close closes it and the window below, a page over it has a way back", "[ui][book]") {
    const auto click = [](render::Rect r, ui::Screen& s) {
        ui::InputEvent e;
        e.button = ui::MouseButton::left;
        e.pos = {r.x + 3, r.y + 3};
        e.type = ui::InputEvent::Type::mouse_down;
        ui::Transition t = s.handle(e);
        e.type = ui::InputEvent::Type::mouse_up;
        ui::Transition up = s.handle(e);
        return t.kind != Kind::stay ? std::move(t) : std::move(up);
    };
    const auto flag = std::make_shared<bool>(false);
    ui::EncyclopediaScreen under(nullptr, book(), Language::english, {},
                                 [](const std::shared_ptr<bool>&) { return ui::Transition::stay(); });
    ui::TechTreeScreen tree(nullptr, std::vector<ui::TreeBranch>(8), Language::english, {}, flag);
    ui::EncyclopediaScreen page(nullptr, book(), Language::english, 0);
    page.set_over_tree(flag);
    CHECK(click(ui::encyclopedia_layout({640, 480}).back, page).kind == Kind::pop);
    CHECK_FALSE(*flag);
    CHECK(tree.tick().kind == Kind::stay);
    CHECK(click(ui::encyclopedia_layout({640, 480}).close, page).kind == Kind::pop);
    CHECK(*flag);
    CHECK(tree.tick().kind == Kind::pop);
    *flag = false;
    CHECK(click(tree.layout().pages, tree).kind == Kind::pop);
    CHECK_FALSE(*flag);
    CHECK(click(tree.layout().close, tree).kind == Kind::pop);
    CHECK(*flag);
}

namespace {

// A tree of eight branches with one line each; the branch in research is the sixth.
std::vector<ui::TreeBranch> eight_branches() {
    std::vector<ui::TreeBranch> branches(8);
    for (std::size_t b = 0; b < branches.size(); ++b) {
        branches[b].lines.push_back({.kind = ui::TreeLineKind::open, .text = "Line", .page = b});
    }
    branches[5].lines[0].kind = ui::TreeLineKind::researching;
    return branches;
}

// A press and release on a button of the tree.
void press(ui::TechTreeScreen& tree, const render::Rect& button) {
    ui::InputEvent e;
    e.button = ui::MouseButton::left;
    e.pos = {button.x + 3, button.y + 3};
    e.type = ui::InputEvent::Type::mouse_down;
    CHECK(tree.handle(e).kind == Kind::stay);
    e.type = ui::InputEvent::Type::mouse_up;
    CHECK(tree.handle(e).kind == Kind::stay);
}

}  // namespace

TEST_CASE("technology tree: < and > turn whole pages, the last one keeps its rest empty (#2412)", "[ui][book]") {
    std::size_t opened = 99;
    ui::TechTreeScreen tree(nullptr, eight_branches(), Language::english, [&](std::size_t n) {
        opened = n;
        return ui::Transition::stay();
    });
    REQUIRE(tree.layout().columns == 3);
    CHECK(tree.first_branch() == 3);  // opened on the page of the branch in research
    press(tree, tree.layout().right);
    CHECK(tree.first_branch() == 6);  // two branches are left, nothing of the page before is seen again
    press(tree, tree.layout().right);
    CHECK(tree.first_branch() == 6);
    // The third column is empty: nothing opens there.
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = {tree.layout().body.x + 2 * tree.layout().column_width + 4, tree.layout().body.y + 1};
    tree.handle(click);
    CHECK(opened == 99);
    click.pos.x -= tree.layout().column_width;
    tree.handle(click);
    CHECK(opened == 7);
    press(tree, tree.layout().left);
    CHECK(tree.first_branch() == 3);
    tree.handle(key(ui::Key::left));  // the keys do the same
    CHECK(tree.first_branch() == 0);
    press(tree, tree.layout().left);
    CHECK(tree.first_branch() == 0);
    tree.handle(key(ui::Key::right));
    CHECK(tree.first_branch() == 3);
    // Another size of the window: the branches seen before are on the page, which is a whole one again.
    tree.set_canvas({1280, 540});
    CHECK(tree.layout().columns == 6);
    CHECK(tree.first_branch() == 0);
    press(tree, tree.layout().right);
    CHECK(tree.first_branch() == 6);
    tree.set_canvas({640, 480});
    CHECK(tree.first_branch() == 6);
    // The window gets its size after it was made: the branch in research is still in sight.
    ui::TechTreeScreen wider(nullptr, eight_branches(), Language::english, {});
    wider.set_canvas({854, 480});
    CHECK(wider.layout().columns == 4);
    CHECK(wider.first_branch() == 4);
}

TEST_CASE("technology tree: a turned page is not left scrolled past the lines of its branches (#2542)", "[ui][book]") {
    std::vector<ui::TreeBranch> branches(8);
    for (std::size_t b = 0; b < branches.size(); ++b) {
        const std::size_t lines = b < 3 ? 80 : 4;  // long ones on the first page, short ones behind
        branches[b].lines.assign(lines, {.kind = ui::TreeLineKind::open, .text = "Line"});
    }
    ui::TechTreeScreen tree(nullptr, std::move(branches), Language::english, {});
    REQUIRE(tree.layout().columns == 3);
    tree.handle(key(ui::Key::end));
    REQUIRE(tree.first_row() > 4);
    press(tree, tree.layout().right);
    CHECK(tree.first_branch() == 3);
    CHECK(tree.first_row() == 0);
    press(tree, tree.layout().left);
    CHECK(tree.first_row() == 0);
}

TEST_CASE("technology tree: with the option < and > move by one branch, and it can change in the open window (#2412)",
          "[ui][book]") {
    bool round = true;
    ui::TechTreeScreen tree(nullptr, eight_branches(), Language::english, {}, std::make_shared<bool>(false),
                            [&round] { return round; });
    CHECK(tree.first_branch() == 4);  // the branch in research in the middle
    press(tree, tree.layout().right);
    CHECK(tree.first_branch() == 5);
    press(tree, tree.layout().right);
    CHECK(tree.first_branch() == 5);  // the last three
    press(tree, tree.layout().left);
    CHECK(tree.first_branch() == 4);
    round = false;
    tree.handle(key(ui::Key::up));  // any event
    CHECK(tree.first_branch() == 3);
    press(tree, tree.layout().right);
    CHECK(tree.first_branch() == 6);
    round = true;
    tree.handle(key(ui::Key::up));
    CHECK(tree.first_branch() == 5);
}

TEST_CASE("technology tree with keys: the arrows stop at the ends and turn whole pages (#2412)", "[ui][book][mark]") {
    using ui::Key;
    for (const bool round : {false, true}) {
        CAPTURE(round);
        auto made = std::make_unique<ui::TechTreeScreen>(
            nullptr, eight_branches(), Language::english, [](std::size_t) { return ui::Transition::stay(); },
            std::make_shared<bool>(false), [round] { return round; });
        const auto& tree = *made;
        const auto branch = [&tree] { return tree.marked_name().value_or(-1) / 10'000; };
        test::KeyWalk walk(std::move(made));
        walk.press({Key::tab});
        REQUIRE(branch() == 5);
        walk.press({Key::right});
        CHECK(branch() == 6);
        CHECK(tree.first_branch() == (round ? 4 : 6));
        walk.press({Key::right});
        CHECK(branch() == 7);
        walk.press({Key::right});
        CHECK(branch() == (round ? 0 : 7));
        CHECK(tree.first_branch() == (round ? 0 : 6));
        if (!round) {
            walk.press({Key::left, Key::left});
            CHECK(branch() == 5);
            CHECK(tree.first_branch() == 3);
            walk.press({Key::left, Key::left, Key::left, Key::left, Key::left});
        }
        CHECK(branch() == 0);
        walk.press({Key::left});
        CHECK(branch() == (round ? 7 : 0));
    }
}

TEST_CASE(
    "encyclopedia and tree: the button to and fro stands in the middle, Back and Close at the same places (#2413)",
    "[ui][book][wide]") {
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{854, 480}, render::Size{1280, 540}}) {
        CAPTURE(canvas.w);
        const ui::EncyclopediaLayout book = ui::encyclopedia_layout(canvas);
        const ui::TreeLayout tree = ui::tree_layout(canvas, 8);
        CHECK(book.tree == tree.pages);
        CHECK(book.back == tree.back);
        CHECK(book.close == tree.close);
        CHECK(2 * tree.pages.x + tree.pages.w == canvas.w);
        // In a row with room between them, and the same room at both sides.
        const std::array row{tree.back, tree.left, tree.pages, tree.right, tree.close};
        CHECK(row.front().x >= 20);
        for (std::size_t b = 1; b < row.size(); ++b) {
            CHECK(row[b].x - (row[b - 1].x + row[b - 1].w) >= 14);  // two recesses of 6 pixels fit
        }
        CHECK(row.front().x + row.back().x + row.back().w == canvas.w);
        CHECK(row[1].x + row[3].x + row[3].w == canvas.w);
        CHECK(row[1].w < row[2].w / 2);
    }
}

TEST_CASE("technology tree: Back goes one step back and closes nothing else (#2413)", "[ui][book]") {
    const auto flag = std::make_shared<bool>(false);
    ui::TechTreeScreen tree(nullptr, std::vector<ui::TreeBranch>(8), Language::english, {}, flag);
    ui::InputEvent e;
    e.button = ui::MouseButton::left;
    e.pos = {tree.layout().back.x + 3, tree.layout().back.y + 3};
    e.type = ui::InputEvent::Type::mouse_down;
    CHECK(tree.handle(e).kind == Kind::stay);
    e.type = ui::InputEvent::Type::mouse_up;
    CHECK(tree.handle(e).kind == Kind::pop);
    CHECK_FALSE(*flag);
}

TEST_CASE("encyclopedia: the keys of the German umlauts type into the search", "[ui][book]") {
    ui::EncyclopediaScreen s(nullptr, book(), Language::german);
    ui::InputEvent e = key(ui::Key::other, static_cast<char>(0xFC));
    s.handle(e);
    e.shift = true;
    e.character = static_cast<char>(0xE4);
    s.handle(e);
    CHECK(s.query() == "üÄ");
    s.handle(key(ui::Key::backspace));
    CHECK(s.query() == "ü");  // a whole letter goes
}

TEST_CASE("width change: the encyclopedia and the technology tree", "[ui][wide]") {
    test::check_width_change(
        [] { return std::make_unique<ui::EncyclopediaScreen>(nullptr, book(), Language::english); });
    test::check_width_change([] {
        return std::make_unique<ui::TechTreeScreen>(nullptr, std::vector<ui::TreeBranch>(8), Language::english,
                                                    std::function<ui::Transition(std::size_t)>{});
    });
}

TEST_CASE("tall encyclopedia and tree: more rows show more lines, all parts stay inside (#505)", "[ui][book][tall]") {
    const auto today = ui::encyclopedia_layout({960, 480});
    const auto tree = ui::tree_layout({960, 480}, 8);
    for (std::int32_t height = 480; height <= 720; ++height) {
        CAPTURE(height);
        const std::int32_t down = height - 480;
        const auto l = ui::encyclopedia_layout({960, height});
        REQUIRE(l.panel.rect().y + l.panel.rect().h == today.panel.rect().y + today.panel.rect().h + down);
        REQUIRE(l.back.y == today.back.y + down);
        REQUIRE(l.list_rows >= today.list_rows + static_cast<std::size_t>(down / ui::kBookRow));
        REQUIRE(l.page_rows >= today.page_rows + static_cast<std::size_t>(down / ui::kBookLine));
        REQUIRE(l.list.y + l.list.h <= l.back.y);
        REQUIRE(l.page.y + l.page.h <= l.back.y);
        REQUIRE(l.page_bar.h == l.page.h);
        const auto t = ui::tree_layout({960, height}, 8);
        REQUIRE(t.close.y == tree.close.y + down);
        REQUIRE(t.legend.y == tree.legend.y + down);
        REQUIRE(t.rows >= tree.rows + static_cast<std::size_t>(down / ui::kTreeLine));
        REQUIRE(t.body.y + t.body.h <= t.legend.y);
        REQUIRE(t.bar.h == t.body.h);
    }
}

TEST_CASE("height change: the encyclopedia and the technology tree", "[ui][tall]") {
    test::check_height_change(
        [] { return std::make_unique<ui::EncyclopediaScreen>(nullptr, book(), Language::english); }, ui::kBookLargest);
    test::check_height_change(
        [] {
            return std::make_unique<ui::TechTreeScreen>(nullptr, std::vector<ui::TreeBranch>(8), Language::english,
                                                        std::function<ui::Transition(std::size_t)>{});
        },
        ui::kTreeLargest);
}

// F10 over the open window: its own words are read anew at each look, what the app has written is made again (#1296).
TEST_CASE("live language: an open window follows another choice of the player", "[ui][book][language]") {
    struct Back {  // the other tests expect English
        ~Back() { ui::set_access_look({}, Language::english); }
    } back;
    ui::set_access_look({}, Language::english);
    const auto of = [](const ui::LiveLanguage& l) { return static_cast<Language>(l); };
    const ui::LiveLanguage english{Language::english};
    const ui::LiveLanguage german{Language::german};  // opened so, whatever the program speaks
    CHECK(of(english) == Language::english);
    CHECK(of(german) == Language::german);

    const auto book_in = [](std::string_view one, std::string_view two) {
        auto book = std::make_shared<ui::Book>();
        for (const std::string_view name : {one, two}) {
            book->pages.push_back({.area = ui::BookArea::technologies,
                                   .name = std::string{name},
                                   .key = std::string{name},
                                   .text = "Text"});
        }
        return std::shared_ptr<const ui::Book>{std::move(book)};
    };
    ui::EncyclopediaScreen window(nullptr, book_in("Alpha", "Zulu"), Language::english, 1);
    window.set_book_source([&] { return book_in("Zeta", "Anton"); });  // the other way round in the list
    ui::TechTreeScreen tree(nullptr, std::vector<ui::TreeBranch>(8), Language::english, {});
    tree.set_branch_source([] {
        std::vector<ui::TreeBranch> out(8);
        out[0].heading = "Zweig";
        return out;
    });
    ui::InputEvent move;
    move.type = ui::InputEvent::Type::mouse_move;
    (void)window.handle(move);
    (void)tree.handle(move);
    CHECK(window.book().pages[1].name == "Zulu");
    CHECK(window.shown() == std::vector<std::size_t>{0, 1});
    CHECK(tree.branches()[0].heading.empty());

    ui::set_access_look({}, Language::german);
    CHECK(of(english) == Language::german);
    CHECK(of(german) == Language::german);
    CHECK(of(ui::LiveLanguage{Language::german}) == Language::german);
    (void)window.handle(move);
    (void)tree.handle(move);
    CHECK(window.page() == 1);
    CHECK(window.book().pages[1].name == "Anton");
    CHECK(window.shown() == std::vector<std::size_t>{1, 0});
    CHECK(tree.branches()[0].heading == "Zweig");

    ui::set_access_look({}, Language::english);
    CHECK(of(english) == Language::english);
}

TEST_CASE("encyclopedia: the search is a text field; Left goes back only while it is empty (#1459)",
          "[ui][encyclopedia][text-edit]") {
    test::FieldStack f(false);
    auto& s = f.open<ui::EncyclopediaScreen>(nullptr, book(), Language::english, 0);
    f.type("ac");
    f.key(ui::Key::left);
    f.type("b");
    CHECK(s.query() == "abc");
    CHECK(f.stack.size() == 1);
    f.ctrl('a');
    f.ctrl('x');
    CHECK(s.query().empty());
    CHECK(f.clipboard == "abc");
}

TEST_CASE("lost press: encyclopedia and the tree of technologies (#1507)", "[ui][lost-press]") {
    auto many = std::make_shared<ui::Book>();
    for (int i = 0; i < 60; ++i) {
        many->pages.push_back({.area = Area::technologies, .name = "Page " + std::to_string(i), .key = "x"});
    }
    lost_press::check<ui::EncyclopediaScreen>(
        [&] { return std::make_unique<ui::EncyclopediaScreen>(nullptr, many, Language::english); });
    std::vector<ui::TreeBranch> branches(8);
    for (ui::TreeBranch& branch : branches) {
        branch.lines.resize(60);
    }
    int acts = 0;
    lost_press::check<ui::TechTreeScreen>(
        [&] {
            return std::make_unique<ui::TechTreeScreen>(nullptr, branches, Language::english, [&acts](std::size_t) {
                ++acts;
                return ui::Transition::stay();
            });
        },
        {.acts = [&acts] { return acts; }});
}

TEST_CASE("technology tree with keys: every line with a page, the buttons (#1970)", "[ui][book][mark]") {
    using ui::Key;
    std::vector<ui::TreeBranch> branches(8);
    std::size_t pages = 0;
    for (ui::TreeBranch& b : branches) {
        for (std::size_t i = 0; i < 50; ++i) {
            const bool field = i % 5 == 0;  // no page
            b.lines.push_back({.kind = field ? ui::TreeLineKind::field : ui::TreeLineKind::open, .text = "Line"});
            if (!field) {
                b.lines.back().page = pages++;
            }
        }
    }
    std::size_t opened = 9999;
    auto made = std::make_unique<ui::TechTreeScreen>(
        nullptr, branches, Language::english,
        [&](std::size_t n) {
            opened = n;
            return ui::Transition::stay();
        },
        std::make_shared<bool>(false), [] { return true; });  // round the ends
    const auto& tree = *made;
    test::KeyWalk walk(std::move(made));
    // The buttons alone have the light of metal (#2546).
    const ui::MarkFields fields = tree.mark_fields();
    CHECK(fields.light == ui::MarkLight::green);
    REQUIRE(fields.areas.size() == 2);
    CHECK(fields.parts.size() == fields.places.size() - fields.areas[1].begin);
    for (const ui::LitPart& part : fields.parts) {
        CHECK(part.place >= fields.areas[1].begin);
        CHECK(part.area == fields.places.at(part.place));
        CHECK(part.light == ui::MarkLight::metal);
    }
    walk.press({Key::tab, Key::enter});
    CHECK(opened == 0);
    std::vector<bool> seen(pages);
    for (std::size_t b = 0; b < branches.size(); ++b) {
        for (std::size_t n = 0; n < 40; ++n) {
            const auto name = static_cast<std::size_t>(tree.marked_name().value_or(0));
            const auto page = branches.at(name / 10'000).lines.at(name % 10'000).page;
            REQUIRE(page);
            seen.at(*page) = true;
            CHECK(walk.stack.marked_place()->h == ui::kTreeLine);
            walk.press({Key::down});
        }
        walk.press({Key::right});
    }
    CHECK(std::ranges::count(seen, false) == 0);
    CHECK(tree.first_branch() == 0);  // round the end
    walk.press({Key::end, Key::enter});
    CHECK(opened == 39);
    // > stays lit at the end of the tree, and nothing else happens there.
    walk.to_area(1);
    walk.press({Key::right, Key::right, Key::right});  // from Back over < and Pages
    for (int n = 0; n < 12; ++n) {
        walk.press_quickly(Key::enter);
    }
    CHECK(tree.first_branch() == 5);
    CHECK(opened == 39);
    CHECK(walk.area() == 1);
    walk.press({Key::escape});
    CHECK(walk.stack.finished());
}
