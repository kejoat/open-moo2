// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The screen framework every M3+ screen uses (docs/design/ui-screens.md): routing, transitions, drawing order.
#include "openmoo2/ui/screen_stack.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "click_parts.hpp"
#include "openmoo2/ui/garrison_box.hpp"
#include "openmoo2/ui/help_window.hpp"
#include "openmoo2/ui/leader_notice_screen.hpp"
#include "openmoo2/ui/map_boxes.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/planets_list_screen.hpp"
#include "openmoo2/ui/research_help.hpp"
#include "openmoo2/ui/run_status_screen.hpp"
#include "openmoo2/ui/turn_note.hpp"

using namespace openmoo2;

namespace {

// What the test screens were asked to do, in order.
struct Log {
    std::vector<std::string> lines;
};

// Records what happens to it; answers key 'p' with a push, escape with pop, 'r' with replace, 'q' with quit.
class FakeScreen final : public ui::Screen {
public:
    FakeScreen(std::string name, Log& log, bool opaque, std::uint8_t colour)
        : name_(std::move(name)), log_(&log), opaque_(opaque), colour_(colour) {}
    ~FakeScreen() override { log_->lines.push_back(name_ + " destroyed"); }
    [[nodiscard]] std::string_view name() const noexcept override { return name_; }
    [[nodiscard]] bool opaque() const noexcept override { return opaque_; }
    ui::Transition handle(const ui::InputEvent& e) override {
        log_->lines.push_back(name_ + " got input");
        if (e.key == ui::Key::escape) {
            return ui::Transition::pop();
        }
        if (e.key == ui::Key::character && e.character == 'p') {
            return ui::Transition::push(std::make_unique<FakeScreen>(name_ + "+popup", *log_, false, 77));
        }
        if (e.key == ui::Key::character && e.character == 'r') {
            return ui::Transition::replace(std::make_unique<FakeScreen>("replacement", *log_, true, 55));
        }
        if (e.key == ui::Key::character && e.character == 's') {
            return ui::Transition::restart(std::make_unique<FakeScreen>("new base", *log_, true, 11),
                                           std::make_unique<FakeScreen>("over it", *log_, false, 12));
        }
        if (e.key == ui::Key::character && e.character == 'q') {
            return ui::Transition::quit();
        }
        return ui::Transition::stay();
    }
    ui::Transition tick() override {
        log_->lines.push_back(name_ + " tick");
        return ui::Transition::stay();
    }
    void draw(ui::Surface& s) override {
        log_->lines.push_back(name_ + " drawn");
        if (opaque_) {
            s.fill(colour_);
        } else {
            s.pixels().put({1, 1}, colour_);
        }
    }

private:
    std::string name_;
    Log* log_;
    bool opaque_;
    std::uint8_t colour_;
};

// A key press.
ui::InputEvent key(ui::Key k, char c = 0) {
    ui::InputEvent e;
    e.key = k;
    e.character = c;
    return e;
}

}  // namespace

TEST_CASE("screen stack: input and ticks go to the top screen only", "[ui][screens]") {
    Log log;
    ui::ScreenStack stack;
    stack.push(std::make_unique<FakeScreen>("map", log, true, 5));
    stack.handle(key(ui::Key::character, 'p'));
    REQUIRE(stack.size() == 2);
    log.lines.clear();
    stack.handle(key(ui::Key::character, 'x'));
    stack.tick();
    CHECK(log.lines == std::vector<std::string>{"map+popup got input", "map+popup tick"});
}

TEST_CASE("screen stack: drawing starts at the highest opaque screen", "[ui][screens]") {
    Log log;
    ui::ScreenStack stack;
    stack.push(std::make_unique<FakeScreen>("under", log, true, 4));
    stack.push(std::make_unique<FakeScreen>("map", log, true, 5));
    stack.push(std::make_unique<FakeScreen>("popup", log, false, 77));
    ui::Surface surface;
    log.lines.clear();
    stack.draw(surface);
    CHECK(log.lines == std::vector<std::string>{"map drawn", "popup drawn"});
    CHECK(surface.pixels().at({0, 0}) == 5);
    CHECK(surface.pixels().at({1, 1}) == 77);
}

namespace {

// A menu that gives its place to a page, or a page that takes it.
class PlaceScreen final : public ui::Screen {
public:
    PlaceScreen(std::string name, Log& log, bool opaque, bool gives, bool takes)
        : name_(std::move(name)), log_(&log), opaque_(opaque), gives_(gives), takes_(takes) {}
    [[nodiscard]] std::string_view name() const noexcept override { return name_; }
    [[nodiscard]] bool opaque() const noexcept override { return opaque_; }
    [[nodiscard]] bool gives_place() const noexcept override { return gives_; }
    [[nodiscard]] bool takes_menu_place() const noexcept override { return takes_; }
    ui::Transition handle(const ui::InputEvent& /*e*/) override { return ui::Transition::pop(); }
    void draw(ui::Surface& /*s*/) override { log_->lines.push_back(name_ + (place_taken() ? " without panel" : "")); }

private:
    std::string name_;
    Log* log_;
    bool opaque_;
    bool gives_;
    bool takes_;
};

}  // namespace

TEST_CASE("screen stack: a page of settings stands in the place of the menu below it (#540)", "[ui][screens]") {
    Log log;
    ui::ScreenStack stack;
    ui::Surface surface;
    const auto drawn = [&] {
        log.lines.clear();
        stack.draw(surface);
        return log.lines;
    };
    using Lines = std::vector<std::string>;
    stack.push(std::make_unique<PlaceScreen>("map", log, true, false, false));
    stack.push(std::make_unique<PlaceScreen>("menu", log, false, true, false));
    stack.push(std::make_unique<PlaceScreen>("page", log, false, false, true));
    CHECK(drawn() == Lines{"map", "page"});
    CHECK(stack.has("menu"));
    // A help box over the page changes nothing; closing brings the menu back.
    stack.push(std::make_unique<PlaceScreen>("box", log, false, false, false));
    CHECK(drawn() == Lines{"map", "page", "box"});
    stack.handle(key(ui::Key::escape));
    stack.handle(key(ui::Key::escape));
    CHECK(drawn() == Lines{"map", "menu"});
    CHECK_FALSE(stack.has("page"));
    // Another box over the menu leaves it visible; a menu that fills the screen is told instead.
    stack.push(std::make_unique<PlaceScreen>("question", log, false, false, false));
    CHECK(drawn() == Lines{"map", "menu", "question"});
    ui::ScreenStack full;
    full.push(std::make_unique<PlaceScreen>("options", log, true, true, false));
    full.push(std::make_unique<PlaceScreen>("page", log, false, false, true));
    log.lines.clear();
    full.draw(surface);
    CHECK(log.lines == Lines{"options without panel", "page"});
}

TEST_CASE("screen stack: pop, replace and quit are applied after the handler returns", "[ui][screens]") {
    Log log;
    ui::ScreenStack stack;
    stack.push(std::make_unique<FakeScreen>("map", log, true, 5));
    stack.handle(key(ui::Key::character, 'r'));
    REQUIRE(stack.size() == 1);
    CHECK(stack.top()->name() == "replacement");
    CHECK(log.lines == std::vector<std::string>{"map got input", "map destroyed"});
    CHECK_FALSE(stack.finished());
    stack.handle(key(ui::Key::character, 'q'));
    CHECK(stack.finished());
    CHECK(stack.size() == 1);  // quitting keeps the screens; the app ends the loop
}

TEST_CASE("screen stack: restart closes every screen and starts with a new one (#236)", "[ui][screens]") {
    Log log;
    ui::ScreenStack stack;
    stack.push(std::make_unique<FakeScreen>("map", log, true, 5));
    stack.push(std::make_unique<FakeScreen>("menu", log, false, 6));
    log.lines.clear();
    stack.handle(key(ui::Key::character, 's'));
    CHECK(log.lines == std::vector<std::string>{"menu got input", "menu destroyed", "map destroyed"});
    REQUIRE(stack.size() == 2);
    CHECK(stack.top()->name() == "over it");
    stack.handle(key(ui::Key::escape));
    CHECK(stack.top()->name() == "new base");
}

TEST_CASE("screen stack: closing the last screen finishes, an empty stack draws black", "[ui][screens]") {
    Log log;
    ui::ScreenStack stack;
    CHECK(stack.finished());
    stack.push(std::make_unique<FakeScreen>("map", log, true, 5));
    CHECK_FALSE(stack.finished());
    stack.handle(key(ui::Key::escape));
    CHECK(stack.empty());
    CHECK(stack.finished());
    ui::Surface surface;
    surface.fill(9);
    stack.draw(surface);
    CHECK(surface.pixels().at({3, 3}) == 0);
    stack.handle(key(ui::Key::escape));  // no screen: ignored
}

TEST_CASE("surface: clip limited to the screen, palette parts replace colours", "[ui][surface]") {
    ui::Surface s;
    s.set_clip({-5, -1, 700, 500});
    REQUIRE(s.clip());
    CHECK(*s.clip() == render::ClipRect{0, 0, 639, 479});
    s.clear_clip();
    CHECK_FALSE(s.clip());
    formats::PalettePart part;
    part.start = 254;
    part.colours = {{63, 0, 0}, {0, 63, 0}, {0, 0, 63}};  // the third one lies past colour 255: ignored
    s.apply(part);
    CHECK(s.palette()[254] == formats::Vga6{63, 0, 0});
    CHECK(s.palette()[255] == formats::Vga6{0, 63, 0});
    CHECK(s.rgb_palette().colors[255] == formats::Rgb{0, 255, 0});
}

