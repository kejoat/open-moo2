// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The race report without game data: leaving and the tab choice (docs/re/diplomacy-report.md). Data-gated comparison
// with captures: report_screen_data_test.cpp.
#include "openmoo2/ui/report_screen.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

namespace {

ui::InputEvent click_at(std::int32_t x, std::int32_t y) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = ui::MouseButton::left;
    e.pos = {x, y};
    return e;
}

}  // namespace

TEST_CASE("race report: RETURN and escape leave, a click on a tab chooses it", "[ui][report]") {
    auto art = std::make_shared<ui::ReportArt>();
    const render::Sprite tab{.size = {60, 16}};
    for (auto& t : art->tabs) {
        t[0] = std::make_shared<const render::Sprite>(tab);
    }
    ui::ReportScreen screen(sim::ReportView{}, art);
    CHECK(screen.state().tab == 0);
    CHECK(screen.handle(click_at(320, 430)).kind == ui::Transition::Kind::stay);
    CHECK(screen.state().tab == 1);
    CHECK(screen.handle(click_at(440, 430)).kind == ui::Transition::Kind::stay);
    CHECK(screen.state().tab == 3);
    CHECK(screen.handle(click_at(580, 450)).kind == ui::Transition::Kind::pop);  // RETURN
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    CHECK(screen.handle(escape).kind == ui::Transition::Kind::pop);
}
