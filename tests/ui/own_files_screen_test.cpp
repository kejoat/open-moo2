// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The window "Own files" (#2979, #2980) without the player's data: where its parts stand, keys and mouse, larger
// letters, and that it changes its language while it is open.
#include "openmoo2/ui/own_files_screen.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "lost_press.hpp"
#include "openmoo2/ui/access.hpp"

using namespace openmoo2;
using namespace openmoo2::ui;
using RowKind = OwnFileRow::Kind;

namespace {

InputEvent key(Key k, char c = '\0') {
    InputEvent e;
    e.type = InputEvent::Type::key_down;
    e.key = k;
    e.character = c;
    return e;
}
InputEvent mouse(InputEvent::Type type, render::Rect at, MouseButton button = MouseButton::left) {
    InputEvent e;
    e.type = type;
    e.pos = {at.x + at.w / 2, at.y + at.h / 2};
    e.button = button;
    return e;
}

// Two groups of `each` lines behind their headings; `looks` counts the looks at the folders.
struct Window {
    int looks = 0;
    int asked = 0;
    std::size_t each = 30;
    std::unique_ptr<OwnFilesScreen> screen;
    explicit Window(std::size_t lines = 30) : each(lines) {
        screen = std::make_unique<OwnFilesScreen>(nullptr, OwnFilesPage::sounds, Language::english,
                                                  [this](OwnFilesPage page, bool again) {
                                                      ++asked;
                                                      looks += again ? 1 : 0;
                                                      return list(page);
                                                  });
    }
    [[nodiscard]] OwnFileList list(OwnFilesPage page) const {
        OwnFileList out{.sum = page == OwnFilesPage::sounds ? "sounds" : "pictures", .folder = "folder"};
        for (const RowKind kind : {RowKind::used, RowKind::game}) {
            out.rows.push_back({.kind = RowKind::heading, .title = "group"});
            for (std::size_t i = 0; i < each; ++i) {
                out.rows.push_back({.kind = kind, .title = std::format("line {}", i), .text = "text"});
            }
        }
        return out;
    }
    Transition click(std::size_t button) {
        const render::Rect at = screen->layout().buttons.at(button);
        (void)screen->handle(mouse(InputEvent::Type::mouse_down, at));
        return screen->handle(mouse(InputEvent::Type::mouse_up, at));
    }
};

// The program's look and language, back at the end.
struct Look {
    explicit Look(AccessSettings look, Language language = Language::english) { set_access_look(look, language); }
    ~Look() { set_access_look({}, Language::english); }
    Look(const Look&) = delete;
    Look& operator=(const Look&) = delete;
};

}  // namespace

TEST_CASE("own files: the parts stand in order inside the window at every size, also with larger letters",
          "[ui][ownlist]") {
    for (const bool large : {false, true}) {
        for (const render::Size canvas : {render::Size{640, 480}, {960, 720}, {1280, 540}, {1720, 720}}) {
            CAPTURE(canvas.w, canvas.h, large);
            const OwnFilesLayout l = own_files_layout(canvas, large);
            const render::Rect panel = l.panel.rect(), field = l.panel.list();
            CHECK(panel.x >= 8);
            CHECK(panel.x + panel.w <= canvas.w - 8);
            CHECK(panel.y >= 4);
            CHECK(panel.y + panel.h <= canvas.h - 4);
            // From top to bottom, each with room before the next one.
            CHECK(l.sum.y >= field.y + 6);
            CHECK(l.upper_rule >= l.sum.y + 12);
            CHECK(l.rows.y >= l.upper_rule + 3 + 6);
            CHECK(l.lower_rule >= l.rows.y + l.rows.h + 6);
            CHECK(l.folder.y >= l.lower_rule + 3 + 6);
            CHECK(l.text.y >= l.folder.y + l.text_pitch);
            CHECK(l.text.y + l.text.h <= field.y + field.h - 6);
            // Each area holds its lines whole.
            CHECK(l.text.h >= static_cast<std::int32_t>(l.text_lines) * l.text_pitch);
            CHECK(l.rows.h >= static_cast<std::int32_t>(l.visible) * l.pitch);
            CHECK(l.visible >= (large ? 9U : 12U));
            // The same distance at both sides, and the bar beside the lines.
            CHECK(l.text.x - field.x == field.x + field.w - (l.text.x + l.text.w));
            CHECK(l.rows.x == l.text.x);
            CHECK(l.bar.x >= l.rows.x + l.rows.w + 6);
            CHECK(l.bar.x + l.bar.w < field.x + field.w);
            CHECK(l.bar.h == l.rows.h);
            REQUIRE(l.buttons.size() == kOwnFilesButtons);
            for (std::size_t b = 0; b < l.buttons.size(); ++b) {
                CHECK(l.buttons[b].x >= panel.x);
                CHECK(l.buttons[b].x + l.buttons[b].w <= panel.x + panel.w);
                CHECK((b == 0 || l.buttons[b].x >= l.buttons[b - 1].x + l.buttons[b - 1].w + 8));
            }
        }
    }
}

