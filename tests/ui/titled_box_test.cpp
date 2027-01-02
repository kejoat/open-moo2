// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Long texts in boxes with a title (#620): cut where the box breaks its lines; what follows a box. Made-up fonts.
#include "openmoo2/ui/titled_box.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <vector>

#include "key_walk.hpp"
#include "openmoo2/render/paragraph.hpp"

using namespace openmoo2;

namespace {

// Every letter is 4 wide with 1 between, the space 3: 339 pixels hold about 67 letters.
render::FontSet test_fonts() {
    render::FontSet set;
    for (render::FontFace& face : set.faces) {
        face.height = 13;
        face.hspace = 1;
        face.vspace = 2;
        for (int c = 'A'; c <= 'Z'; ++c) {
            face.advance[static_cast<std::size_t>(c)] = 4;
        }
        face.advance['-'] = 4;
        face.advance[' '] = 3;
    }
    return set;
}

ui::InputEvent enter() {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::enter;
    return e;
}

}  // namespace

TEST_CASE("titled box: every page of a message says who speaks (#2879)", "[ui][box]") {
    const render::FontSet fonts = test_fonts();
    CHECK(ui::spoken_box_pages(fonts, "WHO: A", "WHO") == std::vector<std::string>{"WHO: A"});
    CHECK(ui::spoken_box_pages(fonts, "WHO: A\n---\nB\n---\nC", "WHO") ==
          std::vector<std::string>{"WHO: A", "WHO:\nB", "WHO:\nC"});
    CHECK(ui::spoken_box_pages(fonts, "A\n---\nB", "") == std::vector<std::string>{"A", "B"});
    // Line breaks turn the page, too. With a name of several lines every page still fits its box.
    std::string name, lines;
    for (int i = 0; i < 40; ++i) {
        name += i == 0 ? "NAME" : " NAME";
        lines += "\nLINE";
    }
    const std::vector<std::string> pages = ui::spoken_box_pages(fonts, name + ": A" + lines, name);
    CHECK(pages.size() > 2);
    std::size_t found = 0;
    for (const std::string& page : pages) {
        CHECK(page.starts_with(&page == &pages.front() ? "NAME" : name + ":\n"));
        CHECK(ui::titled_box_pages(fonts, page).size() == 1);
        for (std::size_t at = page.find("LINE"); at != std::string::npos; at = page.find("LINE", at + 1)) {
            ++found;
        }
    }
    CHECK(found == 40);
}

TEST_CASE("titled box: a long text goes on in the next box, nothing is lost", "[ui][box]") {
    const render::FontSet fonts = test_fonts();
    CHECK(ui::titled_box_pages(fonts, "") == std::vector<std::string>{""});
    CHECK(ui::titled_box_pages(fonts, "ONE\nTWO") == std::vector<std::string>{"ONE\nTWO"});
    CHECK(ui::titled_box_pages(fonts, "ONE\n---\nTWO") == std::vector<std::string>{"ONE", "TWO"});
    CHECK(ui::titled_box_pages(fonts, "---\nONE\n---") == std::vector<std::string>{"ONE"});
    CHECK(ui::titled_box_pages(fonts, "A\nB\nC", 2) == std::vector<std::string>{"A\nB", "C"});

    std::string words;
    for (int i = 0; i < 600; ++i) {
        words += i == 0 ? "WORD" : " WORD";
    }
    const std::vector<std::string> pages = ui::titled_box_pages(fonts, words, 5);
    CHECK(pages.size() > 5);
    std::ptrdiff_t letters = 0;
    render::ParagraphStyle style;
    style.font = ui::kNoticeFont;
    for (const std::string& page : pages) {
        CHECK(std::ranges::count(page, '\n') <= 4);
        // The box breaks the piece where it was cut, so it has no more lines than allowed.
        CHECK(render::layout_paragraph(fonts, style, page, ui::kNoticeTextWidth).lines.size() <= 5);
        letters += std::ranges::count(page, 'W');
    }
    CHECK(letters == 600);
}

