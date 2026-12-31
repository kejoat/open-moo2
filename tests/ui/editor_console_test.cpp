// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The page of the campaign editor that shows all of a map at once (#1726), without game data: on a canvas of every
// width, with the mouse alone and with the keys alone. Pictures, room and contrast: editor_console_data_test.cpp.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <set>
#include <string>
#include <vector>

#include "../../src/ui/src/editor_places.hpp"
#include "editor_desk.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/console_frame.hpp"

using namespace openmoo2;
using namespace openmoo2::test;
using editor::Card;
using editor::FieldKind;

namespace {

// From the smallest window to 32:9, with the edges of the three widths.
constexpr std::array<render::Size, 14> kCanvases{{{640, 480},
                                                  {640, 600},
                                                  {854, 480},
                                                  {958, 540},
                                                  {960, 540},
                                                  {1024, 768},
                                                  {1280, 720},
                                                  {1366, 768},
                                                  {1598, 900},
                                                  {1600, 900},
                                                  {1720, 720},
                                                  {1920, 540},
                                                  {2560, 720},
                                                  {3840, 1080}}};

// The switch for larger boxes, off again at the end.
struct LargeBoxes {
    explicit LargeBoxes(bool on) {
        AccessSettings access;
        access.large_boxes = on;
        set_access_look(access);
    }
    ~LargeBoxes() { set_access_look({}); }
    LargeBoxes(const LargeBoxes&) = delete;
    LargeBoxes& operator=(const LargeBoxes&) = delete;
    LargeBoxes(LargeBoxes&&) = delete;
    LargeBoxes& operator=(LargeBoxes&&) = delete;
};

// The desk with its large page open.
struct Console : Desk {
    explicit Console(render::Size canvas = {1280, 720}, EditorPage from = EditorPage::tasks,
                     Language language = Language::english)
        : Desk(language) {
        fields.stack.set_canvas(canvas, {.now = true});
        while (screen->page() != from) {
            press(kNext);
        }
        press(kConsole);
        top();
        REQUIRE(screen->page() == EditorPage::console);
    }
    // Another screen may be open now.
    void top() {
        screen = dynamic_cast<EditorScreen*>(fields.stack.top());
        REQUIRE(screen != nullptr);
    }
    void fill() {
        editor::Plan full = plan();
        full.rivals.push_back({.id = "b", .race = 1});
        for (std::size_t c = 1; c < editor::kMostTasks; ++c) {
            full.tasks.push_back(*editor::new_task(static_cast<Card>(c), full, desk->work->galaxy(), false));
            full.tasks.back().until = 999;
        }
        REQUIRE(desk->work->change("full", full).empty());
    }
};

bool apart(const render::Rect& a, const render::Rect& b) {
    return a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y;
}

}  // namespace

TEST_CASE("editor, large page: every part has its place on every canvas", "[ui][editor][console]") {
    for (const bool large : {false, true}) {
        const LargeBoxes boxes(large);
        for (const render::Size canvas : kCanvases) {
            Console d(canvas);
            d.fill();
            CHECK(d.fields.stack.picture_size() == canvas);
            for (int view = 0; view < 3; ++view) {
                d.fields.key(Key::page_down);
                // Each goal's first field opened once: its answer has a place, too.
                for (int task = 0; task < static_cast<int>(editor::kMostTasks); ++task) {
                    if (d.has(kFieldOfTask + 10 * task + 1)) {
                        d.click(kFieldOfTask + 10 * task + 1);
                    }
                    const auto all = d.screen->spots();
                    for (std::size_t i = 0; i < all.size(); ++i) {
                        const render::Rect a = all[i].rect;
                        INFO("canvas " << canvas.w << " x " << canvas.h << (large ? ", larger" : "") << ", view "
                                       << static_cast<int>(d.screen->view()) << ", spot " << all[i].id << " at " << a.x
                                       << ", " << a.y << ", " << a.w << " x " << a.h);
                        CHECK((a.w > 0 && a.h > 0 && a.x >= 0 && a.y >= 0 && a.x + a.w <= canvas.w &&
                               a.y + a.h <= canvas.h));
                        for (std::size_t k = i + 1; k < all.size(); ++k) {
                            INFO("and " << all[k].id);
                            CHECK(apart(a, all[k].rect));
                        }
                    }
                    if (!d.has(kFieldOfTask)) {  // a star was asked for: back to the goals
                        break;
                    }
                }
            }
        }
    }
}

