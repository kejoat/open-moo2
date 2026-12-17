// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The build screen's input handling and numbers on synthetic art (no game data); the pixel comparison with captures is
// the data-gated build_screen_data_test.cpp.
#include "openmoo2/ui/build_screen.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

namespace {

std::shared_ptr<const render::Sprite> block(std::int32_t w, std::int32_t h) {
    render::Sprite s;
    s.size = {w, h};
    s.coding = render::Sprite::Coding::raw;
    s.bytes.assign(static_cast<std::size_t>(w * h), 7);
    return std::make_shared<const render::Sprite>(std::move(s));
}

std::shared_ptr<const ui::BuildScreenArt> synthetic_art() {
    auto art = std::make_shared<ui::BuildScreenArt>();
    art->cancel = block(62, 19);
    art->ok = block(64, 19);
    art->auto_build = block(134, 22);
    art->repeat = block(113, 21);
    art->texts.tech = std::make_shared<const std::vector<std::string>>(std::vector<std::string>(400, "bld"));
    return art;
}

sim::BuildScreenView view() {
    sim::BuildScreenView v;
    v.colony = 4;
    v.queue = {sim::kQueueTradeGoods, sim::kQueueEmpty, sim::kQueueEmpty, sim::kQueueEmpty,
               sim::kQueueEmpty,      sim::kQueueEmpty, sim::kQueueEmpty};
    v.building_ids = {5, 9};
    v.ships = {{sim::kQueueFreighters, false}, {sim::kQueueGap, false}, {sim::kQueueSpy, false}};
    return v;
}

ui::InputEvent click(std::int32_t x, std::int32_t y, ui::MouseButton b = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = {x, y};
    e.button = b;
    return e;
}

}  // namespace

TEST_CASE("build screen: the build time is cost / industry + 1, once when the industry covers the cost",
          "[ui][build]") {
    CHECK(ui::build_time_turns(100, 6) == 17);  // a spy at industry 6 (verified in the running original)
    CHECK(ui::build_time_turns(0, 6) == 1);
    CHECK(ui::build_time_turns(6, 6) == 1);
    CHECK(ui::build_time_turns(7, 6) == 2);
    CHECK(ui::build_time_turns(50, 0) == 10000);
    CHECK(ui::build_time_turns(50, -3) == 10000);
}

TEST_CASE("build screen: names and descriptions of queue codes", "[ui][build]") {
    CHECK(ui::build_item_name_string(-2) == 0x21D);
    CHECK(ui::build_item_name_string(-7) == 0x1EC);
    CHECK(ui::build_item_name_string(5) == 0);
    CHECK(ui::build_item_help_record(1) == 5);
    CHECK(ui::build_item_help_record(40) == 168);
    CHECK(ui::build_item_help_record(-7) == 166);
    CHECK(ui::build_item_help_record(-2) == -1);
}

