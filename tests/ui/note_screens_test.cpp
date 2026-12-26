// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The windows of the notes on the map (#304): the editor and the list. No game data.
#include "openmoo2/ui/note_screens.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;
using Kind = ui::Transition::Kind;

namespace {

// Input events for the screen under test.
ui::InputEvent key(ui::Key k, char c = 0) {
    ui::InputEvent e;
    e.key = k;
    e.character = c;
    return e;
}
// Input events for the screen under test.
ui::InputEvent mouse(ui::InputEvent::Type type, render::Point p, ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = type;
    e.pos = p;
    e.button = button;
    return e;
}
// The middle of a rectangle.
render::Point middle(render::Rect r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}

}  // namespace

TEST_CASE("note editor: sign and text, Enter keeps, Escape and CANCEL do not", "[ui][notes]") {
    std::vector<std::optional<MapNote>> done;
    const auto keep = [&](std::optional<MapNote> n) { done.push_back(std::move(n)); };
    ui::NoteEditScreen screen(nullptr, Language::english, "Alnor", {.star = 3}, false, keep);
    screen.handle(key(ui::Key::up));  // from "note" to the sign before it
    screen.handle(key(ui::Key::character, 'h'));
    screen.handle(key(ui::Key::character, 'i'));
    screen.handle(key(ui::Key::del));  // nothing to delete yet
    CHECK(done.empty());
    CHECK(screen.handle(key(ui::Key::enter)).kind == Kind::pop);
    REQUIRE(done.size() == 1);
    CHECK(*done[0] == MapNote{.star = 3, .sign = NoteSign::avoid, .text = "hi"});
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, middle(ui::note_sign_rect(0))));
    CHECK(screen.note().sign == NoteSign::attack);
    CHECK(screen.handle(key(ui::Key::escape)).kind == Kind::pop);
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, middle(ui::note_button_rect(2))));
    CHECK(screen.handle(mouse(ui::InputEvent::Type::mouse_up, middle(ui::note_button_rect(2)))).kind == Kind::pop);
    CHECK(done.size() == 1);

    ui::NoteEditScreen old(nullptr, Language::german, "Alnor", {.star = 3}, true, keep);
    CHECK(old.handle(key(ui::Key::del)).kind == Kind::pop);
    REQUIRE(done.size() == 2);
    CHECK_FALSE(done[1].has_value());
}

TEST_CASE("note list: go, change, delete and the rows after the editor", "[ui][notes]") {
    std::vector<std::uint16_t> went;
    std::vector<std::uint16_t> changed;
    std::vector<ui::NotesScreen::Row> rows{{.note = {.star = 1}, .star = "A"}, {.note = {.star = 2}, .star = "B"}};
    ui::NotesScreen::Hooks hooks{
        .go =
            [&](std::uint16_t s) {
                went.push_back(s);
                return ui::Transition::stay();
            },
        .edit =
            [&](std::uint16_t s) {
                changed.push_back(s);
                return ui::Transition::stay();
            },
        .add = [] { return ui::Transition::stay(); },
        .erase =
            [&](std::uint16_t) {
                rows.pop_back();
                return rows;
            },
        .rows = [&] { return std::vector<ui::NotesScreen::Row>{}; },
    };
    ui::NotesScreen screen(nullptr, Language::english, rows, hooks);
    screen.handle(key(ui::Key::down));
    CHECK(screen.handle(key(ui::Key::enter)).kind == Kind::pop);  // the list closes for the star
    CHECK(went == std::vector<std::uint16_t>{2});
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, {ui::notes_row_rect(0).x + 40, ui::notes_row_rect(0).y + 3},
                        ui::MouseButton::right));
    CHECK(changed == std::vector<std::uint16_t>{1});
    screen.handle(key(ui::Key::del));
    CHECK(screen.rows().size() == 1);
    CHECK(screen.rows().size() == rows.size());
    screen.tick();  // back from the editor: the rows are read again
    CHECK(screen.rows().empty());
    CHECK(screen.handle(key(ui::Key::character, 'b')).kind == Kind::pop);
}

