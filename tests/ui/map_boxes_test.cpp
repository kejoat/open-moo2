// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The input of the boxes over the galaxy map (issue #243) with empty art: no game data needed. The values behind the
// slider are the original's (40 freighters, clicks at the same columns, docs/re/galaxy-map.md).
#include "openmoo2/ui/map_boxes.hpp"

#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <utility>
#include <vector>

#include "openmoo2/ui/galaxy_map.hpp"

using namespace openmoo2;

namespace {

using Kind = ui::Transition::Kind;

ui::InputEvent key(ui::Key k, char c = '\0') {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = k;
    e.character = c;
    return e;
}
ui::InputEvent mouse(ui::InputEvent::Type type, render::Point at, ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    e.button = button;
    return e;
}
ui::Transition click(ui::Screen& s, render::Point at) {
    (void)s.handle(mouse(ui::InputEvent::Type::mouse_down, at));
    return s.handle(mouse(ui::InputEvent::Type::mouse_up, at));
}
constexpr auto kDown = ui::InputEvent::Type::mouse_down;
constexpr auto kMove = ui::InputEvent::Type::mouse_move;
constexpr auto kUp = ui::InputEvent::Type::mouse_up;

}  // namespace

TEST_CASE("tax box: every choice is ordered at once, only ACCEPT and Escape close it", "[ui][map-boxes]") {
    std::vector<int> ordered;
    std::vector<std::size_t> help;
    bool allowed = true;
    ui::TaxBoxScreen box(
        nullptr, 20,
        [&](int percent) {
            ordered.push_back(percent);
            return allowed;
        },
        [&](std::size_t record) {
            help.push_back(record);
            return ui::Transition::stay();
        });
    CHECK(box.percent() == 20);
    CHECK_FALSE(box.opaque());
    CHECK(box.handle(key(ui::Key::character, '3')).kind == Kind::stay);
    CHECK(box.percent() == 30);
    for (std::size_t k = 0; k < ui::kTaxChoices; ++k) {
        const render::Rect r = ui::kTaxChoiceFields[k];
        CHECK(click(box, {r.x + 5, r.y + 5}).kind == Kind::stay);
        CHECK(box.percent() == static_cast<int>(k) * 10);
        CHECK(box.click_sound({r.x + 5, r.y + 5}) == ui::ClickSound::button);
    }
    CHECK(ordered == std::vector<int>{30, 0, 10, 20, 30, 40, 50});
    // Not a rate, not a button.
    CHECK(box.handle(key(ui::Key::character, '6')).kind == Kind::stay);
    CHECK(box.handle(key(ui::Key::enter)).kind == Kind::stay);
    CHECK(click(box, {20, 20}).kind == Kind::stay);
    CHECK(ordered.size() == 7);
    // A refused order leaves the old rate lit.
    allowed = false;
    (void)box.handle(key(ui::Key::character, '1'));
    CHECK(box.percent() == 50);
    CHECK(box.handle(mouse(kDown, {20, 20}, ui::MouseButton::right)).kind == Kind::stay);
    CHECK(help == std::vector<std::size_t>{ui::kTaxHelpRecord});
    CHECK(click(box, {ui::kTaxAcceptField.x + 3, ui::kTaxAcceptField.y + 3}).kind == Kind::pop);
    CHECK(box.handle(key(ui::Key::escape)).kind == Kind::pop);
}