TEST_CASE("screen stack: a fading transition fades out, switches, fades in, and ignores input meanwhile",
          "[ui][screens]") {
    Log log;
    ui::ScreenStack stack;
    stack.push(std::make_unique<FakeScreen>("a", log, true, 5));
    CHECK(stack.fade_level() == 10);
    // a screen asking for a fade: use apply through a replace with fading
    struct Fader final : ui::Screen {
        [[nodiscard]] std::string_view name() const noexcept override { return "fader"; }
        ui::Transition handle(const ui::InputEvent&) override {
            return ui::Transition::replace(std::make_unique<FakeScreen>("b", *log, true, 6)).fading(true, true);
        }
        void draw(ui::Surface&) override {}
        Log* log = nullptr;
    };
    auto fader = std::make_unique<Fader>();
    fader->log = &log;
    stack.push(std::move(fader));
    stack.handle(key(ui::Key::character, 'x'));
    CHECK(stack.fading());
    CHECK(stack.top()->name() == "fader");  // still the old screen while it fades out
    CHECK(stack.fade_level() == 9);
    stack.handle(key(ui::Key::character, 'x'));  // ignored
    int ticks = 0;
    while (stack.top()->name() == "fader" && ticks < 100) {
        stack.tick();
        ++ticks;
    }
    CHECK(stack.top()->name() == "b");
    CHECK(ticks >= 17);  // ten steps of 12 / 7 ticks
    CHECK(ticks <= 19);
    while (stack.fading() && ticks < 200) {
        stack.tick();
        ++ticks;
    }
    CHECK(stack.fade_level() == 10);
    CHECK(ticks >= 34);
    CHECK(ticks <= 38);
}

namespace {
// A screen that counts ticks and draws.
class Counter final : public ui::Screen {
public:
    int ticks = 0;
    bool scales = true;
    [[nodiscard]] std::string_view name() const noexcept override { return "counter"; }
    ui::Transition handle(const ui::InputEvent&) override { return ui::Transition::stay(); }
    ui::Transition tick() override {
        ++ticks;
        return ui::Transition::stay();
    }
    [[nodiscard]] bool scales_with_animation_speed() const noexcept override { return scales; }
    void draw(ui::Surface&) override {}
};
}  // namespace

TEST_CASE("screen stack: animation speed scales the top screen's clock", "[ui][screens][settings]") {
    ui::ScreenStack stack;
    auto screen = std::make_unique<Counter>();
    Counter* c = screen.get();
    stack.push(std::move(screen));
    stack.set_animation_speed(200);
    for (int i = 0; i < 10; ++i) {
        stack.tick();
    }
    CHECK(c->ticks == 20);
    stack.set_animation_speed(50);
    c->ticks = 0;
    for (int i = 0; i < 10; ++i) {
        stack.tick();
    }
    CHECK(c->ticks == 5);
    c->scales = false;  // a video keeps its own time
    c->ticks = 0;
    for (int i = 0; i < 10; ++i) {
        stack.tick();
    }
    CHECK(c->ticks == 10);
}

namespace {
// A screen that asks for a transition on the next input.
class Fader final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "fader"; }
    ui::Transition handle(const ui::InputEvent&) override {
        return ui::Transition::replace(std::make_unique<Counter>()).fading(true, true);
    }
    void draw(ui::Surface&) override {}
};

// Ticks until a faded replace has finished (fade out and in), at most 1000.
int fade_ticks(int speed) {
    ui::ScreenStack stack;
    stack.set_fade_speed(speed);
    stack.push(std::make_unique<Fader>());
    stack.handle(key(ui::Key::character, 'x'));
    int n = 0;
    while (stack.fading() && n < 1000) {
        stack.tick();
        ++n;
    }
    return n;
}
}  // namespace

TEST_CASE("screen stack: fade speed 0 applies transitions at once, 200 halves the fade", "[ui][screens][settings]") {
    const int normal = fade_ticks(100);
    CHECK(normal > 20);
    CHECK(fade_ticks(0) == 0);
    CHECK(fade_ticks(200) < normal * 6 / 10);
    CHECK(fade_ticks(50) > normal * 14 / 10);
}

namespace {
// Remembers the last mouse position; an opaque screen paints its surface with 9, every one a pixel of 5 at (10, 20).
class Probe final : public ui::Screen {
public:
    Probe(bool wide, bool opaque) : wide_(wide), opaque_(opaque) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "probe"; }
    [[nodiscard]] bool wide() const noexcept override { return wide_; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override {
        return most.value_or(Screen::largest_canvas());
    }
    [[nodiscard]] bool opaque() const noexcept override { return opaque_; }
    [[nodiscard]] int pointer_cursor(render::Point p) const noexcept override { return p.x == 10 ? 7 : 1; }
    ui::Transition handle(const ui::InputEvent& e) override {
        at = e.pos;
        return ui::Transition::stay();
    }
    void draw(ui::Surface& s) override {
        if (opaque_) {
            s.fill(9);
        }
        drawn = s.width();
        drawn_rows = s.height();
        s.pixels().put({10, 20}, 5);
        formats::Vga6Palette p = s.palette();
        p[5] = {1, 2, 3};
        s.set_palette(p);
    }
    render::Point at{};
    std::int32_t drawn = 0;
    std::int32_t drawn_rows = 0;
    std::optional<render::Size> most{};  // largest_canvas

private:
    bool wide_;
    bool opaque_;
};

// Mouse events at a canvas position.
ui::InputEvent press_at(render::Point at) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = at;
    return e;
}
}  // namespace

TEST_CASE("screen stack: a wide screen gets the canvas, popups over it a 640 column frame", "[ui][screens][wide]") {
    ui::ScreenStack stack;
    stack.set_canvas_width(855);  // made even
    auto wide = std::make_unique<Probe>(true, true);
    Probe* base = wide.get();
    stack.push(std::move(wide));
    ui::Surface s;
    stack.draw(s);
    CHECK(stack.picture_width() == 854);
    CHECK(s.width() == 854);
    CHECK(base->drawn == 854);
    CHECK(base->canvas_width() == 854);
    stack.handle(press_at({800, 5}));
    CHECK(base->at == render::Point{800, 5});

    auto popup = std::make_unique<Probe>(false, false);
    Probe* p = popup.get();
    p->set_frame_shift(50);
    stack.push(std::move(popup));
    stack.draw(s);
    CHECK(p->drawn == 640);
    CHECK(p->frame_x() == 157);  // (854 - 640) / 2 + 50
    CHECK(s.pixels().at({167, 20}) == 5);
    CHECK(s.pixels().at({166, 20}) == 9);
    CHECK(s.pixels().at({853, 479}) == 9);
    CHECK(s.palette()[5] == formats::Vga6{1, 2, 3});  // what the popup sets reaches the picture
    stack.handle(press_at({167, 20}));
    CHECK(p->at == render::Point{10, 20});
    CHECK(stack.pointer_cursor({167, 20}) == 7);

    stack.set_canvas_width(640);  // the window shrinks while the popup is open
    CHECK(p->frame_x() == 0);
    stack.draw(s);
    CHECK(s.width() == 640);
    CHECK(base->canvas_width() == 640);
    stack.set_canvas_width(1120);
    stack.draw(s);
    CHECK(s.width() == 1120);
    CHECK(s.pixels().at({240 + 50 + 10, 20}) == 5);

    // An opaque screen of the usual size above it: the picture is the original's again.
    auto full = std::make_unique<Probe>(false, true);
    Probe* f = full.get();
    stack.push(std::move(full));
    CHECK(stack.picture_width() == 640);
    stack.draw(s);
    CHECK(s.width() == 640);
    CHECK(f->frame_x() == 0);
    stack.handle(press_at({10, 20}));
    CHECK(f->at == render::Point{10, 20});
}

TEST_CASE("screen stack: a screen without cuts for more rows keeps 480 of them", "[ui][screens][tall]") {
    ui::ScreenStack stack;
    stack.set_canvas({1706, 540});
    auto wide = std::make_unique<Probe>(true, true);
    Probe* base = wide.get();
    stack.push(std::move(wide));
    ui::Surface s;
    stack.draw(s);
    CHECK(stack.picture_size() == render::Size{1280, 480});
    CHECK(s.pixels().size() == render::Size{1280, 480});
    CHECK(base->canvas_width() == 1280);
    CHECK(base->canvas_height() == 480);
    CHECK(base->frame_x() == 0);
    CHECK(base->frame_y() == 0);
    stack.push(std::make_unique<Probe>(false, true));  // a screen of the original's size
    CHECK(stack.picture_size() == render::Size{640, 480});
}

TEST_CASE("screen stack: a tall screen gets the rows, boxes over it a frame in the middle", "[ui][screens][tall]") {
    ui::ScreenStack stack;
    stack.set_canvas({854, 541});
    auto tall = std::make_unique<Probe>(true, true);
    Probe* base = tall.get();
    base->most = render::Size{1280, 600};
    stack.push(std::move(tall));
    ui::Surface s;
    stack.draw(s);
    CHECK(s.pixels().size() == render::Size{854, 541});
    CHECK(base->drawn_rows == 541);
    CHECK(s.pixels().at({853, 540}) == 9);
    stack.handle(press_at({800, 539}));
    CHECK(base->at == render::Point{800, 539});

    // A box of the original's size: 107 columns and 30 rows from the corner, 12 rows further down by its shift.
    auto popup = std::make_unique<Probe>(false, false);
    Probe* p = popup.get();
    p->set_frame_shift(0, 12);
    stack.push(std::move(popup));
    stack.draw(s);
    CHECK(p->drawn == 640);
    CHECK(p->drawn_rows == 480);
    CHECK(p->frame_y() == 42);
    CHECK(s.pixels().at({117, 62}) == 5);
    CHECK(s.pixels().at({117, 61}) == 9);
    CHECK(s.pixels().at({853, 540}) == 9);
    stack.handle(press_at({117, 62}));
    CHECK(p->at == render::Point{10, 20});
    CHECK(stack.pointer_cursor({117, 62}) == 7);

    // A wide box that knows no more than 480 rows: all columns, the rows in the middle.
    auto strip = std::make_unique<Probe>(true, false);
    Probe* w = strip.get();
    stack.push(std::move(strip));
    stack.draw(s);
    CHECK(w->canvas_width() == 854);
    CHECK(w->canvas_height() == 480);
    CHECK(w->drawn == 854);
    CHECK(w->drawn_rows == 480);
    CHECK(w->frame_x() == 0);
    CHECK(w->frame_y() == 30);
    CHECK(s.pixels().at({10, 50}) == 5);
    stack.handle(press_at({10, 50}));
    CHECK(w->at == render::Point{10, 20});

    // The window becomes smaller and larger while they are open; no more than the screen can fill.
    stack.set_canvas({640, 480});
    stack.draw(s);
    CHECK(s.pixels().size() == render::Size{640, 480});
    CHECK(p->frame_y() == 0);
    CHECK(w->frame_y() == 0);
    stack.set_canvas({854, 720});
    stack.draw(s);
    CHECK(s.pixels().size() == render::Size{854, 600});
    CHECK(base->canvas_height() == 600);
}

