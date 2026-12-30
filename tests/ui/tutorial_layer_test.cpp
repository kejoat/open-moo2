// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The box of the tutorial (#306): beside the marked place, as far from the frame everywhere (#528), its clicks, nothing
// while it is off. No game data.
#include "openmoo2/ui/tutorial_layer.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/races_screen.hpp"

using namespace openmoo2;

namespace {

// Input events for the screen under test.
ui::InputEvent mouse(ui::InputEvent::Type type, render::Point at) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    return e;
}

// The middle of a rectangle; whether two rectangles overlap.
render::Point middle(const render::Rect& r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}

bool touches(const render::Rect& a, const render::Rect& b) {
    return !render::intersect(a, b).empty();
}

// The distances of a box to the left and the lower edge of the screen's inside, and to the other two.
struct Gaps {
    std::int32_t left = 0, low = 0, right = 0, high = 0;
};
Gaps gaps_of(const render::Rect& box, const render::Rect& in) {
    return {box.x - in.x, in.y + in.h - box.y - box.h, in.x + in.w - box.x - box.w, box.y - in.y};
}

// Checks that the tutorial box keeps clear of what it points at.
void check_places(const std::optional<render::Rect>& frame, const ui::TutorialKeep& keep, render::Size screen,
                  std::size_t buttons) {
    for (std::size_t turn = 0; turn < 8; ++turn) {
        const auto at = ui::tutorial_layout(frame, keep, screen, buttons, turn);
        REQUIRE(at);
        CHECK(at->box.x >= 0);
        CHECK(at->box.y >= 0);
        CHECK(at->box.x + at->box.w <= screen.w);
        CHECK(at->box.y + at->box.h <= screen.h);
        if (frame) {
            CHECK_FALSE(touches(at->box, *frame));
        }
        for (const render::Rect& r : keep.box) {
            CHECK_FALSE(touches(at->box, r));
        }
        REQUIRE(at->buttons.size() == buttons);
        for (const render::Rect& button : at->buttons) {
            CHECK(render::intersect(button, at->box) == button);
            for (const render::Rect& r : keep.buttons) {
                CHECK_FALSE(touches(button, r));
            }
        }
        if (buttons == 2) {
            CHECK_FALSE(touches(at->buttons[0], at->buttons[1]));
        }
    }
}

}  // namespace

TEST_CASE("tutorial box: on every screen it leaves free what always counts, as far from both edges of its corner",
          "[ui][tutorial]") {
    for (const render::Size picture :
         {render::Size{640, 480}, {854, 480}, {960, 480}, {1280, 480}, {960, 540}, {1280, 720}}) {
        for (const std::string_view screen : {"main-menu", "galaxy-map", "colonies-list", "colony"}) {
            CAPTURE(picture.w, picture.h, screen);
            const ui::TutorialKeep keep = ui::tutorial_keep_free(screen, picture);
            check_places(std::nullopt, keep, picture, 2);
            const auto at = ui::tutorial_layout(std::nullopt, keep, picture, 2, 0);
            REQUIRE(at);
            const Gaps gaps = gaps_of(at->box, keep.inside);
            CHECK(gaps.left == ui::kTutorialGap);
            CHECK(gaps.low == ui::kTutorialGap);
        }
    }
    // With the lower left corner taken another corner is as far from its two edges.
    ui::TutorialKeep keep = ui::tutorial_keep_free("races", {960, 480});
    keep.box.push_back({14, 300, 300, 150});
    const auto at = ui::tutorial_layout(std::nullopt, keep, {960, 480}, 2, 0);
    REQUIRE(at);
    const Gaps gaps = gaps_of(at->box, keep.inside);
    CHECK((gaps.left == ui::kTutorialGap || gaps.right == ui::kTutorialGap));
    CHECK((gaps.low == ui::kTutorialGap || gaps.high == ui::kTutorialGap));
}