TEST_CASE("build screen: OK sends the working copy, CANCEL and a right click send nothing", "[ui][build]") {
    int sent = 0;
    sim::SetBuildQueue last;
    ui::BuildScreen ok(view(), synthetic_art(), [&](const sim::SetBuildQueue& c) -> std::optional<std::size_t> {
        ++sent;
        last = c;
        return std::nullopt;
    });
    // a click on the building list entry 2 (id 5 after trade goods and housing; names are equal, order by id)
    ok.handle(click(20, 20 + 19 * 2));
    CHECK(ok.editor().in_queue(5));
    ok.handle(click(20, 20 + 19 * 3));
    CHECK(ok.editor().in_queue(9));
    // the ship list: freighters in row 0
    ok.handle(click(490, 21));
    CHECK(ok.editor().in_queue(sim::kQueueFreighters));
    // the gap row does nothing, spy is row 2
    ok.handle(click(490, 20 + 19));
    ok.handle(click(490, 20 + 19 * 2));
    CHECK(ok.editor().in_queue(sim::kQueueSpy));
    CHECK(sent == 0);
    const auto t = ok.handle(click(570, 455));  // OK
    CHECK(t.kind == ui::Transition::Kind::stay);
    CHECK(sent == 1);
    CHECK(last.colony == 4);
    CHECK(last.items[0] == sim::kQueueTradeGoods);
    CHECK(ok.tick().kind == ui::Transition::Kind::pop);

    int cancelled = 0;
    ui::BuildScreen cancel(view(), synthetic_art(), [&](const sim::SetBuildQueue&) -> std::optional<std::size_t> {
        ++cancelled;
        return std::nullopt;
    });
    cancel.handle(click(20, 20 + 19 * 2));
    cancel.handle(click(500, 455));  // CANCEL
    CHECK(cancel.tick().kind == ui::Transition::Kind::pop);
    ui::BuildScreen right(view(), synthetic_art(), [&](const sim::SetBuildQueue&) -> std::optional<std::size_t> {
        ++cancelled;
        return std::nullopt;
    });
    right.handle(click(100, 100, ui::MouseButton::right));
    CHECK(right.tick().kind == ui::Transition::Kind::pop);
    CHECK(cancelled == 0);
}

TEST_CASE("build screen: queue slot clicks pick, move and delete; the toggles set the flags", "[ui][build]") {
    ui::BuildScreen screen(view(), synthetic_art(), nullptr);
    screen.handle(click(300, 345));  // slot 0 picked
    CHECK(screen.editor().picked() == 0);
    screen.handle(click(300, 345));  // the same slot again: deleted
    CHECK(screen.editor().queue()[0] == sim::kQueueEmpty);
    screen.handle(click(550, 350));  // AUTO BUILD
    CHECK(screen.editor().autobuild());
    screen.handle(click(550, 420));  // REPEAT BUILD
    CHECK(screen.editor().repeat_mode());
}

TEST_CASE("build screen: hovering an item selects it for the panel", "[ui][build]") {
    ui::BuildScreen screen(view(), synthetic_art(), nullptr);
    ui::InputEvent move;
    move.type = ui::InputEvent::Type::mouse_move;
    move.pos = {20, 20 + 19};  // housing
    screen.handle(move);
    CHECK(screen.state().hover_code == sim::kQueueHousing);
    move.pos = {300, 100};
    screen.handle(move);
    CHECK(screen.state().hover_code == ui::BuildScreenState::kNoHover);
}

TEST_CASE("boxes: the notice box is sized for its text; the question box answers", "[ui][build]") {
    // Two lines of 15 pixels give a text height of 29 and a box of 114: the box (x 130, y 183) and its CLOSE button
    // were compared with a capture of the original.
    const ui::NoticeLayout g = ui::notice_layout(29);
    CHECK(g.at.x == 130);
    CHECK(g.at.y == 183);
    CHECK(g.close_at.x == 288);
    CHECK(g.close_at.y == 270);

    auto confirm = std::make_shared<ui::ConfirmBoxArt>();
    int answers = 0;
    bool last = false;
    ui::ConfirmBoxScreen box(confirm, nullptr, "?", [&](bool yes) {
        ++answers;
        last = yes;
    });
    CHECK(!box.opaque());
    CHECK(box.handle(click(300, 100)).kind == ui::Transition::Kind::stay);  // outside the buttons
    CHECK(answers == 0);
    CHECK(box.handle(click(250, 310)).kind == ui::Transition::Kind::pop);  // YES
    CHECK(last);
    ui::ConfirmBoxScreen no(confirm, nullptr, "?", [&](bool yes) { last = yes; });
    CHECK(no.handle(click(360, 310)).kind == ui::Transition::Kind::pop);  // NO
    CHECK(!last);
    ui::NoticeBoxScreen notice(std::make_shared<ui::NoticeBoxArt>(), nullptr, "text");
    CHECK(notice.handle(click(5, 5)).kind == ui::Transition::Kind::pop);
}