TEST_CASE("frame position stays inside the canvas", "[ui][wide]") {
    CHECK(ui::frame_top(480, 100) == 0);
    CHECK(ui::frame_top(525, 0) == 22);
    CHECK(ui::frame_top(540, 500) == 60);
    CHECK(ui::frame_top(540, -500) == 0);
    CHECK(ui::frame_left(640, 100) == 0);
    CHECK(ui::frame_left(854, 0) == 107);
    CHECK(ui::frame_left(854, 500) == 214);
    CHECK(ui::frame_left(854, -500) == 0);
}

namespace {
// Two buttons side by side at (100, 50), 20 x 10 each, and the clicks that reached the screen.
class Buttoned final : public ui::Screen {
public:
    Buttoned() {
        picture_.size = {20, 10};
        picture_.coding = render::Sprite::Coding::raw;
        picture_.bytes.assign(200, 33);
    }
    [[nodiscard]] std::string_view name() const noexcept override { return "buttoned"; }
    ui::Transition handle(const ui::InputEvent& e) override {
        if (e.type == ui::InputEvent::Type::mouse_down) {
            clicks.push_back(e.pos);
        }
        return ui::Transition::stay();
    }
    void draw(ui::Surface& s) override { s.fill(9); }
    [[nodiscard]] std::vector<ui::HeldButton> held_buttons() const override {
        return {{.field = {100, 50, 20, 10}, .picture = &picture_, .at = {100, 50}},
                {.field = {120, 50, 20, 10}, .picture = &picture_, .at = {120, 50}, .stays = group}};
    }
    bool group = false;   // the second button is one of a group
    bool helped = false;  // a right click explains
    [[nodiscard]] ui::ScreenHelp help() const override {
        return helped ? ui::help::whole_screen(1, ui::HelpLook::map) : ui::ScreenHelp{};
    }
    std::vector<render::Point> clicks{};

private:
    render::Sprite picture_{};
};
}  // namespace

TEST_CASE("screen stack: a button is drawn pressed while it is held and acts on the release", "[ui][screens]") {
    ui::ScreenStack stack;
    auto screen = std::make_unique<Buttoned>();
    Buttoned& s = *screen;
    stack.push(std::move(screen));
    const auto mouse = [&stack](ui::InputEvent::Type type, render::Point at,
                                ui::MouseButton button = ui::MouseButton::left) {
        ui::InputEvent e;
        e.type = type;
        e.button = button;
        e.pos = at;
        stack.handle(e);
    };
    using Type = ui::InputEvent::Type;
    const auto pressed = [&stack](std::int32_t x) {
        ui::Surface surface;
        stack.draw(surface);
        return surface.pixels().at({x, 55}) == 33;
    };
    mouse(Type::mouse_down, {105, 55});
    CHECK(s.clicks.empty());
    CHECK(pressed(105));
    CHECK_FALSE(pressed(125));
    mouse(Type::mouse_move, {90, 55});  // off the button: released again
    CHECK_FALSE(pressed(105));
    mouse(Type::mouse_move, {125, 55});  // the button under the pointer is the pressed one
    CHECK(pressed(125));
    mouse(Type::mouse_up, {125, 55});
    CHECK(s.clicks == std::vector<render::Point>{{125, 55}});
    CHECK_FALSE(pressed(125));

    mouse(Type::mouse_down, {105, 55});  // let go beside every button: nothing happens
    mouse(Type::mouse_up, {90, 55});
    CHECK(s.clicks.size() == 1);
    mouse(Type::mouse_down, {90, 55});  // beside the buttons and with the right button a press counts at once
    CHECK(s.clicks.size() == 2);
    mouse(Type::mouse_up, {90, 55});
    mouse(Type::mouse_down, {105, 55}, ui::MouseButton::right);
    CHECK(s.clicks.size() == 3);
    CHECK_FALSE(pressed(105));
}

TEST_CASE("screen stack: one of a group stays chosen beside it and counts wherever it is let go", "[ui][screens]") {
    ui::ScreenStack stack;
    auto screen = std::make_unique<Buttoned>();
    Buttoned& s = *screen;
    s.group = true;
    stack.push(std::move(screen));
    const auto mouse = [&stack](ui::InputEvent::Type type, render::Point at) {
        ui::InputEvent e;
        e.type = type;
        e.button = ui::MouseButton::left;
        e.pos = at;
        stack.handle(e);
    };
    using Type = ui::InputEvent::Type;
    const auto pressed = [&stack](std::int32_t x) {
        ui::Surface surface;
        stack.draw(surface);
        return surface.pixels().at({x, 55}) == 33;
    };
    mouse(Type::mouse_down, {125, 55});
    mouse(Type::mouse_move, {90, 55});
    CHECK(pressed(125));
    CHECK(s.clicks.empty());
    mouse(Type::mouse_up, {90, 55});
    CHECK(s.clicks == std::vector<render::Point>{{125, 55}});
    CHECK_FALSE(pressed(125));
    // let go on another button both count
    mouse(Type::mouse_down, {125, 55});
    mouse(Type::mouse_move, {105, 55});
    CHECK(pressed(125));
    CHECK(pressed(105));
    mouse(Type::mouse_up, {105, 55});
    CHECK(s.clicks == std::vector<render::Point>{{125, 55}, {125, 55}, {105, 55}});
    // a press beside the group knows nothing of the last one
    mouse(Type::mouse_down, {105, 55});
    mouse(Type::mouse_up, {90, 55});
    CHECK(s.clicks.size() == 3);
}

TEST_CASE("screen stack: with the original's keys Enter clicks at the pointer and a question has only its letters",
          "[ui][screens]") {
    bool original = false;
    ui::ScreenStack stack;
    stack.set_fade_speed(0);
    stack.set_original_keys([&original] { return original; });
    stack.push(std::make_unique<Buttoned>());
    std::vector<bool> answers;
    const auto ask = [&] {
        stack.push(std::make_unique<ui::ConfirmBoxScreen>(nullptr, nullptr, "?",
                                                          [&answers](bool yes) { answers.push_back(yes); }));
    };
    const auto point = [&stack](render::Point at) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::mouse_move;
        e.pos = at;
        stack.handle(e);
    };
    ask();
    stack.handle(key(ui::Key::escape));
    ask();
    stack.handle(key(ui::Key::enter));
    CHECK(answers == std::vector<bool>{false});  // nobody can have read the question yet
    for (int n = 0; n < ui::kMarkRestTicks; ++n) {
        stack.tick();
    }
    stack.handle(key(ui::Key::enter));
    CHECK(answers == std::vector<bool>{false, true});

    original = true;
    answers.clear();
    ask();
    point({320, 150});
    stack.handle(key(ui::Key::escape));
    stack.handle(key(ui::Key::enter));  // beside both answers
    CHECK(answers.empty());
    point({370, 312});
    stack.handle(key(ui::Key::enter));
    CHECK(answers == std::vector<bool>{false});
    ask();
    stack.handle(key(ui::Key::character, 'y'));
    CHECK(answers == std::vector<bool>{false, true});

    // A notice closes with Escape and a click, not with any other key.
    stack.push(std::make_unique<ui::NoticeBoxScreen>(nullptr, nullptr, "!"));
    stack.handle(key(ui::Key::character, 'x'));
    CHECK(stack.size() == 2);
    stack.handle(key(ui::Key::enter));
    CHECK(stack.size() == 1);
}

namespace {
// Mouse event of the left button.
ui::InputEvent mouse_at(ui::InputEvent::Type type, render::Point at) {
    ui::InputEvent e;
    e.type = type;
    e.button = ui::MouseButton::left;
    e.pos = at;
    return e;
}

// A group that acts when it is let go on what was pressed, as the tax box does.
class Released final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "released"; }
    ui::Transition handle(const ui::InputEvent& e) override {
        if (const auto b = row_.handle(e)) {
            chosen.push_back(*b);
        }
        return ui::Transition::stay();
    }
    void draw(ui::Surface& s) override { s.fill(9); }
    [[nodiscard]] std::vector<ui::HeldButton> held_buttons() const override {
        return {{.field = {100, 50, 20, 10}, .stays = true}, {.field = {120, 50, 20, 10}, .stays = true}};
    }
    std::vector<std::size_t> chosen{};

private:
    ui::ButtonRow row_{{{100, 50, 20, 10}, {120, 50, 20, 10}}};
};

// A list: the whole picture is one field, a bar at the left follows the button itself.
class Listed final : public ui::Screen {
public:
    explicit Listed(int& clicks_) : clicks(&clicks_) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "listed"; }
    ui::Transition handle(const ui::InputEvent& e) override {
        if (e.type == ui::InputEvent::Type::mouse_down) {
            ++*clicks;
        }
        return ui::Transition::stay();
    }
    void draw(ui::Surface& s) override { s.fill(9); }
    [[nodiscard]] std::vector<ui::HeldButton> held_buttons() const override {
        return {{.field = {0, 0, 10, 480}, .own = true}, {.field = {100, 50, 20, 10}}};
    }
    [[nodiscard]] bool drag_from(render::Point press) const override { return press.x < 10; }
    [[nodiscard]] bool ends_turn_at(render::Point at) const override { return at.x >= 500; }
    int* clicks;
};
}  // namespace