TEST_CASE("own files: everything works with the keyboard alone, headings are passed over", "[ui][ownlist]") {
    Window w(30);
    OwnFilesScreen& s = *w.screen;
    const auto heading = [&s] { return s.list().rows[s.chosen().value()].kind == RowKind::heading; };
    const auto seen = [&s] {
        return *s.chosen() >= s.scroller().first() && *s.chosen() < s.scroller().first() + s.scroller().visible();
    };
    CHECK(s.chosen() == 1U);
    CHECK(s.scroller().first() == 0);  // its heading is seen with it
    (void)s.handle(key(Key::up));
    CHECK(s.chosen() == 1U);
    for (int i = 0; i < 30; ++i) {
        (void)s.handle(key(Key::down));
        CHECK_FALSE(heading());
        CHECK(seen());
    }
    CHECK(s.chosen() == 32U);  // over the second heading
    (void)s.handle(key(Key::up));
    CHECK(s.chosen() == 30U);
    for (const auto& [k, at] : {std::pair{Key::end, 61U}, {Key::down, 61U}, {Key::home, 1U}}) {
        (void)s.handle(key(k));
        CHECK(s.chosen() == at);
        CHECK(seen());
    }
    for (const Key k : {Key::page_down, Key::page_down, Key::space, Key::page_up, Key::page_up, Key::page_up}) {
        (void)s.handle(key(k));
        CHECK_FALSE(heading());
        CHECK(seen());
    }
    CHECK(s.mark_fields().chosen.has_value());
    CHECK(w.looks == 1);
    (void)s.handle(key(Key::tab));
    CHECK(s.page() == OwnFilesPage::pictures);
    CHECK(s.list().sum == "pictures");
    CHECK(s.chosen() == 1U);
    (void)s.handle(key(Key::down));
    (void)s.handle(key(Key::character, 'l'));
    CHECK(w.looks == 3);
    CHECK(s.chosen() == 2U);                                          // the place in the list stays
    CHECK(s.handle(key(Key::enter)).kind == Transition::Kind::stay);  // no text is cut
    CHECK(s.handle(key(Key::escape)).kind == Transition::Kind::pop);
}

TEST_CASE("own files: buttons, lines and a right click with the mouse", "[ui][ownlist]") {
    Window w(30);
    OwnFilesScreen& s = *w.screen;
    const OwnFilesLayout& l = s.layout();
    (void)s.handle(mouse(InputEvent::Type::mouse_down, l.row(4)));
    CHECK(s.chosen() == 4U);
    (void)s.handle(mouse(InputEvent::Type::mouse_down, l.row(0)));  // a heading
    CHECK(s.chosen() == 4U);
    CHECK(s.click_sound({l.row(0).x + 9, l.row(0).y + 9}) == ClickSound::none);
    CHECK(s.click_sound({l.row(4).x + 9, l.row(4).y + 9}) == ClickSound::field);
    CHECK(w.click(0).kind == Transition::Kind::stay);
    CHECK(s.page() == OwnFilesPage::pictures);
    CHECK(w.click(1).kind == Transition::Kind::stay);
    CHECK(w.looks == 3);
    CHECK(w.click(2).kind == Transition::Kind::pop);
    CHECK(s.handle(mouse(InputEvent::Type::mouse_down, l.row(3), MouseButton::right)).kind == Transition::Kind::pop);
}

TEST_CASE("own files: larger letters and another language are followed while it is open", "[ui][ownlist]") {
    Window w(30);
    OwnFilesScreen& s = *w.screen;
    (void)s.handle(key(Key::end));
    const std::size_t lines = s.layout().visible;
    REQUIRE(w.asked == 1);
    const Look look({.large_boxes = true}, Language::german);
    (void)s.handle(key(Key::up));
    CHECK(s.layout().visible < lines);
    CHECK(s.layout().pitch > kMetalRowPitch);
    CHECK(s.chosen() == 60U);
    CHECK(s.scroller().first() + s.scroller().visible() > 60U);
    CHECK(w.asked == 2);  // the words anew
    CHECK(w.looks == 1);  // without another look at the folders
}

TEST_CASE("own files: an empty list does nothing", "[ui][ownlist]") {
    OwnFilesScreen s(nullptr, OwnFilesPage::sounds, Language::english, {});
    CHECK_FALSE(s.chosen());
    for (const Key k : {Key::up, Key::down, Key::home, Key::end, Key::page_up, Key::page_down, Key::enter, Key::tab}) {
        CHECK(s.handle(key(k)).kind == Transition::Kind::stay);
    }
}

TEST_CASE("lost press: window of the own files (#1507)", "[ui][lost-press]") {
    lost_press::check<OwnFilesScreen>([] {
        return std::make_unique<OwnFilesScreen>(nullptr, OwnFilesPage::sounds, Language::english,
                                                [](OwnFilesPage, bool) {
                                                    OwnFileList out;
                                                    for (int i = 0; i < 60; ++i) {
                                                        out.rows.push_back({.title = "line"});
                                                    }
                                                    return out;
                                                });
    });
}