TEST_CASE("editor, large page: one thing, two or all of them, by the width", "[ui][editor][console]") {
    const auto seen = [](const Console& d) { return std::array{d.has(kMap), d.has(kFieldOfTask), d.has(kArea)}; };
    using Seen = std::array<bool, 3>;
    Console narrow({958, 540});
    CHECK(seen(narrow) == Seen{false, true, false});
    narrow.click(kTab);
    CHECK(seen(narrow) == Seen{true, false, false});
    narrow.click(kTab + 2);
    CHECK(seen(narrow) == Seen{false, false, true});
    CHECK(narrow.screen->takes_text());
    Console middle({960, 540});
    CHECK(seen(middle) == Seen{true, true, false});
    CHECK_FALSE(middle.has(kTab));
    middle.click(kTab + 2);
    CHECK(seen(middle) == Seen{true, false, true});
    Console wide({1600, 900});
    CHECK(seen(wide) == Seen{true, true, true});
    CHECK_FALSE(wide.has(kTab + 1));
}

TEST_CASE("editor, large page: lines are never longer than about ninety letters", "[ui][editor][console]") {
    for (const render::Size canvas : kCanvases) {
        Console d(canvas, EditorPage::words);
        REQUIRE(d.screen->focus() == kArea);
        // A larger canvas does not only make longer lines: letters or panel grow with it.
        d.fields.ctrl('a');
        std::string text;
        while (text.size() < 1300) {
            text += "Our probes have found an old gate, and the neighbours know it, too. ";
        }
        d.fields.clipboard = text;
        d.fields.ctrl('v');
        const render::Rect area = d.spot(kArea).rect;
        const std::int32_t height = canvas.w < 1280 ? 7 : canvas.w < 1920 ? 8 : 9;
        std::size_t longest = 0;
        for (const TextLine& line : text_lines(d.plan().begin, area.w - 8, ReadingFont(height).measure())) {
            longest = std::max(longest, line.to - line.from);
        }
        INFO("canvas " << canvas.w << " x " << canvas.h);
        CHECK(longest <= 98);
        CHECK(longest >= 36);
    }
}

TEST_CASE("editor, large page: Tab reaches everything once and comes back", "[ui][editor][console]") {
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{1280, 720}, render::Size{1920, 540}}) {
        Console d(canvas);
        d.screen->own_size_room(true, false, 0);
        for (int view = 0; view < 3; ++view) {
            const int first = d.screen->focus();
            std::set<int> reached;
            int steps = 0;
            do {
                reached.insert(d.screen->focus());
                d.fields.key(Key::tab);
                ++steps;
            } while (d.screen->focus() != first && steps < 200);
            INFO("canvas " << canvas.w << ", view " << static_cast<int>(d.screen->view()));
            CHECK(steps < 200);
            for (const EditorScreen::Spot& s : d.screen->spots()) {
                INFO("spot " << s.id);
                CHECK(reached.contains(s.id) == s.enabled);
            }
            d.fields.key(Key::tab, true);
            CHECK(d.screen->focus() != first);
            d.fields.key(Key::page_down);
        }
        d.fields.key(Key::escape);
        d.top();
        CHECK(d.screen->page() == EditorPage::tasks);
        CHECK(d.left == 0);
    }
}