TEST_CASE("tutorial box: a guide's box never vanishes, however full the screen is (#532)", "[ui][tutorial]") {
    ui::TutorialLayer layer;
    ui::TutorialBox box;
    box.title = "1/2";
    box.text = "Words";
    box.buttons = {"Skip step", "End guide"};
    box.keep.inside = {0, 0, 640, 480};
    box.keep.box = {{0, 0, 640, 400}};  // a window over nearly all of it
    box.mark = ui::TutorialMark{.kind = ui::TutorialMarkKind::button, .place = {20, 380, 100, 20}};
    layer.show(box, {640, 480});
    CHECK_FALSE(layer.layout());  // a question rather waits for room
    box.close_fit = true;
    layer.show(box, {640, 480});
    const auto at = layer.layout();
    REQUIRE(at);
    CHECK(layer.crowded());
    CHECK(render::intersect(at->box, box.mark->place).empty());
    CHECK(at->buttons.size() == 2);
    box.keep.box.clear();
    layer.show(box, {640, 480});
    CHECK(layer.layout());
    CHECK_FALSE(layer.crowded());
}

TEST_CASE("tutorial box: it leaves the light round the marked place free as long as there is another place (#2501)",
          "[ui][tutorial]") {
    ui::TutorialLayer layer;
    ui::TutorialBox box;
    box.title = "1/2";
    box.text = "Words";
    box.buttons = {"Skip step", "End guide"};
    box.close_fit = true;
    box.keep.inside = {0, 0, 640, 480};
    layer.show(box, {640, 480});
    const render::Rect usual = layer.layout().value().box;
    // Beside the box, but so near that its light would lie under it.
    box.mark =
        ui::TutorialMark{.kind = ui::TutorialMarkKind::button, .place = {usual.x + usual.w + 5, usual.y + 20, 40, 20}};
    layer.show(box, {640, 480});
    CHECK(layer.layout().value().box == usual);
    box.mark->light = true;
    layer.show(box, {640, 480});
    const render::Rect moved = layer.layout().value().box;
    CHECK(render::intersect(moved, ui::mark_light_area(*box.mark)).empty());
    // Without another place it stands over the light, not over the place.
    box.keep.box = {{0, 0, 640, usual.y - 4}, {box.mark->place.x + 45, 0, 640, 480}};
    layer.show(box, {640, 480});
    CHECK_FALSE(layer.crowded());
    CHECK(render::intersect(layer.layout().value().box, box.mark->place).empty());
}

TEST_CASE("tutorial box: a click on it moves it aside also where only one place is free of light (#2501)",
          "[ui][tutorial]") {
    ui::TutorialLayer layer;
    ui::TutorialBox box;
    box.title = "1/2";
    box.text = "Words";
    box.buttons = {"Skip step", "End guide"};
    box.close_fit = true;
    box.keep.inside = {0, 0, 640, 480};
    // Free are the two corners at the left. The place lies right below the upper one, which its light reaches.
    layer.show(box, {640, 480});
    const render::Rect low = layer.layout().value().box;
    box.keep.box = {{low.x + low.w + 8, 0, 640, 480}};
    box.mark = ui::TutorialMark{
        .kind = ui::TutorialMarkKind::button, .place = {low.x, ui::kTutorialGap + low.h + 4, 100, 20}, .light = true};
    layer.show(box, {640, 480});
    const render::Rect first = layer.layout().value().box;
    CHECK(render::intersect(first, ui::mark_light_area(*box.mark)).empty());
    const render::Point body{first.x + 4, first.y + 4};
    for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
        ui::InputEvent click;
        click.type = type;
        click.pos = body;
        (void)layer.handle(click);
    }
    const render::Rect second = layer.layout().value().box;
    CHECK(first == low);
    CHECK(second.y == ui::kTutorialGap);
    CHECK(render::intersect(second, box.mark->place).empty());
}

