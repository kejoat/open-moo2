// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The input of the boxes over the galaxy map (issue #243) with empty art: no game data needed. The values behind the
// slider are the original's (40 freighters, clicks at the same columns, docs/re/galaxy-map.md).
#include "openmoo2/ui/map_boxes.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

#include "click_parts.hpp"
#include "held_walk.hpp"
#include "lost_press.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/help_window.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

using Kind = ui::Transition::Kind;

// Input events for the screen under test.
ui::InputEvent key(ui::Key k, char c = '\0') {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = k;
    e.character = c;
    return e;
}
// Input events for the screen under test.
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
    bool allowed = true;
    ui::TaxBoxScreen box(nullptr, 20, [&](int percent) {
        ordered.push_back(percent);
        return allowed;
    });
    CHECK(box.percent() == 20);
    CHECK_FALSE(box.opaque());
    CHECK(box.handle(key(ui::Key::character, '3')).kind == Kind::stay);
    CHECK(box.percent() == 30);
    for (std::size_t k = 0; k < ui::kTaxChoices; ++k) {
        const render::Rect r = ui::kTaxChoiceFields[k];
        CHECK(click(box, {r.x + 5, r.y + 5}).kind == Kind::stay);
        CHECK(box.percent() == static_cast<int>(k) * 10);
        CHECK(box.click_sound({r.x + 5, r.y + 5}) == ui::ClickSound::field);  // read in the original (#1827)
    }
    CHECK(box.click_sound({ui::kTaxAcceptField.x + 3, ui::kTaxAcceptField.y + 3}) == ui::ClickSound::button);
    CHECK(box.click_sound({20, 20}) == ui::ClickSound::none);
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
    CHECK(box.help().record_at({20, 20}) == std::size_t{560});
    CHECK(click(box, {ui::kTaxAcceptField.x + 3, ui::kTaxAcceptField.y + 3}).kind == Kind::pop);
    CHECK(box.handle(key(ui::Key::escape)).kind == Kind::pop);
}

TEST_CASE("tax box: a rate stays chosen when the button is let go beside the group (#227)", "[ui][map-boxes]") {
    auto picture = std::make_shared<render::Sprite>();
    picture->size = {20, 10};
    picture->coding = render::Sprite::Coding::raw;
    picture->bytes.assign(200, 33);
    auto art = std::make_shared<ui::TaxBoxArt>();
    for (auto& rate : art->rates) {
        rate = {picture, picture};
    }
    art->accept = {picture, picture};
    std::vector<int> ordered;
    auto box = std::make_unique<ui::TaxBoxScreen>(art, 20, [&ordered](int percent) {
        ordered.push_back(percent);
        return true;
    });
    CHECK(openmoo2::test::walk_held(*box) == 7);
    ordered.clear();
    const ui::TaxBoxScreen& shown = *box;
    ui::ScreenStack stack;
    stack.push(std::move(box));
    const render::Rect rate = ui::kTaxChoiceFields[3];
    stack.handle(mouse(kDown, {rate.x + 2, rate.y + 2}));
    stack.handle(mouse(kMove, {20, 20}));
    stack.handle(mouse(kUp, {20, 20}));
    CHECK(ordered == std::vector<int>{30});
    CHECK(shown.percent() == 30);
    CHECK(shown.has_field_at({rate.x + 2, rate.y + 2}));  // Classic: a key waits there, not beside the rates (#2473)
    CHECK_FALSE(shown.has_field_at({20, 20}));
}