TEST_CASE("editor, large page: a place for a goal, also where the map is not beside it", "[ui][editor][console]") {
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{1280, 720}}) {
        const bool narrow = canvas.w < kConsoleMiddle;
        Console d(canvas);
        // With the mouse: the card, the star, its name, back to the goals.
        d.click(kCard + 1);
        REQUIRE(d.plan().tasks.size() == 2);
        REQUIRE(d.has(kMap));
        CHECK(d.has(kFieldOfTask) == !narrow);
        const editor::GalaxyFacts& galaxy = d.desk->work->galaxy();
        const int star = d.plan().tasks[1].star;
        int other = -1;
        for (int s = 0; s < static_cast<int>(galaxy.stars.size()); ++s) {
            const editor::StarFact& f = galaxy.stars[static_cast<std::size_t>(s)];
            other = s != star && f.can_be_settled() && f.home < 0 ? s : other;
        }
        d.fields.click(star_map_at(galaxy, d.spot(kMap).rect, other));
        CHECK(d.plan().tasks[1].star == other);
        d.click(kStarName);
        d.fields.ctrl('a');
        d.fields.type("Lighthouse");
        CHECK(d.plan().tasks[1].name == "Lighthouse");
        if (narrow) {
            d.click(kTab + 1);
            CHECK(d.has(kFieldOfTask + 10));
        }
        // With the keys: from the star's field to its name.
        d.tab_to(kFieldOfTask + 11);
        const auto all = d.screen->spots();
        const auto field = std::ranges::find_if(all, [](const auto& s) { return s.label == "Lighthouse"; });
        REQUIRE(field != all.end());
        d.press(field->id);
        CHECK(d.screen->focus() == kStarName);
        d.fields.ctrl('a');
        d.fields.type("Beacon");
        CHECK(d.plan().tasks[1].name == "Beacon");
        CHECK(d.can_be_played());
    }
}

TEST_CASE("editor, large page: its keys do what they say", "[ui][editor][console]") {
    Console d({1280, 720});
    CHECK_FALSE(d.spot(kUndo).enabled);
    CHECK_FALSE(d.spot(kRedo).enabled);
    d.click(kCard);
    CHECK(d.plan().tasks.size() == 2);
    d.click(kUndo);
    CHECK(d.plan().tasks.size() == 1);
    d.click(kRedo);
    CHECK(d.plan().tasks.size() == 2);
    d.click(kRemoveTask);
    CHECK(d.plan().tasks.size() == 1);
    d.press(kRemoveTask);
    CHECK(d.plan().tasks.empty());
    CHECK_FALSE(d.spot(kRemoveTask).enabled);
    CHECK_FALSE(d.spot(kPlay).enabled);
    CHECK(d.screen->focus() != kRemoveTask);  // the keys stand on something that can be pressed
    d.fields.ctrl('z');
    d.click(kShow);
    CHECK(d.shown == 1);
    d.click(kPlay);
    CHECK(d.played == 1);
    // Words that are typed here are those of the guide's page, and undo is one for both.
    d.click(kTab + 2);
    d.click(kArea);
    d.fields.ctrl('a');
    d.fields.type("One");
    d.fields.key(Key::enter);
    d.fields.type("Two");
    CHECK(d.plan().begin == "One\nTwo");
    d.click(kBack);
    d.top();
    CHECK(d.screen->page() == EditorPage::tasks);
    d.fields.ctrl('z');
    CHECK(d.plan().begin != "One\nTwo");
}

TEST_CASE("editor, large page: it asks for a size of its own, and Zoom changes it", "[ui][editor][console]") {
    Console d({1280, 720});
    REQUIRE(d.fields.stack.own_size() == OwnSize{kConsoleLeast, 0});
    // Nothing is left until the app has said so.
    CHECK_FALSE(d.spot(kZoom).enabled);
    d.fields.stack.own_size_room(true, true, 0);
    d.click(kZoom + 1);
    CHECK(d.fields.stack.own_size()->finer == 1);
    d.fields.ctrl('+');
    d.fields.ctrl('+');
    CHECK(d.fields.stack.own_size()->finer == -1);
    d.fields.ctrl('-');
    CHECK(d.fields.stack.own_size()->finer == 0);
    d.fields.stack.own_size_room(false, true, 0);
    d.fields.ctrl('+');
    CHECK(d.fields.stack.own_size()->finer == 0);
    // The guide has none.
    d.click(kBack);
    CHECK_FALSE(d.fields.stack.own_size().has_value());
}