namespace {
// A list of `count` notes at the stars 100, 101 ... and what it asked for.
struct LongList {
    std::vector<ui::NotesScreen::Row> rows{};
    std::vector<std::uint16_t> erased{};
    int added = 0;
    ui::NotesScreen screen;
    explicit LongList(std::uint16_t count)
        : rows(made(count)),
          screen(nullptr, Language::english, rows,
                 {.go = [](std::uint16_t) { return ui::Transition::stay(); },
                  .edit = [](std::uint16_t) { return ui::Transition::stay(); },
                  .add =
                      [this] {
                          ++added;
                          return ui::Transition::stay();
                      },
                  .erase =
                      [this](std::uint16_t s) {
                          erased.push_back(s);
                          std::erase_if(rows, [s](const auto& r) { return r.note.star == s; });
                          return rows;
                      },
                  .rows = [this] { return rows; }}) {}
    static std::vector<ui::NotesScreen::Row> made(std::uint16_t count) {
        std::vector<ui::NotesScreen::Row> out;
        for (std::uint16_t i = 0; i < count; ++i) {
            out.push_back({.note = {.star = static_cast<std::uint16_t>(100 + i)}, .star = "S"});
        }
        return out;
    }
    // Whether the marked note is one of the rows that are seen.
    [[nodiscard]] bool seen() const {
        const std::size_t first = screen.scroller().first();
        return screen.focus() >= first && screen.focus() < first + ui::kNotesRowsVisible;
    }
};
}  // namespace

TEST_CASE("note list: after scrolling Del removes the note under the pointer, never an unseen one (#1346)",
          "[ui][notes]") {
    LongList f(40);
    f.screen.handle(mouse(ui::InputEvent::Type::mouse_move, middle(ui::notes_row_rect(2))));
    ui::InputEvent wheel = mouse(ui::InputEvent::Type::mouse_wheel, middle(ui::notes_row_rect(2)));
    wheel.wheel = -2;
    f.screen.handle(wheel);
    REQUIRE(f.screen.scroller().first() == 6);
    f.screen.handle(key(ui::Key::del));
    CHECK(f.erased == std::vector<std::uint16_t>{108});
    // The wheel beside the rows and a pulled bar: the mark stays in view.
    wheel.pos = {ui::kNotesPanel.rect().x + 5, ui::kNotesPanel.rect().y + 5};
    f.screen.handle(wheel);
    CHECK(f.seen());
    const render::Point thumb = middle(f.screen.scroller().thumb());
    f.screen.handle(mouse(ui::InputEvent::Type::mouse_down, thumb));
    f.screen.handle(mouse(ui::InputEvent::Type::mouse_move, {thumb.x, thumb.y + 400}));
    f.screen.handle(mouse(ui::InputEvent::Type::mouse_up, {thumb.x, thumb.y + 400}));
    REQUIRE(f.screen.scroller().first() == 39 - ui::kNotesRowsVisible);
    CHECK(f.seen());
}

TEST_CASE("note list: N makes a note, the paging keys move the mark (#1352)", "[ui][notes]") {
    LongList f(40);
    f.screen.handle(key(ui::Key::character, 'n'));
    CHECK(f.added == 1);
    f.screen.handle(key(ui::Key::page_down));
    CHECK(f.screen.focus() == ui::kNotesRowsVisible - 1);
    f.screen.handle(key(ui::Key::end));
    CHECK(f.screen.focus() == 39);
    CHECK(f.seen());
    f.screen.handle(key(ui::Key::page_up));
    CHECK(f.screen.focus() == 40 - ui::kNotesRowsVisible);
    f.screen.handle(key(ui::Key::home));
    CHECK(f.screen.focus() == 0);
    CHECK(f.seen());
    LongList none(0);
    for (const ui::Key k : {ui::Key::page_down, ui::Key::end, ui::Key::page_up, ui::Key::home, ui::Key::del}) {
        none.screen.handle(key(k));
    }
    CHECK(none.screen.focus() == 0);
    CHECK(none.erased.empty());
}