TEST_CASE("freighter box: the slider, the arrows and the keys", "[ui][map-boxes]") {
    std::vector<int> accepted;
    const auto make = [&](bool swapped) {
        ui::FreighterBoxScreen::Options options;
        options.most = 40;
        options.swapped_keys = swapped;
        return std::make_unique<ui::FreighterBoxScreen>(nullptr, options, [&](int count) {
            accepted.push_back(count);
            return ui::Transition::pop();
        });
    };
    auto box = make(true);
    const std::pair<std::int32_t, int> clicks[] = {{212, 0},  {213, 0},  {217, 0},  {222, 1},
                                                   {300, 17}, {317, 20}, {330, 23}, {418, 40}};
    for (const auto& [x, value] : clicks) {
        (void)click(*box, {x, 296});
        INFO("click at column " << x);
        CHECK(box->value() == value);
    }
    (void)click(*box, {198, 296});
    (void)click(*box, {198, 296});
    CHECK(box->value() == 38);
    (void)click(*box, {440, 296});
    CHECK(box->value() == 39);
    (void)click(*box, {198, 296});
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
        std::vector<ui::ValueBox> asked;
        int research = 0;
        map.set_value_box_handler([&](ui::ValueBox box) {
            asked.push_back(box);
            return ui::Transition::stay();
        });
        map.set_research_handler([&research] {
            ++research;
            return ui::Transition::stay();
        });
        for (const render::Rect& r : ui::kValueBoxes) {
            (void)map.handle(mouse(kDown, {r.x + r.w / 2 + width - 640, r.y + r.h / 2}));
        }
        using Box = ui::ValueBox;
        CHECK(asked == std::vector<Box>{Box::money, Box::command, Box::food, Box::freighters});
        CHECK(research == 1);
    }
}

TEST_CASE("warning box: a text of seven lines or more is printed in the smaller font", "[ui][map-boxes]") {
    // One pixel per letter, as in the original's fonts 3 and 4: 13 and 15 pixels high, the lines 15 and 18 apart.
    render::FontSet fonts;
    for (const std::size_t f : {std::size_t{3}, std::size_t{4}}) {
        render::FontFace& face = fonts.faces[f];
        face.height = f == 3 ? 13 : 15;
        face.hspace = 2;
        face.vspace = f == 3 ? 2 : 3;
        face.advance['A'] = f == 3 ? 5 : 8;
        face.glyphs['A'].push_back({0, 0, 0});
    }
    ui::WarningBoxArt art;
    art.text_colours.fill(9);
    const auto rows = [&](int lines) {
        std::string text = "A";
        for (int i = 1; i < lines; ++i) {
            text += "\rA";
        }
        ui::Surface surface;
        ui::draw_warning_box(surface, art, fonts, text, 0);
        std::vector<std::int32_t> out;
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                if (surface.pixels().at({x, y}) == 9) {
                    out.push_back(y);
                }
            }
        }
        return out;
    };
    CHECK(rows(1) == std::vector<std::int32_t>{232});
    CHECK(rows(2) == std::vector<std::int32_t>{223, 241});
    CHECK(rows(6) == std::vector<std::int32_t>{187, 205, 223, 241, 259, 277});
    CHECK(rows(7) == std::vector<std::int32_t>{187, 202, 217, 232, 247, 262, 277});
}

TEST_CASE("lost press: tax and freighter boxes (#1507)", "[ui][lost-press]") {
    int acts = 0;
    const lost_press::More more{.points = {{300, 296}}, .acts = [&acts] { return acts; }};
    lost_press::check<ui::TaxBoxScreen>(
        [&] {
            return std::make_unique<ui::TaxBoxScreen>(nullptr, 20, [&acts](int) {
                ++acts;
                return true;
            });
        },
        more);
    ui::FreighterBoxScreen::Options options;
    options.most = 40;
    lost_press::check<ui::FreighterBoxScreen>(
        [&] {
            return std::make_unique<ui::FreighterBoxScreen>(nullptr, options, [&acts](int) {
                ++acts;
                return ui::Transition::pop();
            });
        },
        more);
}