TEST_CASE("editor, frame of the large page: its parts fill the canvas and grow with it", "[ui][console]") {
    for (const render::Size canvas : kCanvases) {
        for (const std::int32_t panel : {0, 320, 734}) {
            if (panel > canvas.w / 2) {
                continue;
            }
            const ConsoleFrame frame{canvas, panel};
            INFO("canvas " << canvas.w << " x " << canvas.h << ", panel " << panel);
            const render::Rect work = frame.work(), side = frame.side();
            CHECK(work.x == ConsoleFrame::kPipe);
            CHECK(work.y + work.h + ConsoleFrame::kBar == canvas.h);
            CHECK(work.x + work.w + (panel > 0 ? ConsoleFrame::kDivider + panel : 0) + ConsoleFrame::kPipe == canvas.w);
            CHECK(side.x + side.w == canvas.w - ConsoleFrame::kPipe);
            std::int32_t right = 0;
            for (std::size_t k = 0; k < kConsoleKeys; ++k) {
                const render::Rect key = frame.key(k), word = frame.word(k), held = frame.word(k, true);
                CHECK(key.x >= right);
                right = key.x + key.w;
                CHECK((word.w >= 48 && word.h == held.h && held.y > word.y));
                CHECK((word.y >= key.y && word.y + word.h <= key.y + key.h));
                // As much wider as the canvas: a sixth of it for each.
                CHECK(word.w >= 48 + (canvas.w - 640) / 6 - 2);
            }
            CHECK(frame.go().x >= right);
            CHECK(frame.go().x + frame.go().w <= canvas.w);
            for (const std::int32_t title : {0, 100, 5000}) {
                const render::Rect plate = frame.plate(title);
                CHECK((plate.x > 60 && plate.x + plate.w < work.x + work.w && plate.w >= 48));
            }
        }
    }
}

// ---- what the review found
// -------------------------------------------------------------------------------------------

namespace {

// Another canvas, as after Zoom or when the window gets another size.
void resize(Console& d, render::Size canvas) {
    d.fields.stack.set_canvas(canvas, {.now = true});
}

void press_with(Console& d, char sign, bool ctrl, bool alt) {
    InputEvent e;
    e.key = Key::character;
    e.character = sign;
    e.ctrl = ctrl;
    e.alt = alt;
    d.fields.stack.handle(e);
}

}  // namespace

TEST_CASE("editor, large page: what the keys are at stays in sight on another canvas", "[ui][editor][console]") {
    // The words, by Zoom from two columns to one, then by a smaller window.
    Console words({1720, 720});
    words.click(kArea);
    for (const render::Size canvas : {render::Size{1148, 480}, render::Size{854, 480}, render::Size{640, 480}}) {
        resize(words, canvas);
        INFO("canvas " << canvas.w);
        CHECK(words.has(kArea));
        const std::size_t before = words.plan().begin.size();
        words.fields.type("Q");
        CHECK(words.plan().begin.size() == before + 1);
        CHECK(words.screen->takes_text());
    }
    // The map beside the goals, then only one of them.
    Console map({960, 540});
    map.click(kCard + 1);
    map.tab_to(kMap);
    const int star = map.plan().tasks[1].star;
    resize(map, {854, 480});
    CHECK(map.has(kMap));
    map.fields.key(Key::left);
    CHECK(map.plan().tasks[1].star == star);  // an arrow only goes round
}

TEST_CASE("editor, large page: no way to a canvas leaves the keys at a part that is not drawn",
          "[ui][editor][console]") {
    constexpr std::array<render::Size, 4> kSizes{{{640, 480}, {960, 540}, {1280, 720}, {1720, 720}}};
    for (const render::Size from : kSizes) {
        for (const render::Size to : kSizes) {
            Console d(from);
            d.click(kCard + 1);
            d.screen->own_size_room(true, true, 0);
            for (int view = 0; view < 3; ++view) {
                d.fields.key(Key::page_down);
                const auto all = d.screen->spots();
                for (const EditorScreen::Spot& s : all) {
                    if (!s.enabled || !d.has(s.id)) {
                        continue;
                    }
                    const ConsoleView before = d.screen->view();
                    d.tab_to(s.id);
                    resize(d, to);
                    INFO(from.w << " to " << to.w << ", view " << static_cast<int>(before) << ", spot " << s.id
                                << ", now at " << d.screen->focus());
                    CHECK(d.has(d.screen->focus()));
                    resize(d, from);
                    CHECK(d.has(d.screen->focus()));
                    while (d.screen->view() != before) {
                        d.fields.key(Key::page_down);
                    }
                }
            }
        }
    }
}