TEST_CASE("tutorial box: it leaves the flying ships free as long as there is another place (#532)", "[ui][tutorial]") {
    ui::TutorialLayer layer;
    ui::TutorialBox box;
    box.title = "1/2";
    box.text = "Words";
    box.buttons = {"Skip step", "End guide"};
    box.close_fit = true;
    box.keep.inside = {0, 0, 640, 480};
    layer.show(box, {640, 480});
    const render::Rect usual = layer.layout().value().box;
    box.keep.rather = {{usual.x + 20, usual.y + 20, 30, 30}};
    layer.show(box, {640, 480});
    CHECK(render::intersect(layer.layout().value().box, box.keep.rather.front()).empty());
    CHECK_FALSE(layer.crowded());
    box.keep.rather = {{0, 0, 640, 480}};  // everywhere: then it stands where it stood
    layer.show(box, {640, 480});
    CHECK(layer.layout().value().box == usual);
    CHECK_FALSE(layer.crowded());
}

TEST_CASE("tutorial box: over a picture with smaller dots it keeps its size and its clicks (#454)", "[ui][tutorial]") {
    const render::Size picture{1920, 1080};
    const ui::BoxScale boxes = ui::BoxScale::over(picture, 2);
    ui::TutorialLayer layer;
    ui::TutorialBox box;
    box.title = "1/2";
    box.text = "Words";
    box.buttons = {"Skip step", "End guide"};
    box.close_fit = true;
    box.keep.inside = {0, 0, picture.w, picture.h};
    box.mark = ui::TutorialMark{.kind = ui::TutorialMarkKind::button, .place = {40, 900, 120, 40}};
    layer.show(box, picture, boxes);
    const ui::TutorialLayout at = layer.layout().value();
    CHECK(at.box.w == ui::kTutorialBoxWidth);
    CHECK(render::intersect(at.box, {0, 0, 960, 540}) == at.box);  // on the boxes' own picture
    CHECK_FALSE(touches(boxes.to_whole(at.box), box.mark->place));
    // The same place given by a box, in its larger dots.
    ui::TutorialBox other = box;
    other.mark->place = {20, 450, 60, 20};
    other.mark->on_boxes = true;
    layer.show(other, picture, boxes);
    CHECK(layer.layout().value().box == at.box);
    // What has to stay free is given in the picture's dots.
    box.keep.rather = {boxes.to_whole(render::Rect{at.box.x + 5, at.box.y + 5, 10, 10})};
    layer.show(box, picture, boxes);
    CHECK_FALSE(touches(boxes.to_whole(layer.layout().value().box), box.keep.rather.front()));
    // A button answers where it is seen, not at its place in the larger dots.
    const render::Point button = middle(layer.layout().value().buttons[1]);
    CHECK_FALSE(layer.handle(mouse(ui::InputEvent::Type::mouse_down, button)).taken);
    const render::Point seen = boxes.to_whole(button);
    CHECK(layer.handle(mouse(ui::InputEvent::Type::mouse_down, seen)).taken);
    CHECK(layer.handle(mouse(ui::InputEvent::Type::mouse_up, seen)).button == 1U);
}

TEST_CASE("tutorial box: on the race relations it stands within one column of plates (#557)", "[ui][tutorial]") {
    for (const render::Size picture : {render::Size{640, 480}, {700, 480}, {854, 480}, {960, 540}, {1280, 720}}) {
        // The plates' outer edges; at 640 columns the pipe between them takes 312 to 327.
        const std::int32_t half = (picture.w - 640) / 2;
        const ui::TutorialKeep keep = ui::tutorial_keep_free("races", picture);
        for (std::size_t turn = 0; turn < 6; ++turn) {
            CAPTURE(picture.w, picture.h, turn);
            const auto at = ui::tutorial_layout(std::nullopt, keep, picture, 2, turn);
            REQUIRE(at);
            const std::int32_t end = at->box.x + at->box.w;
            const bool left = at->box.x >= 14 + ui::kTutorialGap && end <= 312 + half - ui::kTutorialGap;
            const bool right = at->box.x >= 328 + half + ui::kTutorialGap && end <= picture.w - 14 - ui::kTutorialGap;
            CHECK((left || right));
        }
    }
}

TEST_CASE("tutorial box: in the main menu it stands above the device of the frame where it reaches it",
          "[ui][tutorial]") {
    const auto low = [](std::int32_t width) {
        const render::Rect in = ui::tutorial_inside("main-menu", {width, 480});
        return in.y + in.h;
    };
    CHECK(low(640) == 432);
    CHECK(low(960) == 432);
    CHECK(low(1280) == 438);
}