TEST_CASE("titled box: what follows it may be another box or a new start", "[ui][box]") {
    const auto box = [] { return std::make_unique<ui::TitledBoxScreen>(nullptr, nullptr, "T", "X"); };
    const auto first = box();
    CHECK(first->handle(enter()).kind == ui::Transition::Kind::pop);
    first->set_follow_up([&] { return ui::Transition::push(box()); });
    CHECK(first->handle(enter()).kind == ui::Transition::Kind::replace);
    first->set_follow_up([&] { return ui::Transition::restart(box()); });
    CHECK(first->handle(enter()).kind == ui::Transition::Kind::restart);
    first->set_follow_up([] { return ui::Transition::stay(); });
    CHECK(first->handle(enter()).kind == ui::Transition::Kind::pop);
}

TEST_CASE("titled box: the second click of a double click does not close the next box unread (#2864)", "[ui][box]") {
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    ui::TitledBoxScreen box(nullptr, nullptr, "T", "X");
    CHECK(box.handle(click).kind == ui::Transition::Kind::pop);  // a box of the game itself takes it at once
    box.rest_clicks();
    int ticks = 0;
    for (; box.handle(click).kind == ui::Transition::Kind::stay && ticks < 60; ++ticks) {
        (void)box.tick();
    }
    CHECK(ticks == ui::kMarkRestTicks);  // as long as a key rests
    CHECK(box.handle(click).kind == ui::Transition::Kind::pop);
    box.rest_clicks();
    CHECK(box.handle(enter()).kind == ui::Transition::Kind::pop);  // keys have a rest of their own in the stack
}

TEST_CASE("titled box: optional details by key or mouse, Escape skips the remaining pages", "[ui][box]") {
    ui::TitledBoxScreen box(nullptr, nullptr, "T", "X");
    int details = 0, left = 0, next = 0;
    box.set_details([&] {
        ++details;
        return ui::Transition::stay();
    });
    box.set_leave([&] {
        ++left;
        return ui::Transition::stay();
    });
    box.set_follow_up([&] {
        ++next;
        return ui::Transition::stay();
    });
    auto event = enter();
    event.key = ui::Key::character;
    event.character = 'd';
    (void)box.handle(event);
    event.type = ui::InputEvent::Type::mouse_down;
    event.button = ui::MouseButton::right;
    (void)box.handle(event);
    CHECK(details == 2);
    event = enter();
    event.key = ui::Key::escape;
    (void)box.handle(event);
    CHECK(left == 1);
    CHECK(next == 0);
    (void)box.handle(enter());
    CHECK(next == 1);
}

TEST_CASE("titled box: in Classic no letter closes it (#1560)", "[ui][box][classic]") {
    for (const bool classic : {true, false}) {
        test::KeyWalk walk(std::make_unique<ui::TitledBoxScreen>(nullptr, nullptr, "T", "X"), classic);
        walk.letter('x');
        CHECK(walk.stack.finished() == !classic);
        walk.press({ui::Key::escape});
        CHECK(walk.stack.finished());
    }
}

TEST_CASE("titled box: an author's title that is too wide ends in dots (#2001)", "[ui][box]") {
    render::FontSet fonts = test_fonts();
    for (render::FontFace& face : fonts.faces) {
        face.advance['.'] = 2;
    }
    CHECK(ui::fitting_box_title(fonts, "A SHORT TITLE") == "A SHORT TITLE");
    const std::string cut = ui::fitting_box_title(fonts, std::string(200, 'A'));
    CHECK(cut.ends_with("..."));
    CHECK(cut.size() < 100);
    CHECK(ui::fitting_box_title(fonts, cut) == cut);
}

TEST_CASE("titled box: no title of our own is wider than the text below it (#3037)", "[ui][box]") {
    render::FontSet fonts = test_fonts();
    for (render::FontFace& face : fonts.faces) {
        face.advance['.'] = 2;
    }
    // A letter and its gap are 5 wide at least: one word of more than 67 is cut, two of them have a line each.
    for (std::size_t letters = 1; letters <= 80; ++letters) {
        CAPTURE(letters);
        const std::string word(letters, 'A');
        const std::string shown = ui::fitting_box_title(fonts, word);
        CHECK(shown.size() * 5 <= static_cast<std::size_t>(ui::kNoticeTextWidth) + 10);
        CHECK((shown == word) == (letters <= 67));
        CHECK((ui::fitting_box_title(fonts, word + " " + word) == word + " " + word) == (letters <= 67));
    }
}