TEST_CASE("editor: undo that takes away what the keys are at leaves them at something else", "[ui][editor][console]") {
    const auto check = [](Desk& d) {
        d.click(kCard + 1);
        REQUIRE(d.plan().tasks.size() == 2);
        d.tab_to(kStarName);
        for (int n = 0; n < 5 && d.plan().tasks.size() == 2; ++n) {
            d.fields.ctrl('z');
        }
        REQUIRE(d.plan().tasks.size() == 1);
        INFO("the keys are at " << d.screen->focus());
        CHECK(d.has(d.screen->focus()));
        CHECK_FALSE(d.screen->takes_text());
    };
    Desk guide;
    while (guide.screen->page() != EditorPage::tasks) {
        guide.press(kNext);
    }
    check(guide);
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{1280, 720}}) {
        Console d(canvas);
        check(d);
    }
}

TEST_CASE("editor, large page: a text with room for all of its lines begins with the first", "[ui][editor][console]") {
    Desk d;
    d.fields.stack.set_canvas({1280, 720}, {.now = true});
    editor::Plan plan = d.plan();
    plan.begin.clear();
    for (int line = 0; line < 25; ++line) {
        plan.begin += line == 0 ? "first" : "\nline";
    }
    REQUIRE(d.desk->work->change("long", plan).empty());
    while (d.screen->page() != EditorPage::words) {
        d.press(kNext);
    }
    d.press(kConsole);
    d.screen = dynamic_cast<EditorScreen*>(d.fields.stack.top());
    REQUIRE(d.screen != nullptr);
    render::Rect area = d.spot(kArea).rect;
    d.fields.click({area.x + 4, area.y + 6});
    d.fields.type("A");
    CHECK(d.plan().begin.starts_with("Afirst"));
    // A smaller window: the cursor at the end of the text stays in sight, in the last row.
    d.fields.key(Key::end, false, true);
    d.fields.stack.set_canvas({854, 480}, {.now = true});
    area = d.spot(kArea).rect;
    d.fields.click({area.x + area.w - 4, area.y + area.h - 8});
    d.fields.type("Z");
    CHECK(d.plan().begin.ends_with("lineZ"));
}

TEST_CASE("editor: a click into a long text stays at its line, in the guide and on the large page (#2571)",
          "[ui][editor][console]") {
    for (const bool large : {false, true}) {
        INFO("large page " << large);
        Desk d;
        if (large) {
            d.fields.stack.set_canvas({1280, 720}, {.now = true});
        }
        editor::Plan plan = d.plan();
        plan.begin = "line 0";
        for (int line = 1; line < 40; ++line) {
            plan.begin += "\nline " + std::to_string(line);
        }
        REQUIRE(d.desk->work->change("long", plan).empty());
        while (d.screen->page() != EditorPage::words) {
            d.press(kNext);
        }
        if (large) {
            d.press(kConsole);
            d.screen = dynamic_cast<EditorScreen*>(d.fields.stack.top());
            REQUIRE(d.screen != nullptr);
        }
        d.tab_to(kUndo);  // the keys are somewhere else, and the text shows its first lines
        const render::Rect area = d.spot(kArea).rect;
        for (int n = 0; n < 60; ++n) {
            ui::InputEvent wheel;
            wheel.type = ui::InputEvent::Type::mouse_wheel;
            wheel.pos = {area.x + 8, area.y + 8};
            wheel.wheel = 1;
            d.fields.stack.handle(wheel);
        }
        d.fields.click({area.x + 4, area.y + 6});
        d.fields.type("X");
        CHECK(d.plan().begin.starts_with("Xline 0\n"));
        d.tab_to(kUndo);
        d.tab_to(kArea);
        d.fields.type("Y");
        CHECK(d.plan().begin.ends_with("line 39Y"));
    }
}