TEST_CASE("tutorial box: on a tall colony screen it leaves the same parts free", "[ui][tutorial][tall]") {
    for (const render::Size picture : {render::Size{640, 525}, {960, 540}, {960, 600}, {1280, 720}, {1500, 900}}) {
        CAPTURE(picture.w, picture.h);
        const render::Size own{std::min(picture.w, 1280), std::min(picture.h, 720)};
        const render::Point corner{(picture.w - own.w) / 2, (picture.h - own.h) / 2};
        const ui::TutorialKeep keep = ui::tutorial_keep_free("colony", picture);
        REQUIRE(keep.box.size() == 2);
        CHECK(keep.box[0].y == corner.y);
        CHECK(keep.box[1].y + keep.box[1].h == corner.y + own.h);  // LEADERS and RETURN at the bottom
        CHECK(keep.box[1].x + keep.box[1].w == corner.x + own.w);
        check_places(std::nullopt, keep, picture, 2);
    }
}

TEST_CASE("tutorial box: the race relations stay free on more rows (#505)", "[ui][tutorial][tall]") {
    for (const render::Size size : {render::Size{640, 525}, {960, 540}, {960, 600}, {1280, 600}}) {
        CAPTURE(size.w, size.h);
        const ui::TutorialKeep keep = ui::tutorial_keep_free("races", size);
        CHECK(keep.box.back().y == ui::kRacesButtons.front().y + size.h - 480);
        check_places(std::nullopt, keep, size, 2);
    }
}

TEST_CASE("tutorial box: with no room it is left out, only the mark stays", "[ui][tutorial]") {
    ui::TutorialKeep keep = ui::tutorial_keep_free("races", {640, 480});
    keep.box.push_back({0, 40, 640, 400});
    CHECK_FALSE(ui::tutorial_layout(std::nullopt, keep, {640, 480}, 2, 0));
    ui::TutorialLayer layer;
    layer.show({.title = "T", .text = "text", .buttons = {"a", "b"}, .keep = keep}, {640, 480});
    CHECK_FALSE(layer.layout());
    CHECK_FALSE(layer.handle(mouse(ui::InputEvent::Type::mouse_down, {100, 300})).taken);
}

TEST_CASE("tutorial box: a button answers on release, the body moves the box, the rest passes", "[ui][tutorial]") {
    using Type = ui::InputEvent::Type;
    ui::TutorialLayer layer;
    CHECK_FALSE(layer.handle(mouse(Type::mouse_down, {100, 300})).taken);  // nothing shown
    CHECK_FALSE(layer.covers({100, 300}));
    layer.show({.title = "T 1/10", .text = "text", .buttons = {"a", "b"}}, {640, 480});
    const ui::TutorialLayout first = layer.layout().value();
    const render::Point b = middle(first.buttons[1]);
    CHECK(layer.handle(mouse(Type::mouse_down, b)).taken);
    const ui::TutorialLayer::Answer released = layer.handle(mouse(Type::mouse_up, b));
    CHECK(released.taken);
    CHECK(released.button == 1);
    // Pressed on a button, released beside it: no answer.
    CHECK(layer.handle(mouse(Type::mouse_down, b)).taken);
    CHECK_FALSE(layer.handle(mouse(Type::mouse_up, {600, 20})).button);
    // Outside the box the screens get the click, inside they do not.
    CHECK_FALSE(layer.handle(mouse(Type::mouse_down, {620, 20})).taken);
    CHECK_FALSE(layer.handle(mouse(Type::mouse_up, {620, 20})).taken);
    CHECK_FALSE(layer.handle(mouse(Type::mouse_move, middle(first.box))).taken);
    CHECK(layer.handle(mouse(Type::mouse_down, {first.box.x + 4, first.box.y + 4})).taken);
    CHECK(layer.handle(mouse(Type::mouse_up, {first.box.x + 4, first.box.y + 4})).taken);
    CHECK_FALSE(layer.layout().value().box == first.box);
}