TEST_CASE("freighter box: the slider, the arrows and the keys", "[ui][map-boxes]") {
    std::vector<int> accepted;
    const auto make = [&](bool swapped) {
        ui::FreighterBoxScreen::Options options;
        options.most = 40;
        options.swapped_keys = swapped;
        return std::make_unique<ui::FreighterBoxScreen>(
            nullptr, options,
            [&](int count) {
                accepted.push_back(count);
                return ui::Transition::pop();
            },
            nullptr);
    };
    auto box = make(true);
    const std::pair<std::int32_t, int> clicks[] = {{212, 0},  {213, 0},  {217, 0},  {222, 1},
                                                   {300, 16}, {317, 19}, {330, 22}, {418, 39}};
    for (const auto& [x, value] : clicks) {
        (void)click(*box, {x, 296});
        INFO("click at column " << x);
        CHECK(box->value() == value);
    }
    (void)click(*box, {198, 296});
    (void)click(*box, {198, 296});
    CHECK(box->value() == 37);
    (void)click(*box, {440, 296});
    CHECK(box->value() == 38);
    // The original's keys are the wrong way round.
    (void)box->handle(key(ui::Key::character, '+'));
    CHECK(box->value() == 37);
    (void)box->handle(key(ui::Key::character, '-'));
    CHECK(box->value() == 38);
    // A drag goes on outside the field and stops at the ends.
    (void)box->handle(mouse(kDown, {300, 290}));
    (void)box->handle(mouse(kMove, {600, 10}));
    CHECK(box->value() == 40);
    (void)box->handle(mouse(kMove, {10, 10}));
    CHECK(box->value() == 0);
    (void)box->handle(mouse(kUp, {10, 10}));
    (void)box->handle(mouse(kMove, {300, 290}));
    CHECK(box->value() == 0);
    (void)click(*box, {198, 296});
    CHECK(box->value() == 0);
    CHECK(box->handle(key(ui::Key::enter)).kind == Kind::stay);
    box->set_value(12);
    CHECK(click(*box, {400, 320}).kind == Kind::pop);
    CHECK(accepted == std::vector<int>{12});
    CHECK(click(*box, {200, 320}).kind == Kind::pop);  // CANCEL
    CHECK(box->handle(key(ui::Key::escape)).kind == Kind::pop);
    CHECK(accepted.size() == 1);

    auto fixed = make(false);
    (void)fixed->handle(key(ui::Key::character, '+'));
    CHECK(fixed->value() == 1);
    (void)fixed->handle(key(ui::Key::character, '-'));
    CHECK(fixed->value() == 0);
}

TEST_CASE("notice box: what follows happens once, when it closes", "[ui][map-boxes]") {
    ui::NoticeBoxScreen box(nullptr, nullptr, "text");
    int closed = 0;
    box.set_on_close([&closed] { ++closed; });
    (void)box.handle(mouse(kMove, {1, 1}));
    CHECK(closed == 0);
    CHECK(box.handle(key(ui::Key::escape)).kind == Kind::pop);
    (void)box.handle(key(ui::Key::escape));
    CHECK(closed == 1);
}

TEST_CASE("galaxy map: a click on the five pictures of the panel names the box, also on a wide canvas",
          "[ui][map-boxes]") {
    for (const std::int32_t width : {640, 854}) {
        ui::GalaxyMapScreen map(sim::GalaxyView{}, ui::MapViewport::whole_galaxy(15, 1), nullptr);
        map.set_canvas_width(width);
        std::vector<std::pair<ui::ValueBox, bool>> asked;
        int research = 0;
        map.set_value_box_handler([&](ui::ValueBox box, bool right) {
            asked.emplace_back(box, right);
            return ui::Transition::stay();
        });
        map.set_research_handler([&research] {
            ++research;
            return ui::Transition::stay();
        });
        for (const ui::MouseButton button : {ui::MouseButton::left, ui::MouseButton::right}) {
            for (const render::Rect& r : ui::kValueBoxes) {
                (void)map.handle(mouse(kDown, {r.x + r.w / 2 + width - 640, r.y + r.h / 2}, button));
            }
        }
        using Box = ui::ValueBox;
        CHECK(asked == std::vector<std::pair<Box, bool>>{{Box::money, false},
                                                         {Box::command, false},
                                                         {Box::food, false},
                                                         {Box::freighters, false},
                                                         {Box::money, true},
                                                         {Box::command, true},
                                                         {Box::food, true},
                                                         {Box::freighters, true},
                                                         {Box::research, true}});
        CHECK(research == 1);
    }
}
