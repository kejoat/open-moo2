// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The windows of the notes on the map (#304): the editor and the list. No game data.
#include "openmoo2/ui/note_screens.hpp"

#include <catch2/catch_test_macros.hpp>

#include "field_stack.hpp"
#include "lost_press.hpp"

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

// ---- the text of a note (#1459) ----------------------------------------------------------------------------------

namespace {
// Every letter 6 pixels wide, 7 with its gap.
std::shared_ptr<const ui::MetalArt> letters() {
    auto fonts = std::make_shared<render::FontSet>();
    for (render::FontFace& face : fonts->faces) {
        face.height = 7;
        face.hspace = 1;
        face.advance.fill(6);
    }
    auto art = std::make_shared<ui::MetalArt>();
    art->fonts = std::move(fonts);
    return art;
}
}  // namespace

TEST_CASE("note editor: several lines, Up and Down go through them, Tab chooses the sign", "[ui][notes][text-edit]") {
    std::optional<MapNote> kept;
    test::FieldStack f(false);
    auto& note = f.open<ui::NoteEditScreen>(letters(), Language::english, "Alnor", MapNote{.star = 3}, false,
                                            [&](std::optional<MapNote> n) { kept = std::move(n); });
    f.type("one?");
    f.key(ui::Key::up);  // one line: the sign, as before
    CHECK(note.note().sign == NoteSign::avoid);
    f.key(ui::Key::enter, true);
    f.type("two");
    f.key(ui::Key::up);
    CHECK(note.note().sign == NoteSign::avoid);
    f.type("X");
    CHECK(note.note().text == "oneX?\ntwo");
    f.key(ui::Key::end);
    f.type("!");
    f.key(ui::Key::down, true);
    f.key(ui::Key::del);
    CHECK(note.note().text == "oneX?!");
    f.key(ui::Key::tab);
    CHECK(note.note().sign == NoteSign::own);
    f.key(ui::Key::tab, true);
    CHECK(note.note().sign == NoteSign::avoid);
    f.clipboard = "\nä\n";
    f.key(ui::Key::end);
    f.ctrl('v');
    f.key(ui::Key::enter);
    REQUIRE(kept);
    CHECK(kept->text == "oneX?!\nä\n");
    CHECK(f.stack.finished());
}

// Shift + Enter is a sign of the text: it does not wait as Enter does, which presses a button (#1420).
TEST_CASE("note editor: empty lines are typed as fast as letters", "[ui][notes][text-edit][mark]") {
    bool stored = false;
    test::FieldStack f(false);
    auto& note = f.open<ui::NoteEditScreen>(letters(), Language::english, "Alnor", MapNote{.star = 3}, false,
                                            [&](std::optional<MapNote>) { stored = true; });
    f.type("a");
    f.key(ui::Key::enter, true);
    f.key(ui::Key::enter, true);
    f.type("b");
    CHECK(note.note().text == "a\n\nb");
    CHECK_FALSE(stored);
}

TEST_CASE("note editor: Delete takes letters, and the note only when there never was one", "[ui][notes][text-edit]") {
    int erased = 0;
    test::FieldStack f(false);
    auto& note = f.open<ui::NoteEditScreen>(letters(), Language::english, "Alnor", MapNote{.star = 3, .text = "ab"},
                                            true, [&](const std::optional<MapNote>& n) { erased += n ? 0 : 1; });
    f.key(ui::Key::del);  // the cursor stands behind the last letter
    f.key(ui::Key::home);
    for (int i = 0; i < 9; ++i) {  // held down
        f.key(ui::Key::del, false, false, i > 0);
    }
    CHECK(note.note().text.empty());
    CHECK(erased == 0);
    f.key(ui::Key::del);  // let go and pressed again
    CHECK(erased == 1);
}

TEST_CASE("note editor: a long text scrolls with the cursor, and the mouse finds its letters",
          "[ui][notes][text-edit]") {
    test::FieldStack f(false);
    auto& note = f.open<ui::NoteEditScreen>(letters(), Language::english, "Alnor", MapNote{.star = 3}, false,
                                            ui::NoteEditScreen::Done{});
    f.clipboard = "a\nb\nc\nd\ne\nfgh";
    f.ctrl('v');
    // The text's first line: behind the five signs and the star's name.
    const render::Point first{ui::kNotePanel.at.x + 97,
                              ui::note_sign_rect(kNoteSignCount - 1).y + 2 * ui::note_sign_rect(0).h + 5};
    f.click(first);  // four lines are seen, the last one is the sixth
    f.type("X");
    CHECK(note.note().text == "a\nb\nXc\nd\ne\nfgh");
    f.key(ui::Key::home, false, true);
    f.click(first);
    f.drag({first.x, first.y}, middle(ui::note_button_rect(2)));  // marks to the last line that is seen; no CANCEL
    CHECK_FALSE(f.stack.finished());
    f.key(ui::Key::del);
    CHECK(note.note().text.size() < 13);
}

