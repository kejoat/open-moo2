// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The question before a save goes (#2973, #2976): only a clear YES is one. No game data needed.
#include "openmoo2/ui/delete_box.hpp"

#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <utility>

#include "key_walk.hpp"
#include "lost_press.hpp"
#include "openmoo2/ui/box_zoom.hpp"

using namespace openmoo2;
using namespace openmoo2::ui;

namespace {

std::unique_ptr<DeleteBoxScreen> make(int& deleted) {
    return std::make_unique<DeleteBoxScreen>(
        nullptr, DeleteQuestion{.question = "Delete?"},
        [&deleted] {
            ++deleted;
            return Transition::pop();
        },
        Language::english);
}

InputEvent key(Key k, char c = 0) {
    InputEvent e;
    e.type = InputEvent::Type::key_down;
    e.key = k;
    e.character = c;
    return e;
}

Transition click(DeleteBoxScreen& box, render::Point at, MouseButton button = MouseButton::left) {
    Transition down = box.handle(lost_press::mouse(InputEvent::Type::mouse_down, at, button));
    Transition up = box.handle(lost_press::mouse(InputEvent::Type::mouse_up, at, button));
    return down.kind != Transition::Kind::stay ? std::move(down) : std::move(up);
}

}  // namespace

TEST_CASE("delete box: a click on DELETE is the only YES of the mouse", "[ui][delete-box]") {
    int deleted = 0;
    const auto box = make(deleted);
    const render::Rect yes = box->button(true), no = box->button(false), all = box->panel().rect();
    CHECK(click(*box, {all.x + 40, all.y + 60}).kind == Transition::Kind::stay);  // on the window itself
    CHECK(click(*box, {no.x + 5, no.y + 5}).kind == Transition::Kind::pop);
    CHECK(click(*box, {all.x - 5, all.y + 5}).kind == Transition::Kind::pop);
    CHECK(click(*box, {yes.x + 5, yes.y + 5}, MouseButton::right).kind == Transition::Kind::pop);
    // Pressed on DELETE and let go beside it.
    box->handle(lost_press::mouse(InputEvent::Type::mouse_down, {yes.x + 5, yes.y + 5}, MouseButton::left));
    box->handle(lost_press::mouse(InputEvent::Type::mouse_up, {no.x + 5, no.y + 5}, MouseButton::left));
    CHECK(deleted == 0);
    CHECK(click(*box, {yes.x + 5, yes.y + 5}).kind == Transition::Kind::pop);
    CHECK(deleted == 1);
}

TEST_CASE("delete box: Enter is a NO until the player goes to DELETE, and no letter is a YES", "[ui][delete-box]") {
    int deleted = 0;
    {
        const auto box = make(deleted);
        for (const char c : {'y', 'd', 'l', 'j', 's'}) {
            CHECK(box->handle(key(Key::character, c)).kind == Transition::Kind::stay);
        }
        CHECK(box->handle(key(Key::del)).kind == Transition::Kind::stay);
        CHECK(box->handle(key(Key::escape)).kind == Transition::Kind::pop);
    }
    {
        test::KeyWalk walk(make(deleted));
        walk.press({Key::enter});  // the first one lights CANCEL at most
        if (!walk.stack.finished()) {
            walk.press({Key::enter});
        }
        CHECK(walk.stack.finished());
        CHECK(deleted == 0);
    }
    {
        test::KeyWalk walk(make(deleted));
        walk.press({Key::tab, Key::right, Key::enter});
        CHECK(deleted == 1);
        CHECK(walk.stack.finished());
    }
}

TEST_CASE("lost press: the question before a deletion (#1507)", "[ui][lost-press]") {
    int deleted = 0;
    lost_press::check<DeleteBoxScreen>([&deleted] { return make(deleted); }, {.acts = [&deleted] { return deleted; }});
}

TEST_CASE("delete box: it grows with \"Larger boxes\" as every question, the lists do not", "[ui][delete-box]") {
    int deleted = 0;
    CHECK(is_zoomable_box(make(deleted)->name()));
    CHECK_FALSE(is_zoomable_box("load-list"));
    CHECK_FALSE(is_zoomable_box("save-list"));
}