TEST_CASE("screen stack: a choice let go beside its group reaches a screen that acts on the release (#227)",
          "[ui][screens]") {
    ui::ScreenStack stack;
    auto screen = std::make_unique<Released>();
    Released& s = *screen;
    stack.push(std::move(screen));
    using Type = ui::InputEvent::Type;
    stack.handle(mouse_at(Type::mouse_down, {125, 55}));
    stack.handle(mouse_at(Type::mouse_move, {300, 200}));
    stack.handle(mouse_at(Type::mouse_up, {300, 200}));
    CHECK(s.chosen == std::vector<std::size_t>{1});
}

namespace {
// Notes the mouse events it gets; the press opens another one on top, as a click that leads into a new screen.
class Opener final : public ui::Screen {
public:
    Opener(Log& log, bool opens) : log_(&log), opens_(opens) {}
    [[nodiscard]] std::string_view name() const noexcept override { return opens_ ? "opener" : "opened"; }
    [[nodiscard]] bool opaque() const noexcept override { return true; }
    ui::Transition handle(const ui::InputEvent& e) override {
        if (e.type == ui::InputEvent::Type::mouse_down) {
            log_->lines.push_back(std::string(name()) + " pressed");
            return opens_ ? ui::Transition::push(std::make_unique<Opener>(*log_, false)) : ui::Transition::stay();
        }
        if (e.type == ui::InputEvent::Type::mouse_up) {
            log_->lines.push_back(std::string(name()) + " released");
        }
        return ui::Transition::stay();
    }
    [[nodiscard]] std::vector<ui::HeldButton> held_buttons() const override {
        return opens_ ? std::vector<ui::HeldButton>{} : std::vector<ui::HeldButton>{{{190, 140, 20, 20}, nullptr, {}}};
    }
    ui::Transition tick() override { return ui::Transition::stay(); }
    void draw(ui::Surface&) override {}

private:
    Log* log_;
    bool opens_;
};
}  // namespace

TEST_CASE("screen stack: a screen that a press on free ground opens is not pressed by the same click (#452)",
          "[ui][screens]") {
    for (const bool original : {false, true}) {  // the same in the Remake and in Classic
        CAPTURE(original);
        Log log;
        ui::ScreenStack stack;
        stack.set_original_keys([original] { return original; });
        stack.push(std::make_unique<Opener>(log, true));
        stack.handle(mouse_at(ui::InputEvent::Type::mouse_down, {200, 150}));
        stack.handle(mouse_at(ui::InputEvent::Type::mouse_up, {200, 150}));
        // Its button under the pointer is not clicked either: in the Remake it only hears that the mouse button was let
        // go; in Classic it opens with the release and hears nothing (#2437).
        CHECK(log.lines == (original ? std::vector<std::string>{"opener pressed"}
                                     : std::vector<std::string>{"opener pressed", "opened released"}));
    }
}

TEST_CASE("screen stack: the button under the pointer counts, wherever the button went down (#227)", "[ui][screens]") {
    bool original = false;
    int clicks = 0;
    ui::ScreenStack stack;
    stack.set_original_keys([&original] { return original; });
    stack.push(std::make_unique<Listed>(clicks));
    using Type = ui::InputEvent::Type;
    const auto slide = [&stack](render::Point from, render::Point to) {
        stack.handle(mouse_at(Type::mouse_down, from));
        stack.handle(mouse_at(Type::mouse_move, to));
        stack.handle(mouse_at(Type::mouse_up, to));
    };
    slide({300, 200}, {105, 55});
    CHECK(clicks == 2);          // the press beside it, then the click
    slide({5, 200}, {105, 55});  // a drag of the bar clicks nothing at its end
    CHECK(clicks == 3);
    slide({5, 200}, {5, 210});  // press and release on one button of the screen's own: one click, not two
    CHECK(clicks == 4);
    original = true;  // the original clicks it
    slide({5, 200}, {105, 55});
    CHECK(clicks == 6);
}

TEST_CASE("screen stack: a second click right after a screen closed does not end the turn in the Remake (#227)",
          "[ui][screens]") {
    bool original = false;
    int clicks = 0;
    ui::ScreenStack stack;
    stack.set_fade_speed(0);
    stack.set_original_keys([&original] { return original; });
    stack.push(std::make_unique<Listed>(clicks));
    using Type = ui::InputEvent::Type;
    const auto click = [&stack](render::Point at) {
        stack.handle(mouse_at(Type::mouse_down, at));
        stack.handle(mouse_at(Type::mouse_up, at));
    };
    // A screen that closes with a click.
    struct Closer final : ui::Screen {
        [[nodiscard]] std::string_view name() const noexcept override { return "closer"; }
        ui::Transition handle(const ui::InputEvent& e) override {
            return e.type == ui::InputEvent::Type::mouse_down ? ui::Transition::pop() : ui::Transition::stay();
        }
        void draw(ui::Surface& s) override { s.fill(1); }
    };
    const auto close = [&] {
        stack.push(std::make_unique<Closer>());
        click({550, 450});
        REQUIRE(stack.size() == 1);
    };
    close();
    CHECK(stack.click_sound({550, 450}) == ui::ClickSound::none);  // what does nothing is not heard (#1917)
    CHECK(stack.click_sound({300, 200}) == ui::ClickSound::field);
    click({550, 450});
    CHECK(clicks == 0);
    click({300, 200});  // elsewhere a quick click counts
    CHECK(clicks == 1);
    for (int t = 0; t < 40; ++t) {
        stack.tick();
    }
    CHECK(stack.click_sound({550, 450}) == ui::ClickSound::field);
    click({550, 450});
    CHECK(clicks == 2);
    original = true;
    close();
    CHECK(stack.click_sound({550, 450}) == ui::ClickSound::field);
    click({550, 450});
    CHECK(clicks == 3);
}

TEST_CASE("screen stack: a notice that ignores Escape stays with the original's keys, in the Remake it closes (#409)",
          "[ui][screens]") {
    for (const bool original : {true, false}) {
        INFO("original keys " << original);
        ui::ScreenStack stack;
        stack.set_original_keys([original] { return original; });
        stack.push(std::make_unique<Buttoned>());
        auto box = std::make_unique<ui::NoticeBoxScreen>(nullptr, nullptr, "text");
        box->ignore_escape();
        stack.push(std::move(box));
        ui::InputEvent escape;
        escape.type = ui::InputEvent::Type::key_down;
        escape.key = ui::Key::escape;
        stack.handle(escape);
        CHECK((stack.top()->name() == "notice-box") == original);
    }
}

TEST_CASE("planets list: a key an older box left in the table of mouse fields is lost (#409, #2039)", "[ui][screens]") {
    constexpr char kEscape = ui::PlanetsFieldTable::kEscape;
    // Seen in the original on 2026-12-28 (fields counted there as 76, 77, 57 and 58).
    ui::PlanetsFieldTable several;  // three free ships: the field of SEND COLONY SHIP
    several.list_made(1);
    CHECK(several.lost_key() == 0);
    several.box_opens(true);  // a question with NO, then a course: both hear their keys
    several.list_made(1);
    CHECK(several.lost_key() == 0);
    several.box_opens(false);
    several.list_made(2);  // the icon of the ordered ship: the second notice does not hear Escape
    CHECK(several.lost_key() == kEscape);
    several.box_opens(false);
    several.list_made(2);  // nor does any other while the number stays
    CHECK(several.lost_key() == kEscape);
    several.list_made(1);  // the next visit begins without the icon: RETURN of the last list stands there
    CHECK(several.lost_key() == kEscape);
    several.clear();  // the fleets or the leaders were open in between
    several.list_made(1);
    CHECK(several.lost_key() == 0);

    ui::PlanetsFieldTable single;  // one ship: its button goes when its icon comes, every notice hears Escape
    single.list_made(1);
    single.box_opens(false);
    single.list_made(1);
    CHECK(single.lost_key() == 0);
    single.box_opens(true);
    single.list_made(1);
    CHECK(single.lost_key() == 0);

    ui::PlanetsFieldTable letters;  // a question answered with NO, then one more field
    letters.list_made(1);
    letters.box_opens(true);
    letters.list_made(2);
    CHECK(letters.lost_key() == 'y');
    letters.list_made(3);
    CHECK(letters.lost_key() == 'n');
}

TEST_CASE("planets list: a question that does not hear a letter stays with the original's keys (#2039)",
          "[ui][screens]") {
    for (const bool original : {true, false}) {
        INFO("original keys " << original);
        ui::ScreenStack stack;
        stack.set_original_keys([original] { return original; });
        stack.push(std::make_unique<Buttoned>());
        auto box = std::make_unique<ui::ConfirmBoxScreen>(nullptr, nullptr, "text", nullptr);
        box->lose_key('y');
        stack.push(std::move(box));
        ui::InputEvent letter;
        letter.type = ui::InputEvent::Type::key_down;
        letter.key = ui::Key::character;
        letter.character = 'y';
        stack.handle(letter);
        CHECK((stack.top()->name() == "confirm-box") == original);
    }
}

namespace {

// Follows the mouse button itself; its press or release opens a message that has a field over the whole screen.
class MessageOnRelease final : public ui::Screen {
public:
    explicit MessageOnRelease(ui::InputEvent::Type when) : when_(when) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "message-on-release"; }
    [[nodiscard]] std::vector<ui::HeldButton> held_buttons() const override {
        return message ? std::vector{ui::held_everywhere()} : std::vector<ui::HeldButton>{};
    }
    ui::Transition handle(const ui::InputEvent& e) override {
        if (message) {
            message = e.type != ui::InputEvent::Type::mouse_down;
        } else if (e.type == when_ && !shown) {
            message = shown = true;
        }
        return ui::Transition::stay();
    }
    void draw(ui::Surface& s) override { s.fill(0); }
    bool message = false;
    bool shown = false;

private:
    ui::InputEvent::Type when_;
};

}  // namespace