TEST_CASE("tutorial box: a button let go over the box still belongs to the screen it was pressed on",
          "[ui][tutorial]") {
    using Type = ui::InputEvent::Type;
    for (const bool modal : {false, true}) {  // the question may have come while the button was held
        ui::TutorialLayer layer;
        layer.show({.title = "T", .text = "text", .buttons = {"a", "b"}}, {640, 480});
        const render::Point on_box = middle(layer.layout().value().box);
        CHECK_FALSE(layer.handle(mouse(Type::mouse_down, {620, 20})).taken);  // the map is dragged
        layer.show({.title = "T", .text = "text", .buttons = {"a", "b"}, .modal = modal}, {640, 480});
        CHECK_FALSE(layer.handle(mouse(Type::mouse_move, on_box)).taken);
        CHECK_FALSE(layer.handle(mouse(Type::mouse_up, on_box)).taken);  // else the map would stick to the pointer
    }
}

TEST_CASE("tutorial box: a question takes every click", "[ui][tutorial]") {
    ui::TutorialLayer layer;
    layer.show({.title = "T", .text = "text", .buttons = {"a", "b"}, .modal = true}, {640, 480});
    CHECK(layer.handle(mouse(ui::InputEvent::Type::mouse_down, {620, 20})).taken);
    CHECK(layer.handle(mouse(ui::InputEvent::Type::mouse_wheel, {620, 20})).taken);
}

TEST_CASE("tutorial box: the second half of a double click counts for nothing (#1406)", "[ui][tutorial]") {
    using Type = ui::InputEvent::Type;
    const ui::TutorialBox box{.title = "T", .text = "text", .buttons = {"a", "b"}};
    ui::TutorialLayer layer;
    layer.show(box, {640, 480});
    const render::Rect first = layer.layout().value().buttons.front();
    const render::Point on{first.x + 20, first.y + 8}, beside{620, 20};
    const auto wait = [&](int ticks) {
        for (int i = 0; i < ticks; ++i) {
            layer.tick();
        }
    };
    // Whether a click at this place is kept from everybody.
    const auto kept = [&](render::Point at) {
        const bool down = layer.second_click(mouse(Type::mouse_down, at));
        CHECK(layer.second_click(mouse(Type::mouse_up, at)) == down);
        return down;
    };
    CHECK_FALSE(kept(on));
    wait(8);
    CHECK(kept({on.x + 3, on.y - 2}));  // the hand moves a little
    layer.hide();
    CHECK(kept(on));  // the box has gone: what lies there now does not get it either
    wait(30);
    CHECK_FALSE(kept(on));  // and no box
    wait(8);
    CHECK_FALSE(kept(on));  // two clicks on the game are the game's
    layer.show(box, {640, 480});
    CHECK(kept(on));  // the box has come under the pointer
    wait(40);
    CHECK_FALSE(kept(on));
    CHECK_FALSE(kept(beside));  // quick, but somewhere else
    wait(40);
    CHECK_FALSE(kept(on));
    wait(50);  // slower than half a second, but the player's system still counts it as a double click
    ui::InputEvent slow = mouse(Type::mouse_down, on);
    slow.clicks = 2;
    CHECK(layer.second_click(slow));
    CHECK(layer.second_click(mouse(Type::mouse_up, on)));
    ui::InputEvent right = mouse(Type::mouse_down, beside);
    right.button = ui::MouseButton::right;
    CHECK_FALSE(layer.second_click(right));
}

TEST_CASE("tutorial box: hidden or without pictures it leaves the picture alone", "[ui][tutorial]") {
    ui::Surface surface;
    surface.pixels().fill_rect({0, 0, 640, 480}, 7);
    const std::vector<std::uint8_t> before(surface.pixels().pixels().begin(), surface.pixels().pixels().end());
    ui::TutorialLayer layer;
    layer.draw(surface);
    layer.show({.title = "T", .text = "text", .buttons = {"a"}}, {640, 480});
    layer.draw(surface);
    layer.hide();
    layer.draw(surface);
    CHECK(std::equal(before.begin(), before.end(), surface.pixels().pixels().begin()));
}