TEST_CASE("note editor: a word longer than a line, and a marking that lost its release", "[ui][notes][text-edit]") {
    test::FieldStack f(false);
    auto& note = f.open<ui::NoteEditScreen>(letters(), Language::english, "Alnor", MapNote{.star = 3}, false,
                                            ui::NoteEditScreen::Done{});
    f.clipboard = std::string(200, 'a');
    f.ctrl('v');
    f.key(ui::Key::home, false, true);
    f.key(ui::Key::end);
    f.type("1");  // before the last sign of the first line
    const std::size_t line = note.note().text.find('1') + 1;
    REQUIRE(line > 20);
    REQUIRE(line < 100);
    f.key(ui::Key::backspace);
    // Up from the end of the second line stays in the first one, at its end.
    f.key(ui::Key::down);
    f.key(ui::Key::end);
    f.key(ui::Key::up);
    f.type("2");
    CHECK(note.note().text.find('2') + 1 == line);
    f.key(ui::Key::backspace);
    // A click behind the first line belongs to it, too.
    const render::Point first{ui::kNotePanel.at.x + 97,
                              ui::note_sign_rect(kNoteSignCount - 1).y + 2 * ui::note_sign_rect(0).h + 5};
    f.click({ui::kNotePanel.rect().x + ui::kNotePanel.rect().w - 34, first.y});
    f.type("3");
    CHECK(note.note().text.find('3') + 1 == line);
    f.key(ui::Key::backspace);
    f.lose_release(first, {first.x + 70, first.y});
    f.type("x");
    CHECK(note.note().text == "x" + std::string(200, 'a'));
}

TEST_CASE("lost press: notes (#1507)", "[ui][lost-press]") {
    int acts = 0;
    const lost_press::More more{.acts = [&acts] { return acts; }};
    lost_press::check<ui::NoteEditScreen>(
        [&] {
            return std::make_unique<ui::NoteEditScreen>(nullptr, Language::english, "Alnor",
                                                        MapNote{.star = 3, .text = "some words"}, true,
                                                        [&acts](const std::optional<MapNote>&) { ++acts; });
        },
        more);
    const auto act = [&acts](std::uint16_t) {
        ++acts;
        return ui::Transition::stay();
    };
    lost_press::check<ui::NotesScreen>(
        [&] {
            return std::make_unique<ui::NotesScreen>(
                nullptr, Language::english, LongList::made(60),
                ui::NotesScreen::Hooks{.go = act,
                                       .edit = act,
                                       .add = [&act] { return act(0); },
                                       .erase =
                                           [&act](std::uint16_t s) {
                                               (void)act(s);
                                               return std::vector<ui::NotesScreen::Row>{};
                                           },
                                       .rows = [] { return LongList::made(60); }});
        },
        more);
}

TEST_CASE("note marks: a row and a column of black lie between every letter and its frame (#1893)", "[ui][notes]") {
    formats::Vga6Palette palette{};
    for (std::size_t i = 0; i < palette.size(); ++i) {
        palette[i] = {static_cast<std::uint8_t>(i % 64), static_cast<std::uint8_t>(i / 4),
                      static_cast<std::uint8_t>((i * 7) % 64)};
    }
    for (const Language language : {Language::english, Language::german}) {
        for (std::size_t sign = 0; sign < kNoteSignCount; ++sign) {
            CAPTURE(static_cast<int>(language), sign);
            ui::Surface surface;
            surface.set_palette(palette);
            surface.fill(0);
            ui::NativePainter painter(surface, palette, nullptr);
            ui::draw_note_mark(painter, {20, 30}, static_cast<NoteSign>(sign), language);
            int letter = 0;
            for (std::int32_t y = 0; y < ui::kNoteMarkSize.h; ++y) {
                for (std::int32_t x = 0; x < ui::kNoteMarkSize.w; ++x) {
                    const bool lit = surface.pixels().at({20 + x, 30 + y}) != 0;
                    const std::int32_t from_edge =
                        std::min({x, y, ui::kNoteMarkSize.w - 1 - x, ui::kNoteMarkSize.h - 1 - y});
                    if (from_edge == 0) {
                        CHECK(lit);  // the frame
                    } else if (from_edge == 1) {
                        CHECK_FALSE(lit);
                    } else {
                        letter += lit ? 1 : 0;
                    }
                }
            }
            CHECK(letter >= 9);
        }
    }
}