TEST_CASE("screen stack: a message that a click opens is not closed by the same click (#235)", "[ui][screens]") {
    const auto when = GENERATE(ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up);
    ui::ScreenStack stack;
    auto owned = std::make_unique<MessageOnRelease>(when);
    const MessageOnRelease& screen = *owned;
    stack.push(std::move(owned));
    const auto send = [&stack](ui::InputEvent::Type type) {
        ui::InputEvent e;
        e.type = type;
        e.button = ui::MouseButton::left;
        e.pos = {100, 100};
        stack.handle(e);
    };
    send(ui::InputEvent::Type::mouse_down);
    send(ui::InputEvent::Type::mouse_up);
    CHECK(screen.message);
    send(ui::InputEvent::Type::mouse_down);
    CHECK(screen.message);  // the next click counts at its release
    send(ui::InputEvent::Type::mouse_up);
    CHECK_FALSE(screen.message);
}

TEST_CASE("screen stack: with the original's keys a letter closes no help box, and the garrison box has no key (#1397)",
          "[ui][screens]") {
    // The boxes that are one field over the whole screen, without pictures.
    const auto box = [](int which) -> std::unique_ptr<ui::Screen> {
        switch (which) {
            case 0:
                return std::make_unique<ui::HelpWindow>(nullptr, ui::HelpLook::map);
            case 1:
                return std::make_unique<ui::SummaryBoxScreen>(nullptr, nullptr, "a", "b");
            case 2:
                return std::make_unique<ui::ResearchHelpBox>(nullptr, std::uint16_t{1}, 0, ui::BoxPlace::map);
            case 3:
                return std::make_unique<ui::LeaderNoticeScreen>(nullptr, sim::LeaderRow{}, "a", "b");
            default:
                return std::make_unique<ui::GarrisonBox>(nullptr, ui::GroundTexts{}, std::vector<ui::GroundLine>{},
                                                         sim::ground::Block{});
        }
    };
    for (int which = 0; which < 5; ++which) {
        CAPTURE(which);
        bool original = true;
        ui::ScreenStack stack;
        stack.set_fade_speed(0);
        stack.set_original_keys([&original] { return original; });
        stack.push(std::make_unique<Buttoned>());
        stack.push(box(which));
        stack.handle(key(ui::Key::character, 'x'));
        stack.handle(key(ui::Key::space));
        CHECK(stack.size() == 2);
        stack.handle(key(ui::Key::escape));
        CHECK(stack.size() == (which == 4 ? 2U : 1U));
        if (which == 4) {
            stack.handle(key(ui::Key::enter));  // a click at the pointer
            CHECK(stack.size() == 1);
        }
        // The Remake keeps its comfort: any key.
        original = false;
        stack.push(box(which));
        stack.handle(key(ui::Key::character, 'x'));
        CHECK(stack.size() == 1);
    }
}

TEST_CASE("screen stack: a button held when the window loses the focus clicks nothing later (#1507)", "[ui][screens]") {
    for (const bool original : {false, true}) {
        INFO("original keys " << original);
        int clicks = 0;
        ui::ScreenStack stack;
        stack.set_original_keys([original] { return original; });
        stack.push(std::make_unique<Listed>(clicks));
        using Type = ui::InputEvent::Type;
        const auto send = [&stack](Type type, render::Point at) { stack.handle(mouse_at(type, at)); };
        // Held on a button, let go in the other window; the system says so when the player comes back.
        send(Type::mouse_down, {105, 55});
        stack.pointer_left();
        stack.forget_press();
        send(Type::mouse_move, {105, 55});
        send(Type::mouse_up, {105, 55});
        CHECK(clicks == 0);
        send(Type::mouse_down, {105, 55});  // the next whole click counts
        send(Type::mouse_up, {105, 55});
        CHECK(clicks == 1);
        // Held beside every button: the press itself has reached the screen, the release clicks no button.
        send(Type::mouse_down, {300, 200});
        const int pressed = clicks;
        stack.forget_press();
        send(Type::mouse_up, {105, 55});
        CHECK(clicks == pressed);
        // The release never comes: the next click counts all the same.
        send(Type::mouse_down, {105, 55});
        stack.forget_press();
        send(Type::mouse_down, {105, 55});
        send(Type::mouse_up, {105, 55});
        CHECK(clicks == pressed + 1);
        // Nothing held: nothing to forget.
        stack.forget_press();
        send(Type::mouse_down, {105, 55});
        send(Type::mouse_up, {105, 55});
        CHECK(clicks == pressed + 2);
    }
}

namespace {
// A window that any key or press closes, as many of them do in the Remake.
class Notice final : public ui::Screen {
public:
    explicit Notice(int& closed) : closed_(&closed) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "notice"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    ui::Transition handle(const ui::InputEvent& e) override {
        if (e.type != ui::InputEvent::Type::key_down && e.type != ui::InputEvent::Type::mouse_down) {
            return ui::Transition::stay();
        }
        ++*closed_;
        return ui::Transition::pop();
    }
    void draw(ui::Surface& /*surface*/) override {}

private:
    int* closed_;
};
}  // namespace

TEST_CASE("screen stack: the first window after a turn rests, windows clicked through do not (#1504)",
          "[ui][screens]") {
    bool original = false;
    int closed = 0;
    int below = 0;
    ui::ScreenStack stack;
    stack.set_original_keys([&original] { return original; });
    stack.push(std::make_unique<Listed>(below));
    using Type = ui::InputEvent::Type;
    const auto click = [&stack] {
        stack.handle(mouse_at(Type::mouse_down, {300, 200}));
        stack.handle(mouse_at(Type::mouse_up, {300, 200}));
    };
    const auto ticks = [&stack](int n) {
        for (int t = 0; t < n; ++t) {
            stack.tick();
        }
    };
    const int kRest = ui::kMarkRestTicks;
    stack.rest_window();
    stack.push(std::make_unique<Notice>(closed));
    ticks(kRest - 1);
    click();
    stack.handle(key(ui::Key::space));
    CHECK(closed == 0);
    ticks(1);  // the presses before do not begin the rest anew
    click();
    CHECK(closed == 1);
    // Six windows one after the other, a click every eighth of a second: each click closes one.
    for (int n = 0; n < 6; ++n) {
        ticks(1);
        stack.push(std::make_unique<Notice>(closed));
        ticks(7);
        click();
        CHECK(closed == 2 + n);
    }
    // Classic has no rest.
    original = true;
    stack.rest_window();
    stack.push(std::make_unique<Notice>(closed));
    click();
    CHECK(closed == 8);
    CHECK(below == 0);
}

TEST_CASE("screen stack: TURN rests by the clock, whatever lies over the map and however fast things move (#1504)",
          "[ui][screens]") {
    for (const int speed : {50, 100, 200}) {
        INFO("animation speed " << speed);
        bool original = false;
        int clicks = 0;
        ui::ScreenStack stack;
        stack.set_animation_speed(speed);
        stack.set_original_keys([&original] { return original; });
        stack.push(std::make_unique<Listed>(clicks));
        using Type = ui::InputEvent::Type;
        const auto click = [&stack](render::Point at) {
            stack.handle(mouse_at(Type::mouse_down, at));
            stack.handle(mouse_at(Type::mouse_up, at));
        };
        stack.rest_turn();
        CHECK(stack.turn_rests());
        click({300, 200});  // everything beside TURN counts
        CHECK(clicks == 1);
        int closed = 0;
        stack.push(std::make_unique<Notice>(closed));
        for (int t = 0; t < ui::kMarkRestTicks - 1; ++t) {
            stack.tick();
        }
        stack.handle(key(ui::Key::space));
        stack.next_key_counts();
        stack.handle(key(ui::Key::space));
        REQUIRE(stack.size() == 1);
        click({550, 450});
        CHECK(clicks == 1);
        stack.tick();  // the rest went on under the window
        CHECK_FALSE(stack.turn_rests());
        click({550, 450});
        CHECK(clicks == 2);
        stack.rest_turn();
        original = true;
        click({550, 450});
        CHECK(clicks == 3);
    }
}

TEST_CASE("screen stack: what the player opens on the map right after a turn takes his clicks at once (#1504)",
          "[ui][screens]") {
    // A map: a click opens a window.
    struct Map final : ui::Screen {
        explicit Map(int& count) : closed(&count) {}
        [[nodiscard]] std::string_view name() const noexcept override { return "map"; }
        [[nodiscard]] bool known_before() const override { return true; }
        ui::Transition handle(const ui::InputEvent& e) override {
            return e.type == ui::InputEvent::Type::mouse_down ? ui::Transition::push(std::make_unique<Notice>(*closed))
                                                              : ui::Transition::stay();
        }
        void draw(ui::Surface& s) override { s.fill(1); }
        int* closed;
    };
    int closed = 0;
    ui::ScreenStack stack;
    stack.push(std::make_unique<Map>(closed));
    stack.rest_window();
    for (int n = 0; n < 2; ++n) {
        stack.handle(mouse_at(ui::InputEvent::Type::mouse_down, {300, 200}));
        stack.handle(mouse_at(ui::InputEvent::Type::mouse_up, {300, 200}));
        stack.tick();
    }
    CHECK(closed == 1);
}