TEST_CASE("freighter box: letting the slider go over ACCEPT scraps nothing in the Remake", "[ui][map-boxes]") {
    const bool original = GENERATE(false, true);
    CAPTURE(original);
    auto picture = std::make_shared<render::Sprite>();
    picture->size = {60, 18};
    picture->coding = render::Sprite::Coding::raw;
    picture->bytes.assign(60 * 18, 33);
    auto art = std::make_shared<ui::FreighterBoxArt>();
    for (auto& button : art->buttons) {
        button = {picture, picture};
    }
    std::vector<int> accepted;
    ui::FreighterBoxScreen::Options options;
    options.most = 40;
    auto box = std::make_unique<ui::FreighterBoxScreen>(art, options, [&accepted](int count) {
        accepted.push_back(count);
        return ui::Transition::stay();
    });
    const ui::FreighterBoxScreen& shown = *box;
    ui::ScreenStack stack;
    stack.set_original_keys([original] { return original; });
    stack.push(std::move(box));
    stack.handle(mouse(kDown, {300, 290}));
    stack.handle(mouse(kMove, {400, 320}));
    stack.handle(mouse(kUp, {400, 320}));
    CHECK(accepted.size() == (original ? 1U : 0U));
    CHECK(shown.value() > 0);
}

// The right button takes no slide away in either mode (#2437); in Classic a window that opens tells nobody.
TEST_CASE("freighter box: what ends a slide", "[ui][map-boxes]") {
    const bool original = GENERATE(false, true);
    const bool covered = GENERATE(false, true);
    CAPTURE(original, covered);
    ui::FreighterBoxScreen::Options options;
    options.most = 40;
    auto box = std::make_unique<ui::FreighterBoxScreen>(nullptr, options, [](int) { return ui::Transition::stay(); });
    const ui::FreighterBoxScreen& shown = *box;
    ui::ScreenStack stack;
    stack.set_original_keys([original] { return original; });
    stack.push(std::move(box));
    stack.handle(mouse(kDown, {300, 290}));
    const int pressed = shown.value();
    if (covered) {
        stack.push(
            std::make_unique<ui::FreighterBoxScreen>(nullptr, options, [](int) { return ui::Transition::stay(); }));
        stack.request(ui::Transition::pop());  // a key would wait for the held button in Classic (#2473)
        REQUIRE(stack.size() == 1);
    } else {
        stack.handle(mouse(kDown, {300, 290}, ui::MouseButton::right));
        stack.handle(mouse(kUp, {300, 290}, ui::MouseButton::right));
    }
    stack.handle(mouse(kMove, {400, 290}));
    const bool slides = !covered || original;
    CHECK((shown.value() != pressed) == slides);
}

// Seen in the original on 2026-12-29 (#2437): the slider follows a button that went down beside it, and every box
// closes with the right button, too, when that is let go. The middle button does nothing.
TEST_CASE("map boxes: Classic's slider and right button", "[ui][map-boxes][classic][clicks]") {
    using ui::MouseButton;
    using Made = std::unique_ptr<ui::Screen>;
    const std::vector<std::function<Made()>> boxes{
        [] { return Made{std::make_unique<ui::NoticeBoxScreen>(nullptr, nullptr, "?")}; },
        [] { return Made{std::make_unique<ui::SummaryBoxScreen>(nullptr, nullptr, "", "")}; },
        [] { return Made{std::make_unique<ui::HelpWindow>(nullptr, ui::HelpLook{})}; }};
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        ui::FreighterBoxScreen::Options options;
        options.most = 40;
        auto box =
            std::make_unique<ui::FreighterBoxScreen>(nullptr, options, [](int) { return ui::Transition::stay(); });
        const ui::FreighterBoxScreen& shown = *box;
        ui::ScreenStack stack;
        stack.set_original_keys([classic] { return classic; });
        stack.push(std::move(box));
        const int before = shown.value();
        stack.handle(mouse(kDown, {320, 240}));
        stack.handle(mouse(kMove, {330, 292}));
        CHECK((shown.value() != before) == classic);
        stack.handle(mouse(kUp, {330, 292}));
        CHECK(stack.size() == 1);
        for (std::size_t which = 0; classic && which < boxes.size(); ++which) {
            CAPTURE(which);
            stack.push(boxes[which]());
            stack.handle(mouse(kDown, {320, 240}, MouseButton::middle));
            stack.handle(mouse(kUp, {320, 240}, MouseButton::middle));
            stack.handle(mouse(kDown, {320, 240}, MouseButton::right));
            CHECK(stack.size() == 2);
            stack.handle(mouse(kUp, {320, 240}, MouseButton::right));
            CHECK(stack.size() == 1);
        }
    }
}