TEST_CASE("tutorial box: every word fits inside its button (needs MOO2_LBX_DIR)", "[ui][tutorial][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto art = ui::load_metal_art(assets);
    REQUIRE(art);
    ui::Surface surface;
    surface.set_palette((*art)->palette);
    const ui::NativePainter painter(surface, (*art)->palette, (*art)->fonts.get());
    // A page that no box can hold (#1088).
    std::string page;
    while (ui::tutorial_text_fits(**art, page + "word ")) {
        page += "word ";
        REQUIRE(page.size() < 5000);
    }
    CHECK(page.size() > 300);
    CHECK_FALSE(ui::tutorial_text_fits(**art, page + "word word word word word word word word word word word word"));
    constexpr std::int32_t kBevel = 8;  // at each side of the button
    for (const bool german : {false, true}) {
        std::vector<std::string> words = ui::tutorial_offer_labels(german);
        const auto more = ui::tutorial_button_labels(german);
        words.insert(words.end(), more.begin(), more.end());
        for (const std::string& word : words) {
            const std::int32_t width = painter.width((*art)->button.label, ui::upper_utf8(word));
            INFO(word << ": " << width);
            CHECK(width <= ui::kTutorialButtonWidth - 2 * kBevel);
        }
    }
}

// The program asks this for the sound of a click: the map under the box would be silent (#1419).
TEST_CASE("tutorial box: it covers its buttons and its body, nothing beside it", "[ui][tutorial]") {
    ui::TutorialLayer layer;
    ui::TutorialBox box;
    box.title = "1/2";
    box.text = "Words";
    box.buttons = {"Next", "End guide"};
    box.keep.inside = {0, 0, 640, 480};
    layer.show(box, {640, 480});
    const auto at = layer.layout();
    REQUIRE(at);
    for (const render::Rect& button : at->buttons) {
        CHECK(layer.covers(middle(button)));
    }
    CHECK(layer.covers({at->box.x, at->box.y}));
    CHECK_FALSE(layer.covers({at->box.x + at->box.w, at->box.y}));
    CHECK_FALSE(layer.covers({at->box.x, at->box.y - 1}));
}

TEST_CASE("tutorial box: its buttons with keys: the first key marks, the next ones move and press (#1412)",
          "[ui][tutorial][mark]") {
    const auto key = [](ui::Key k) {
        ui::InputEvent e;
        e.key = k;
        return e;
    };
    ui::TutorialLayer layer;
    CHECK_FALSE(layer.key(key(ui::Key::enter)).taken);  // nothing shown
    layer.show({.title = "T", .text = "one", .buttons = {"next", "end"}}, {640, 480});
    CHECK_FALSE(layer.marked());
    CHECK_FALSE(layer.key(key(ui::Key::character)).taken);
    CHECK_FALSE(layer.key(key(ui::Key::escape)).taken);
    CHECK(layer.key(key(ui::Key::enter)).taken);
    CHECK(layer.marked() == 0);
    CHECK_FALSE(layer.key(key(ui::Key::enter)).button);  // hammering
    const auto wait = [&] {
        for (int i = 0; i < ui::kMarkRestTicks; ++i) {
            layer.tick();
        }
    };
    wait();
    CHECK(layer.key(key(ui::Key::enter)).button == 0);
    layer.show({.title = "T", .text = "two", .buttons = {"skip", "end"}}, {640, 480});
    CHECK_FALSE(layer.key(key(ui::Key::space)).button);  // meant for the text before
    CHECK_FALSE(layer.key(key(ui::Key::right)).button);
    CHECK(layer.marked() == 1);
    CHECK_FALSE(layer.key(key(ui::Key::space)).button);  // the text has just come up, an arrow changes nothing of that
    wait();
    CHECK(layer.key(key(ui::Key::space)).button == 1);
    (void)layer.key(key(ui::Key::tab));
    CHECK(layer.marked() == 0);
    (void)layer.key(key(ui::Key::left));
    CHECK(layer.marked() == 1);
    layer.show({.title = "T", .text = "three", .buttons = {"skip", "end"}}, {640, 480});
    CHECK(layer.marked() == 0);  // never the end of the tutorial by accident
    (void)layer.handle(mouse(ui::InputEvent::Type::mouse_move, {5, 5}));
    CHECK_FALSE(layer.marked());
}