namespace {
// Opens a question with the press of a click, or with its release when `held`.
class AskingOpener final : public ui::Screen {
public:
    explicit AskingOpener(bool held, int& yes) : held_(held), yes_(yes) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "opener"; }
    ui::Transition handle(const ui::InputEvent& e) override {
        if (e.type != ui::InputEvent::Type::mouse_down) {
            return ui::Transition::stay();
        }
        return ui::Transition::push(
            std::make_unique<ui::ConfirmBoxScreen>(nullptr, nullptr, "?", [this](bool yes) { yes_ += yes ? 1 : 0; }));
    }
    [[nodiscard]] std::vector<ui::HeldButton> held_buttons() const override {
        return held_ ? std::vector{ui::held_everywhere()} : std::vector<ui::HeldButton>{};
    }
    void draw(ui::Surface& s) override { s.fill(0); }

private:
    bool held_;
    int& yes_;
};

ui::InputEvent series(ui::InputEvent::Type type, render::Point at, int clicks,
                      ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    e.button = button;
    e.clicks = clicks;
    return e;
}

void click_as(ui::ScreenStack& stack, render::Point at, int clicks) {
    stack.handle(series(ui::InputEvent::Type::mouse_down, at, clicks));
    stack.handle(series(ui::InputEvent::Type::mouse_up, at, clicks));
}
}  // namespace

TEST_CASE("screen stack: the second half of a double click answers no question it has opened", "[ui][screens]") {
    const bool held = GENERATE(false, true);
    const bool original = GENERATE(false, true);
    CAPTURE(held, original);
    int yes = 0;
    ui::ScreenStack stack;
    stack.set_original_keys([original] { return original; });
    stack.push(std::make_unique<AskingOpener>(held, yes));
    const render::Point on_yes{ui::kConfirmYesField.x + 4, ui::kConfirmYesField.y + 4};
    click_as(stack, on_yes, 1);
    REQUIRE(stack.size() == 2);
    click_as(stack, on_yes, 2);
    if (original) {
        CHECK(yes == 1);  // Classic: each click does what it does in the picture that is there
        return;
    }
    CHECK(yes == 0);
    click_as(stack, on_yes, 3);
    CHECK(yes == 0);
    CHECK(stack.size() == 2);
    click_as(stack, on_yes, 1);  // a click of its own
    CHECK(yes == 1);
    CHECK(stack.size() == 1);
}

TEST_CASE("screen stack: a double click on an answer that was already there answers", "[ui][screens]") {
    int yes = 0;
    ui::ScreenStack stack;
    stack.push(std::make_unique<AskingOpener>(false, yes));
    stack.push(std::make_unique<ui::ConfirmBoxScreen>(nullptr, nullptr, "?", [&yes](bool y) { yes += y ? 1 : 0; }));
    // The first click is beside YES and NO, the second on YES: the question was there all the time.
    click_as(stack, {5, 5}, 1);
    click_as(stack, {ui::kConfirmYesField.x + 4, ui::kConfirmYesField.y + 4}, 2);
    CHECK(yes == 1);
}

TEST_CASE("screen stack: another button pressed while one is held takes no click away", "[ui][screens]") {
    const bool original = GENERATE(false, true);
    const ui::MouseButton other = GENERATE(ui::MouseButton::right, ui::MouseButton::middle);
    ui::ScreenStack stack;
    stack.set_original_keys([original] { return original; });
    auto screen = std::make_unique<Buttoned>();
    Buttoned& s = *screen;
    stack.push(std::move(screen));
    using Type = ui::InputEvent::Type;
    stack.handle(series(Type::mouse_down, {105, 55}, 1));
    stack.handle(series(Type::mouse_down, {105, 55}, 1, other));
    stack.handle(series(Type::mouse_up, {105, 55}, 1, other));
    const std::size_t before = s.clicks.size();
    stack.handle(series(Type::mouse_up, {105, 55}, 1));
    CHECK(before == 0);  // seen in the original with the right button, over GAME and a star (2026-12-29, #2437)
    CHECK(s.clicks.size() == 1);
}

TEST_CASE("screen stack: a right click for help while a button is held keeps its click", "[ui][screens][help]") {
    const bool original = GENERATE(false, true);
    CAPTURE(original);
    ui::ScreenStack stack;
    stack.set_original_keys([original] { return original; });
    int opened = 0;
    stack.set_help_opener([&opened](std::size_t, ui::HelpLook) -> std::unique_ptr<ui::Screen> {
        ++opened;
        return std::make_unique<Buttoned>();
    });
    auto owned = std::make_unique<Buttoned>();
    const Buttoned& screen = *owned;
    owned->helped = true;
    stack.push(std::move(owned));
    using Type = ui::InputEvent::Type;
    stack.handle(series(Type::mouse_down, {105, 55}, 1));
    stack.handle(series(Type::mouse_down, {105, 55}, 1, ui::MouseButton::right));
    stack.handle(series(Type::mouse_up, {105, 55}, 1, ui::MouseButton::right));
    stack.handle(series(Type::mouse_up, {105, 55}, 1));
    CHECK(opened == 0);
    CHECK(screen.clicks.size() == 1);
    stack.handle(series(Type::mouse_down, {105, 55}, 1, ui::MouseButton::right));  // alone it explains, at the press
    CHECK(opened == 1);
}

TEST_CASE("screen stack: quick clicks count on a question that was there at the first", "[ui][screens]") {
    struct Below final : ui::Screen {
        [[nodiscard]] std::string_view name() const noexcept override { return "below"; }
        ui::Transition handle(const ui::InputEvent&) override { return ui::Transition::stay(); }
        void draw(ui::Surface& s) override { s.fill(0); }
    };
    int yes = 0;
    ui::ScreenStack stack;
    stack.push(std::make_unique<Below>());
    stack.push(std::make_unique<ui::ConfirmBoxScreen>(nullptr, nullptr, "?", [&yes](bool y) { yes += y ? 1 : 0; }));
    stack.rest_window();
    const render::Point on_yes{ui::kConfirmYesField.x + 4, ui::kConfirmYesField.y + 4};
    click_as(stack, on_yes, 1);  // too soon: nobody can have read it
    CHECK(yes == 0);
    for (int i = 0; i < 2 * ui::ScreenStack::kTicksPerSecond; ++i) {
        stack.tick();
    }
    click_as(stack, on_yes, 2);
    CHECK(yes == 1);
}

namespace {
// Follows its own drag from a press on its left half; counts what reaches it of the other button.
class Dragging final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "dragging"; }
    ui::Transition handle(const ui::InputEvent& e) override {
        if (e.button == ui::MouseButton::right && e.type != ui::InputEvent::Type::mouse_move) {
            ++others;
        }
        if (e.button == ui::MouseButton::left && e.type != ui::InputEvent::Type::mouse_move) {
            held = e.type == ui::InputEvent::Type::mouse_down;
        }
        return ui::Transition::stay();
    }
    [[nodiscard]] bool drag_from(render::Point /*press*/) const override { return held; }
    [[nodiscard]] ui::PressUse press_use(render::Point /*at*/, ui::MouseButton button) const override {
        return button == ui::MouseButton::left ? ui::PressUse::own : ui::PressUse::waits;
    }
    void draw(ui::Surface& s) override { s.fill(0); }
    bool held = false;
    int others = 0;
};
}  // namespace

TEST_CASE("screen stack: another button during a drag does not reach the screen", "[ui][screens]") {
    const bool original = GENERATE(false, true);
    CAPTURE(original);
    auto owned = std::make_unique<Dragging>();
    const Dragging& screen = *owned;
    ui::ScreenStack stack;
    stack.set_original_keys([original] { return original; });
    stack.push(std::move(owned));
    using Type = ui::InputEvent::Type;
    stack.handle(series(Type::mouse_down, {50, 50}, 1));
    stack.handle(series(Type::mouse_down, {60, 60}, 1, ui::MouseButton::right));
    stack.handle(series(Type::mouse_up, {60, 60}, 1, ui::MouseButton::right));
    CHECK(screen.others == 0);
    stack.handle(series(Type::mouse_up, {60, 60}, 1));
    // Without a drag it is the screen's again.
    stack.handle(series(Type::mouse_down, {60, 60}, 1, ui::MouseButton::right));
    stack.handle(series(Type::mouse_up, {60, 60}, 1, ui::MouseButton::right));
    CHECK(screen.others == 2);
}

namespace {
// One button at (100, 50); a key takes it away or lets the same place ask something else.
class Changing final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "changing"; }
    ui::Transition handle(const ui::InputEvent& e) override {
        if (e.type == ui::InputEvent::Type::key_down) {
            ++page;
        } else if (e.type == ui::InputEvent::Type::mouse_down) {
            ++clicks;
        }
        return ui::Transition::stay();
    }
    [[nodiscard]] std::vector<ui::HeldButton> held_buttons() const override {
        if (page > 0 && gone) {
            return {};
        }
        return {{.field = {100, 50, 20, 10}}};
    }
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override { return page; }
    void draw(ui::Surface& s) override { s.fill(0); }
    bool gone = false;
    int page = 0;
    int clicks = 0;
};
}  // namespace

TEST_CASE("screen stack: a held button that a key has changed clicks nothing", "[ui][screens]") {
    const bool gone = GENERATE(false, true);
    const bool original = GENERATE(false, true);
    CAPTURE(gone, original);
    ui::ScreenStack stack;
    stack.set_original_keys([original] { return original; });
    auto owned = std::make_unique<Changing>();
    Changing& screen = *owned;
    screen.gone = gone;
    stack.push(std::move(owned));
    using Type = ui::InputEvent::Type;
    stack.handle(series(Type::mouse_down, {105, 55}, 1));
    ui::InputEvent key;
    key.type = Type::key_down;
    key.key = ui::Key::escape;
    stack.handle(key);
    stack.handle(series(Type::mouse_up, {105, 55}, 1));
    CHECK(screen.clicks == (original ? 1 : 0));  // Classic: whatever lies there at the release
    stack.handle(series(Type::mouse_down, {105, 55}, 1));
    stack.handle(series(Type::mouse_up, {105, 55}, 1));
    CHECK(screen.clicks == (original ? 2 : 1));
}

