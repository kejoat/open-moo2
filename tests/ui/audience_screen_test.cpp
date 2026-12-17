// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The audience scene without game data: the placeholders of the texts, the entrance and the loop, the menu selection
// and leaving (docs/re/diplomacy-audience.md). Data-gated comparison with captures: audience_screen_data_test.cpp.
#include "openmoo2/ui/audience_screen.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

namespace {

sim::AudienceView view() {
    sim::AudienceView v;
    v.leader = "Speaker";
    v.viewer_leader = "Viewer";
    v.enabled = {true, false, true, true, false, true, true, true};
    return v;
}

std::shared_ptr<const ui::AudienceArt> art() {
    return std::make_shared<ui::AudienceArt>();  // no pictures or fonts: the logic only
}

ui::InputEvent move_to(std::int32_t x, std::int32_t y) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_move;
    e.pos = {x, y};
    return e;
}

ui::InputEvent click_at(std::int32_t x, std::int32_t y) {
    ui::InputEvent e = move_to(x, y);
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = ui::MouseButton::left;
    return e;
}

void skip_entrance(ui::AudienceScreen& screen) {
    ui::InputEvent key;
    key.type = ui::InputEvent::Type::key_down;
    key.key = ui::Key::space;
    screen.handle(key);
    for (int i = 0; i < ui::AudienceScreen::kTicksPerFrame; ++i) {
        screen.tick();
    }
}

}  // namespace

TEST_CASE("audience scene: placeholders of the greeting", "[ui][audience]") {
    const sim::AudienceView v = view();
    CHECK(ui::fill_audience_text("Hi \x80 of the \x81s, I am \x83 of the \x82.\x8e", v, "Mrr", "Psi") ==
          "Hi Viewer of the Mrrs, I am Speaker of the Psi.");
    CHECK(ui::fill_audience_text("\x86 title", v, "Mrr", "Psi") == "Psi title");
}

TEST_CASE("audience scene: the entrance runs once, then the hologram loops", "[ui][audience]") {
    ui::AudienceScreen screen(view(), art());
    CHECK(screen.state().frame == 0);
    for (int tick = 0; tick < 3 * ui::AudienceScreen::kTicksPerFrame; ++tick) {
        screen.tick();
    }
    CHECK(screen.state().frame == 3);
    for (int tick = 0; tick < 40 * ui::AudienceScreen::kTicksPerFrame; ++tick) {
        screen.tick();
    }
    CHECK(screen.state().frame >= static_cast<std::int32_t>(ui::kAudienceEntranceFrames));
    const std::int32_t loop = screen.state().frame - static_cast<std::int32_t>(ui::kAudienceEntranceFrames);
    CHECK(loop >= 0);
    CHECK(loop < static_cast<std::int32_t>(ui::kAudienceLoopFrames));
    // a full round of the loop comes back to the same frame
    for (int tick = 0; tick < static_cast<int>(ui::kAudienceLoopFrames) * ui::AudienceScreen::kTicksPerFrame; ++tick) {
        screen.tick();
    }
    CHECK(screen.state().frame - static_cast<std::int32_t>(ui::kAudienceEntranceFrames) == loop);
}

TEST_CASE("audience scene: the menu follows the pointer over usable entries, only good bye acts", "[ui][audience]") {
    ui::AudienceScreen screen(view(), art());
    CHECK(screen.state().selected == 0);  // the first usable entry
    screen.handle(move_to(60, 190));      // before the entrance is over the menu does not exist
    CHECK(screen.state().selected == 0);
    skip_entrance(screen);
    screen.handle(move_to(60, 190));  // third entry (demand)
    CHECK(screen.state().selected == 2);
    screen.handle(move_to(60, 160));  // second entry: dim, the highlight stays
    CHECK(screen.state().selected == 2);
    CHECK(screen.handle(click_at(60, 190)).kind == ui::Transition::Kind::stay);  // nothing is sent
    CHECK(screen.handle(click_at(60, 286)).kind == ui::Transition::Kind::pop);   // good bye
}

TEST_CASE("audience scene: a click or key skips the entrance, escape leaves", "[ui][audience]") {
    ui::AudienceScreen screen(view(), art());
    CHECK(screen.handle(click_at(300, 300)).kind == ui::Transition::Kind::stay);
    CHECK(screen.state().frame == static_cast<std::int32_t>(ui::kAudienceEntranceFrames) - 1);
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    CHECK(screen.handle(escape).kind == ui::Transition::Kind::pop);
}