TEST_CASE("tutorial box: a button held when the focus is lost is not clicked later (#1507)", "[ui][tutorial]") {
    using Type = ui::InputEvent::Type;
    ui::TutorialLayer layer;
    layer.show({.title = "T", .text = "text", .buttons = {"a", "b"}}, {640, 480});
    const render::Point on = middle(layer.layout().value().buttons.front());
    CHECK(layer.handle(mouse(Type::mouse_down, on)).taken);
    layer.press_lost();
    CHECK_FALSE(layer.handle(mouse(Type::mouse_up, on)).button.has_value());
    CHECK(layer.handle(mouse(Type::mouse_down, on)).taken);  // the next whole click counts
    CHECK(layer.handle(mouse(Type::mouse_up, on)).button == std::size_t{0});
}

TEST_CASE("tutorial box: a right press on it takes no release of the left button", "[ui][tutorial]") {
    using Type = ui::InputEvent::Type;
    ui::TutorialLayer layer;
    layer.show({.title = "T", .text = "text", .buttons = {"a", "b"}}, {640, 480});
    const render::Point on_box = middle(layer.layout().value().box);
    const auto with = [](ui::InputEvent e, ui::MouseButton button) {
        e.button = button;
        return e;
    };
    CHECK_FALSE(layer.handle(mouse(Type::mouse_down, {620, 20})).taken);  // the map is dragged
    CHECK(layer.handle(with(mouse(Type::mouse_down, on_box), ui::MouseButton::right)).taken);
    CHECK_FALSE(layer.handle(mouse(Type::mouse_up, on_box)).taken);  // else the map would stick to the pointer
    CHECK(layer.handle(with(mouse(Type::mouse_up, on_box), ui::MouseButton::right)).taken);
    // A right tap on the box while its button is held by the left one: the click stays.
    const render::Point b = middle(layer.layout().value().buttons[1]);
    CHECK(layer.handle(mouse(Type::mouse_down, b)).taken);
    CHECK(layer.handle(with(mouse(Type::mouse_down, b), ui::MouseButton::right)).taken);
    (void)layer.handle(with(mouse(Type::mouse_up, b), ui::MouseButton::right));
    CHECK(layer.handle(mouse(Type::mouse_up, b)).button == 1);
}

// A guide's page that is longer than its box once the names are in it goes on in the next one (#2001).
TEST_CASE("tutorial box: a long text is told in pieces, each of which the box holds (needs MOO2_LBX_DIR)",
          "[ui][tutorial][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files(content::from_utf8(dir));
    ui::Assets assets(files);
    const auto art = ui::load_metal_art(assets);
    REQUIRE(art);
    CHECK(ui::tutorial_text_pages(**art, "Look at the star.") == std::vector<std::string>{"Look at the star."});
    std::string text;
    for (int k = 0; k < 120; ++k) {
        text += "Wwwwwwwwwwwwww " + std::to_string(k) + (k % 7 == 6 ? "\n" : " ");
    }
    text.pop_back();
    const auto pieces = ui::tutorial_text_pages(**art, text);
    REQUIRE(pieces.size() > 1);
    std::string joined;
    for (const std::string& piece : pieces) {
        std::string flat = piece;
        std::ranges::replace(flat, '\n', ' ');
        CHECK(ui::tutorial_text_pages(**art, piece).size() == 1);
        joined += (joined.empty() ? "" : " ") + flat;
    }
    std::ranges::replace(text, '\n', ' ');
    CHECK(joined == text);
    // Line breaks count: seven short lines do not stand in one box.
    CHECK(ui::tutorial_text_pages(**art, "a\nb\nc\nd\ne\nf").size() == 1);
    CHECK(ui::tutorial_text_pages(**art, "a\nb\nc\nd\ne\nf\ng").size() == 2);
}