TEST_CASE("screen stack: a button held while the picture changes its size clicks nothing in the Remake (#1920)",
          "[ui][screens][wide]") {
    const bool original = GENERATE(false, true);
    INFO("original " << original);
    ui::ScreenStack stack;
    stack.set_original_keys([original] { return original; });
    auto screen = std::make_unique<Buttoned>();
    Buttoned& s = *screen;
    s.group = true;  // one of a group counts wherever it is let go
    stack.push(std::move(screen));
    using Type = ui::InputEvent::Type;
    stack.handle(mouse_at(Type::mouse_down, {125, 55}));
    stack.set_canvas({960, 540}, {});
    stack.handle(mouse_at(Type::mouse_up, {300, 200}));
    CHECK(s.clicks.size() == (original ? 2U : 0U));  // Classic: the one of the group, then the place itself (#2437)
    // the next press is one of the new picture
    stack.handle(mouse_at(Type::mouse_down, {105, 55}));
    stack.set_canvas({960, 540}, {});  // the same size again: nothing is forgotten
    stack.handle(mouse_at(Type::mouse_up, {105, 55}));
    CHECK(s.clicks.size() == (original ? 3U : 1U));
}

namespace {
// Counts how often a held press was taken from it.
class Losing final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "losing"; }
    ui::Transition handle(const ui::InputEvent& /*e*/) override { return ui::Transition::stay(); }
    void press_lost() override { ++lost; }
    void draw(ui::Surface& s) override { s.fill(0); }
    int lost = 0;
};
}  // namespace

TEST_CASE("screen stack: the right and the middle button are forgotten when the picture changes its size (#1920)",
          "[ui][screens][wide]") {
    const ui::MouseButton button = GENERATE(ui::MouseButton::right, ui::MouseButton::middle);
    const bool original = GENERATE(false, true);
    CAPTURE(static_cast<int>(button), original);
    ui::ScreenStack stack;
    stack.set_original_keys([original] { return original; });
    auto owned = std::make_unique<Losing>();
    Losing& screen = *owned;
    stack.push(std::move(owned));
    ui::InputEvent down;
    down.type = ui::InputEvent::Type::mouse_down;
    down.button = button;
    down.pos = {200, 100};
    stack.handle(down);
    const std::uint32_t before = stack.moves();
    stack.set_canvas({960, 540}, {});
    CHECK(screen.lost == (original ? 0 : 1));
    CHECK(stack.moves() == before + (original ? 0 : 1));
}

namespace {
// Writes down what reaches it; its left part follows the button itself, its right part is a bar.
class Parts final : public ui::Screen {
public:
    explicit Parts(std::string& log) : log_(&log) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "parts"; }
    ui::Transition handle(const ui::InputEvent& e) override {
        if (e.type != ui::InputEvent::Type::mouse_move) {
            const char* const what = e.type == ui::InputEvent::Type::mouse_down ? "down" : "up";
            const char button = e.button == ui::MouseButton::left    ? 'L'
                                : e.button == ui::MouseButton::right ? 'R'
                                                                     : 'M';
            *log_ += what + std::string(1, button) + std::to_string(e.pos.x) + " ";
        }
        return ui::Transition::stay();
    }
    [[nodiscard]] ui::PressUse press_use(render::Point at, ui::MouseButton button) const override {
        if (button != ui::MouseButton::left) {
            return ui::PressUse::waits;
        }
        return at.x >= 0 && at.x < 100 ? ui::PressUse::own : at.x > 500 ? ui::PressUse::follows : ui::PressUse::waits;
    }
    void draw(ui::Surface& s) override { s.fill(0); }

private:
    std::string* log_;
};
}  // namespace

// Seen in the original on 2026-12-29 (docs/re/input-fields.md "How a click works", #2437).
TEST_CASE("screen stack: every place of Classic waits for the release, but for what follows the button",
          "[ui][screens][classic][clicks]") {
    using Type = ui::InputEvent::Type;
    using ui::MouseButton;
    struct Step {
        Type type;
        std::int32_t x;
        MouseButton button = MouseButton::left;
    };
    constexpr auto kDown = Type::mouse_down, kUp = Type::mouse_up, kMove = Type::mouse_move;
    const auto played = [](bool classic, const std::vector<Step>& steps) {
        std::string log;
        ui::ScreenStack stack;
        stack.set_original_keys([classic] { return classic; });
        stack.push(std::make_unique<Parts>(log));
        for (const Step& s : steps) {
            test::mouse_part(stack, s.type, {s.x, 50}, s.button);
        }
        return log;
    };
    // Pressed and let go at another place: the click is one of that place.
    const std::vector<Step> slid{{kDown, 200}, {kMove, 300}, {kUp, 300}};
    CHECK(played(true, slid) == "downL300 upL300 ");
    CHECK(played(false, slid) == "downL200 upL300 ");
    CHECK(played(true, {{kDown, 200}}).empty());
    // The same with the right button; the middle one is not known there.
    const std::vector<Step> by_right{{kDown, 200, MouseButton::right}, {kMove, 300}, {kUp, 300, MouseButton::right}};
    CHECK(played(true, by_right) == "downR300 upR300 ");
    CHECK(played(false, by_right) == "downR200 upR300 ");
    const std::vector<Step> by_middle{{kDown, 200, MouseButton::middle}, {kUp, 200, MouseButton::middle}};
    CHECK(played(true, by_middle).empty());
    CHECK(played(false, by_middle) == "downM200 upM200 ");
    // The right button does not take the held left click away and does nothing itself.
    CHECK(played(true, {{kDown, 200}, {kDown, 200, MouseButton::right}, {kUp, 200, MouseButton::right}, {kUp, 200}}) ==
          "downL200 upL200 ");
    // A ship of a fleet: marked at the press; let go elsewhere, that place is clicked, too.
    CHECK(played(true, {{kDown, 50}}) == "downL50 ");
    CHECK(played(true, {{kDown, 50}, {kUp, 50}}) == "downL50 upL50 ");
    CHECK(played(true, {{kDown, 50}, {kMove, 300}, {kUp, 300}}) == "downL50 upL300 downL300 upL300 ");
    // A bar takes the button wherever it went down, once.
    CHECK(played(true, {{kDown, 200}, {kMove, 550}, {kMove, 560}, {kUp, 560}}) == "downL550 upL560 ");
    CHECK(played(true, {{kDown, 50}, {kMove, 550}, {kMove, 560}, {kUp, 560}}) == "downL50 downL550 upL560 ");
    CHECK(played(true, {{kDown, 550}, {kMove, 560}, {kUp, 560}}) == "downL550 upL560 ");
    CHECK(played(false, {{kDown, 200}, {kMove, 550}, {kUp, 550}}) == "downL200 upL550 ");
}

// Between turns that go on by themselves the note stands for a third of a second: the press itself stops them, for a
// release may come too late. The map below hears no click (#2437).
TEST_CASE("screen stack: a press stops turns that go on by themselves, in Classic, too",
          "[ui][screens][classic][clicks]") {
    using Type = ui::InputEvent::Type;
    for (const bool classic : {true, false}) {
        for (const auto button : {ui::MouseButton::left, ui::MouseButton::right}) {
            CAPTURE(classic, button == ui::MouseButton::left);
            std::string log;
            std::vector<bool> told;
            ui::ScreenStack stack;
            stack.set_original_keys([classic] { return classic; });
            stack.push(std::make_unique<Parts>(log));
            stack.push(std::make_unique<ui::TurnNoteScreen>(nullptr, [&told](bool go_on) { told.push_back(go_on); }));
            for (int n = 0; n + 2 < ui::TurnNoteScreen::kTicks; ++n) {
                stack.tick();
            }
            REQUIRE(told.empty());
            test::mouse_part(stack, Type::mouse_down, {300, 50}, button);
            CHECK(told == std::vector<bool>{false});
            CHECK(stack.size() == 1);
            for (int n = 0; n < ui::TurnNoteScreen::kTicks; ++n) {  // held on
                stack.tick();
            }
            test::mouse_part(stack, Type::mouse_up, {300, 50}, button);
            CHECK(told.size() == 1);
            CHECK(log.find("down") == std::string::npos);
        }
    }
}

// Seen in the original on 2026-12-29 (#2473): the click comes first, then the keys in their order, each for the window
// that is open then; the same in a window that follows the button itself. One a tick, ten are kept.
TEST_CASE("screen stack: Classic's keys wait until the button is let go", "[ui][screens][classic][clicks]") {
    // Writes down keys and clicks; a click on its right half opens the next one.
    struct Typed final : ui::Screen {
        Typed(std::string& to, std::string named, bool follows) : log(&to), title(std::move(named)), own(follows) {}
        [[nodiscard]] std::string_view name() const noexcept override { return title; }
        ui::Transition handle(const ui::InputEvent& e) override {
            if (e.type == ui::InputEvent::Type::key_down) {
                *log += title + ":" + e.character + " ";
                return e.character == 'x' ? ui::Transition::pop() : ui::Transition::stay();
            }
            if (e.type == ui::InputEvent::Type::mouse_up) {
                *log += title + ":click ";
                if (e.pos.x > 320) {
                    return ui::Transition::push(std::make_unique<Typed>(*log, "next", false));
                }
            }
            return ui::Transition::stay();
        }
        [[nodiscard]] ui::PressUse press_use(render::Point, ui::MouseButton) const override {
            return own ? ui::PressUse::own : ui::PressUse::waits;
        }
        void draw(ui::Surface& s) override { s.fill(0); }
        std::string* log;
        std::string title;
        bool own;
    };
    const auto played = [](bool classic, bool own, std::int32_t x, std::string_view letters) {
        std::string log;
        std::string told;
        ui::ScreenStack stack;
        stack.set_original_keys([classic] { return classic; });
        stack.on_kept_key([&told](const ui::InputEvent& e) { told += e.character; });
        stack.push(std::make_unique<Typed>(log, "first", own));
        test::mouse_part(stack, test::MouseType::mouse_down, {x, 100});
        test::type_letters(stack, letters);
        stack.tick();
        log += "| ";
        test::mouse_part(stack, test::MouseType::mouse_up, {x, 100});
        for (std::size_t n = 0; n < letters.size(); ++n) {
            stack.tick();
        }
        return log + "| " + told;
    };
    for (const bool own : {false, true}) {
        CAPTURE(own);
        CHECK(played(true, own, 100, "ab") == "| first:click first:a first:b | ab");
        CHECK(played(true, own, 500, "axb") == "| first:click next:a next:x first:b | axb");
        CHECK(played(false, own, 100, "ab") == "first:a first:b | first:click | ");
    }
    const std::string all = played(true, false, 100, "abcdefghijklmnopqrst");
    CHECK(all.substr(all.rfind(' ') + 1) == "abcdefghij");
    // The focus is lost: neither the click nor the key counts.
    std::string log;
    ui::ScreenStack stack;
    stack.set_original_keys([] { return true; });
    stack.push(std::make_unique<Typed>(log, "first", false));
    test::mouse_part(stack, test::MouseType::mouse_down, {100, 100});
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::character;
    e.character = 'a';
    stack.handle(e);
    stack.forget_press();
    stack.tick();
    CHECK(log.empty());
}

