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