// No page is refused that was accepted before the box turned pages: a line break in it was a sign without width
// (#2001). Many made-up pages at the limit, each against the same one without its line breaks, which every measure
// counts alike.
TEST_CASE("tutorial box: a page is refused as before, whatever its line breaks (needs MOO2_LBX_DIR)",
          "[ui][tutorial][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto art = ui::load_metal_art(assets);
    REQUIRE(art);
    std::uint32_t seed = 12345;
    const auto next = [&seed](std::uint32_t below) {
        seed = seed * 1103515245U + 12345U;
        return (seed >> 16U) % below;
    };
    int fit = 0, refused = 0;
    for (int n = 0; n < 1500; ++n) {
        std::string text;
        const std::size_t length = 250 + next(400);
        while (text.size() < length) {
            text += std::string(1 + next(12), "imeoWl."[next(7)]);
            text += next(6) == 0 ? "\n" : " ";
        }
        text.pop_back();
        std::string glued = text;
        std::erase(glued, '\n');
        const bool before = ui::tutorial_text_fits(**art, glued);
        INFO(n << ": " << text);
        REQUIRE(ui::tutorial_text_fits(**art, text) == before);
        ++(before ? fit : refused);
    }
    CHECK(fit > 100);
    CHECK(refused > 100);
}

TEST_CASE("tutorial box: empty lines stay, and no piece begins with one (needs MOO2_LBX_DIR)", "[ui][tutorial][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto art = ui::load_metal_art(assets);
    REQUIRE(art);
    // Four paragraphs with an empty line between are seven lines: two boxes.
    const auto pieces = ui::tutorial_text_pages(**art, "a\n\nb\n\nc\n\nd");
    CHECK(pieces == std::vector<std::string>{"a\n\nb\n\nc", "d"});
    for (const std::string& piece : ui::tutorial_text_pages(**art, "\n\n\n1\n2\n3\n4\n5\n\n\n\n6\n7\n\n\n\n\n\n\n8")) {
        INFO(piece);
        CHECK_FALSE(piece.starts_with('\n'));
        CHECK_FALSE(piece.ends_with('\n'));
    }
}

// The heading of an author, of 4000 letters or with a sign that has no drawn letter, stays in the box, and is worked
// out once, not for every picture (#2001). The work is counted, not timed: with the checks of the standard library on,
// it takes some thirty times as long (#2295).
TEST_CASE("tutorial box: a heading of an author stays in the box and costs little (needs MOO2_LBX_DIR)",
          "[ui][tutorial][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto art = ui::load_metal_art(assets);
    REQUIRE(art);
    const auto marks = ui::load_tutorial_mark_art(assets);
    REQUIRE(marks);
    std::string signs;
    for (int k = 0; k < 8; ++k) {
        signs += "\"WWWW\" ";
    }
    for (const std::string& title : {std::string(4000, 'W') + " 1/5", signs + " 1/5"}) {
        ui::TutorialLayer layer;
        layer.set_art(*art, *marks);
        ui::TutorialBox box;
        box.title = title;
        box.text = "Text.";
        box.buttons = {"Next", "End guide"};
        ui::Surface surface;
        surface.set_palette((*art)->palette);
        layer.show(box, surface.pixels().size(), {});
        for (int k = 0; k < 40; ++k) {
            layer.draw(surface);
        }
        // Once, by halving (13 widths for 4004 letters). For every picture it would be 40 times as many,
        // letter by letter some 4000.
        CHECK(layer.title_measures() > 0);
        CHECK(layer.title_measures() <= 16);
        const auto at = layer.layout();
        REQUIRE(at);
        int outside = 0;
        for (std::int32_t y = 0; y < surface.height(); ++y) {
            for (std::int32_t x = 0; x < surface.width(); ++x) {
                outside += at->box.contains({x, y}) || surface.pixels().at({x, y}) == 0 ? 0 : 1;
            }
        }
        CHECK(outside == 0);
    }
}