namespace {
// Writes down its keys and clicks and has no field left of x = 100. With `next` it opens that window in its first tick,
// or in tick number `works`, and shows until then only what the program works on. The key w opens a window, too.
class Working final : public ui::Screen {
public:
    using Next = std::function<std::unique_ptr<ui::Screen>()>;
    Working(std::string& log, std::string title, int works = 0, Next next = {})
        : log_(&log), title_(std::move(title)), works_(works), next_(std::move(next)) {}
    [[nodiscard]] std::string_view name() const noexcept override { return title_; }
    ui::Transition handle(const ui::InputEvent& e) override {
        if (e.type == ui::InputEvent::Type::key_down) {
            *log_ += title_ + ":" + e.character + " ";
            return e.character == 'w' ? ui::Transition::push(std::make_unique<Working>(*log_, "window"))
                                      : ui::Transition::stay();
        }
        if (e.type == ui::InputEvent::Type::mouse_down) {
            *log_ += title_ + ":click ";
        }
        return ui::Transition::stay();
    }
    ui::Transition tick() override {
        if (works_ > 1) {
            --works_;
            return ui::Transition::stay();
        }
        return next_ ? ui::Transition::push(std::exchange(next_, Next{})()) : ui::Transition::stay();
    }
    [[nodiscard]] bool only_works() const override { return works_ > 0; }
    [[nodiscard]] bool has_field_at(render::Point at) const override { return at.x >= 100; }
    void draw(ui::Surface& s) override { s.fill(0); }

private:
    std::string* log_;
    std::string title_;
    int works_;
    Next next_;
};
}  // namespace

// The keys pressed while TURN is held are for the window the turn brings, not for the map it opens over (#2473).
TEST_CASE("screen stack: Classic's keys wait for a window that is still to come", "[ui][screens][classic][clicks]") {
    const int works = GENERATE(0, 3);
    CAPTURE(works);
    std::string log;
    ui::ScreenStack stack;
    stack.set_original_keys([] { return true; });
    stack.push(std::make_unique<Working>(log, "before"));
    test::mouse_part(stack, test::MouseType::mouse_down, {200, 100});
    test::type_letters(stack, "ab");
    CHECK(log.empty());
    const auto news = [&log]() -> std::unique_ptr<ui::Screen> { return std::make_unique<Working>(log, "news"); };
    stack.reset(std::make_unique<Working>(log, "map", works, news));  // the turn is over
    test::mouse_part(stack, test::MouseType::mouse_up, {200, 100});
    test::type_letters(stack, "c");  // behind the ones that wait
    for (int n = 0; n < std::max(works, 1); ++n) {
        CHECK(stack.top()->name() == "map");
        stack.tick();
        CHECK(log.empty());
    }
    CHECK(stack.top()->name() == "news");
    stack.tick();
    CHECK(log == "news:a ");
    stack.tick();
    stack.tick();
    CHECK(log == "news:a news:b news:c ");
}

// Seen in the original on 2026-12-30 (#2473): on the frame of the map P opens the list at once, also when the button
// came there from the map; slid from the frame onto the map it waits. Let go, it clicks in the window the key opened.
TEST_CASE("screen stack: Classic's keys wait only while the button is over a field", "[ui][screens][classic][clicks]") {
    const auto played = [](std::int32_t press, std::int32_t at) {
        std::string log;
        ui::ScreenStack stack;
        stack.set_original_keys([] { return true; });
        stack.push(std::make_unique<Working>(log, "map"));
        test::mouse_part(stack, test::MouseType::mouse_down, {press, 100});
        test::mouse_part(stack, test::MouseType::mouse_move, {at, 100});
        test::type_letters(stack, "w");
        stack.tick();
        log += "| ";
        test::mouse_part(stack, test::MouseType::mouse_up, {at, 100});
        stack.tick();
        return log;
    };
    CHECK(played(50, 50) == "map:w | window:click ");
    CHECK(played(200, 50) == "map:w | window:click ");
    CHECK(played(50, 200) == "| map:click map:w ");
    CHECK(played(200, 200) == "| map:click map:w ");
}

// A message inside a window that waits elsewhere, opened by a place that follows the button itself, stays as well.
TEST_CASE("screen stack: Classic's message stays open after the click that brought it",
          "[ui][screens][classic][clicks]") {
    struct Refusing final : ui::Screen {
        [[nodiscard]] std::string_view name() const noexcept override { return "refusing"; }
        ui::Transition handle(const ui::InputEvent& e) override {
            if (e.type == ui::InputEvent::Type::mouse_down) {
                closes = std::exchange(open, false);
            } else if (e.type == ui::InputEvent::Type::mouse_up) {
                open = !closes;
            }
            return ui::Transition::stay();
        }
        [[nodiscard]] std::vector<ui::HeldButton> held_buttons() const override {
            return open ? std::vector{ui::held_everywhere()} : std::vector<ui::HeldButton>{};
        }
        [[nodiscard]] ui::PressUse press_use(render::Point at, ui::MouseButton) const override {
            return at.x > 300 ? ui::PressUse::own : ui::PressUse::waits;
        }
        void draw(ui::Surface& s) override { s.fill(0); }
        bool open = false;
        bool closes = false;
    };
    for (const std::int32_t x : {100, 500}) {
        CAPTURE(x);
        ui::ScreenStack stack;
        stack.set_original_keys([] { return true; });
        auto made = std::make_unique<Refusing>();
        const Refusing& s = *made;
        stack.push(std::move(made));
        test::mouse_part(stack, test::MouseType::mouse_down, {x, 100});
        test::mouse_part(stack, test::MouseType::mouse_up, {x, 100});
        CHECK(s.open);
        test::mouse_part(stack, test::MouseType::mouse_down, {x, 100});
        CHECK(s.open);
        test::mouse_part(stack, test::MouseType::mouse_up, {x, 100});
        CHECK_FALSE(s.open);
    }
}

// A run of turns opens its box anew for each turn, so a rest that begins with a window would never end (#2600).
TEST_CASE("screen stack: every Enter and Space stops a run of turns, but for the one that began it",
          "[ui][screens][mark]") {
    constexpr int kTurn = 7;  // ticks from one box to the next
    // How many runs the key stops that comes so many ticks after the start.
    const auto stopped = [](ui::Key pressed, bool began_by_enter, int at, bool shift = false) {
        int stops = 0;
        ui::ScreenStack stack;
        stack.push(std::make_unique<test::Ground>());
        for (int n = 0; n < 2 * ui::kMarkRestTicks; ++n) {
            stack.tick();
        }
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = ui::Key::enter;
        if (began_by_enter) {
            stack.handle(e);
        }
        for (int n = 0; n <= at; ++n) {
            if (n % kTurn == 0) {
                if (n > 0) {
                    stack.request(ui::Transition::pop());
                }
                stack.push(std::make_unique<ui::RunStatusScreen>(
                    nullptr, "title", "text", [] { return ui::Transition::stay(); }, [&stops] { ++stops; }));
            }
            if (n < at) {
                stack.tick();
            }
        }
        e.key = pressed;
        e.shift = shift;
        stack.handle(e);
        return stops;
    };
    for (const ui::Key pressed : {ui::Key::enter, ui::Key::space}) {
        for (int at = 0; at < 4 * ui::kMarkRestTicks; ++at) {
            CAPTURE(at);
            for (const bool shift : {false, true}) {  // Shift + Enter has nothing to explain here (#2685)
                CAPTURE(shift);
                CHECK(stopped(pressed, false, at, shift) == 1);
                CHECK(stopped(pressed, true, at, shift) == (at >= ui::kMarkRestTicks ? 1 : 0));
            }
        }
    }
}

// The guide's box above the screens has just taken an Enter: a second quick one must not stop the turns below (#2600).
TEST_CASE("screen stack: a run of turns goes on after a press that something above it took", "[ui][screens][mark]") {
    int stops = 0;
    ui::ScreenStack stack;
    stack.push(std::make_unique<test::Ground>());
    stack.push(std::make_unique<ui::RunStatusScreen>(
        nullptr, "title", "text", [] { return ui::Transition::stay(); }, [&stops] { ++stops; }));
    for (int n = 0; n < 2 * ui::kMarkRestTicks; ++n) {
        stack.tick();
    }
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::enter;
    stack.rest_keys();
    stack.handle(e);
    CHECK(stops == 0);
    for (int n = 0; n < ui::kMarkRestTicks; ++n) {
        stack.tick();
    }
    stack.handle(e);
    CHECK(stops == 1);
}