TEST_CASE("editor, large page: larger boxes keep the line at the end of a long text in sight (#1920)",
          "[ui][editor][console]") {
    Desk d;
    d.fields.stack.set_canvas({1280, 720}, {.now = true});
    editor::Plan plan = d.plan();
    plan.begin.clear();
    for (int line = 0; line < 40; ++line) {
        plan.begin += line == 0 ? "first" : "\nline";
    }
    REQUIRE(d.desk->work->change("long", plan).empty());
    while (d.screen->page() != EditorPage::words) {
        d.press(kNext);
    }
    d.press(kConsole);
    d.screen = dynamic_cast<EditorScreen*>(d.fields.stack.top());
    REQUIRE(d.screen != nullptr);
    render::Rect area = d.spot(kArea).rect;
    // The wheel to the end of the text, and the cursor at the end of its last line.
    for (int n = 0; n < 60; ++n) {
        ui::InputEvent wheel;
        wheel.type = ui::InputEvent::Type::mouse_wheel;
        wheel.pos = {area.x + 8, area.y + 8};
        wheel.wheel = -1;
        d.fields.stack.handle(wheel);
    }
    d.fields.click({area.x + area.w - 4, area.y + area.h - 8});
    AccessSettings large;
    large.large_boxes = true;
    ui::set_access_look(large);
    area = d.spot(kArea).rect;
    d.fields.click({area.x + area.w - 4, area.y + area.h - 8});
    d.fields.type("Z");
    ui::set_access_look({});
    CHECK(d.plan().begin.ends_with("lineZ"));
}

TEST_CASE("editor, large page: a goal can be removed only where it is in sight", "[ui][editor][console]") {
    for (const render::Size canvas : {render::Size{854, 480}, render::Size{1280, 720}}) {
        Console d(canvas);
        CHECK(d.spot(kRemoveTask).enabled);
        d.click(kTab + 2);
        CHECK_FALSE(d.spot(kRemoveTask).enabled);
        d.click(kRemoveTask);
        CHECK(d.plan().tasks.size() == 1);
    }
    CHECK(Console({1600, 900}, EditorPage::words).spot(kRemoveTask).enabled);  // both stand side by side
}

TEST_CASE("editor: a digit, + or - with Ctrl or Alt changes no goal", "[ui][editor][console]") {
    const auto check = [](auto& d) {
        d.tab_to(kFieldOfTask + 1);  // how many systems
        const int count = d.plan().tasks[0].count;
        for (const char sign : {'5', '+', '-'}) {
            for (const bool ctrl : {false, true}) {
                InputEvent e;
                e.key = Key::character;
                e.character = sign;
                e.ctrl = ctrl;
                e.alt = !ctrl;
                d.fields.stack.handle(e);
                INFO((ctrl ? "Ctrl + " : "Alt + ") << sign);
                CHECK(d.plan().tasks[0].count == count);
            }
        }
        d.fields.type("+");
        CHECK(d.plan().tasks[0].count == count + 1);
    };
    Desk guide;
    while (guide.screen->page() != EditorPage::tasks) {
        guide.press(kNext);
    }
    check(guide);
    Console d;
    check(d);
}

TEST_CASE("editor, large page: Zoom counts from the size the window really has", "[ui][editor][console]") {
    Console d({1280, 720});
    d.fields.stack.own_size_room(true, true, 0);
    press_with(d, '-', true, false);
    press_with(d, '-', true, false);
    REQUIRE(d.fields.stack.own_size()->finer == 2);
    // A smaller window has none of the two finer steps: the next press makes it larger at once.
    d.fields.stack.own_size_room(true, false, 0);
    CHECK(d.fields.stack.own_size()->finer == 0);
    press_with(d, '+', true, false);
    CHECK(d.fields.stack.own_size()->finer == -1);
}
