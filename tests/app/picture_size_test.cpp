// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The size of the picture chosen by the player (#454, docs/design/tall-screens.md "Step 10"): automatic, Classic and
// every screen that gains nothing stay as they were, every kind of screen fills the window and is pointed at where it
// is drawn at every step, boxes keep their size, and the row of the page Graphics.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../src/app/src/wide_stage.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/picture_row.hpp"
#include "openmoo2/app/settings_host.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/frame_sides.hpp"
#include "openmoo2/ui/map_layout.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/settings_pages.hpp"
#include "openmoo2/ui/settings_screen.hpp"
#include "openmoo2/ui/wide_landscape.hpp"
#include "openmoo2/ui/wide_leaders.hpp"
#include "openmoo2/ui/wide_lists.hpp"
#include "openmoo2/ui/wide_tactical.hpp"

using namespace openmoo2;
using render::Point;
using render::Size;

namespace {

// Common windows, one for each kind of automatic size, and shapes nobody plans for.
constexpr std::array<Size, 12> kWindows{{{1280, 720},
                                         {1366, 768},
                                         {1920, 1080},
                                         {1920, 1200},
                                         {2560, 1080},
                                         {2560, 1440},
                                         {3440, 1440},
                                         {3840, 2160},
                                         {5120, 1440},
                                         {5120, 2160},
                                         {1343, 1001},
                                         {1080, 1920}}};
constexpr int kMostSteps = 6;

render::Presentation layout(const app::Options& o, Widescreen setting, Size window, int step, bool fills = false) {
    return render::compute_presentation(window, app::run_scaling(o, setting, fills, step));
}

// The step a screen gets that has nothing more to show from the canvas `full` on.
int step_for(Size window, int chosen, Size full, Widescreen setting = Widescreen::crisp) {
    return app::picture_step(window, {}, setting, chosen,
                             [&](Size, Size than, bool) { return than.w < full.w || than.h < full.h; });
}
constexpr Size kEndless{1 << 20, 1 << 20};

// What a probe paints at a pixel of its own: neighbours always differ. A box has colours of its own.
constexpr int kColours = 125;
std::uint8_t colour_at(Point p, bool box) {
    return static_cast<std::uint8_t>((box ? 1 + kColours : 1) + (p.x * 7 + p.y * 13) % kColours);
}

// The kinds of screens there are, by the way they use a canvas.
struct Kind {
    std::string_view name{};
    Size largest = ui::kScreenSize;
    Size full{};  // the canvas from which on it shows no more; empty = a fixed picture
    bool wide = true;
    bool frame = false;  // 640x480 on a background that goes on (ui/frame_sides.hpp)
    bool box = false;
};
constexpr std::array<Kind, 9> kKinds{
    {{"map", ui::kMapLargestCanvas, kEndless},
     {"battle", ui::kTacticalLargestCanvas, {1620, 1480}},
     {"list", ui::kLargestListCanvas, {640, 1000}},
     {"colony", ui::kLandscapeLargest},
     {"leaders", ui::kLeadersLargest},
     {"plain", ui::kScreenSize, {}, false},
     {"pipe-frame", ui::kPipeFrameCanvas, {}, false, true},
     {"box", ui::kScreenSize, {}, false, false, true},
     {"help-box", ui::kScreenSize, {}, false, false, true}}};  // one that can be enlarged
constexpr render::Rect kBoxAt{200, 140, 240, 160};

// Paints colour_at() everywhere and remembers where it was pointed at.
class Probe final : public ui::Screen {
public:
    Probe(Kind kind, std::optional<Point>& pointed)
        : kind_(kind),
          pointed_(pointed),
          sides_([](ui::Surface&) {},
                 [](const render::Framebuffer8&, Size size) { return render::Framebuffer8(size, 0); }) {}
    [[nodiscard]] std::string_view name() const noexcept override { return kind_.name; }
    [[nodiscard]] bool wide() const noexcept override { return kind_.wide; }
    [[nodiscard]] bool opaque() const noexcept override { return !kind_.box; }
    [[nodiscard]] Size largest_canvas() const noexcept override { return kind_.largest; }
    [[nodiscard]] bool shows_more(Size /*canvas*/, Size than) const override {
        return than.w < kind_.full.w || than.h < kind_.full.h;
    }
    [[nodiscard]] const ui::FrameSides* sides() const noexcept override { return kind_.frame ? &sides_ : nullptr; }
    ui::Transition handle(const ui::InputEvent& e) override {
        if (e.type == ui::InputEvent::Type::key_down) {
            return ui::Transition::pop();
        }
        pointed_ = e.pos;
        return ui::Transition::stay();
    }
    void draw(ui::Surface& surface) override {
        const render::Rect all = area(surface.pixels().size());
        for (std::int32_t y = all.y; y < all.y + all.h; ++y) {
            for (std::int32_t x = all.x; x < all.x + all.w; ++x) {
                surface.pixels().put({x, y}, colour_at({x, y}, kind_.box));
            }
        }
    }
    [[nodiscard]] render::Rect area(Size size) const { return kind_.box ? kBoxAt : render::Rect{0, 0, size.w, size.h}; }
    int resized = 0;

private:
    void canvas_changed() override { ++resized; }
    Kind kind_;
    std::optional<Point>& pointed_;
    ui::FrameSides sides_;
};

// Larger boxes on, as long as it lives.
struct LargeBoxes {
    explicit LargeBoxes(bool on) { ui::set_access_look({.large_boxes = on}, Language::english); }
    LargeBoxes(const LargeBoxes&) = delete;
    LargeBoxes& operator=(const LargeBoxes&) = delete;
    LargeBoxes(LargeBoxes&&) = delete;
    LargeBoxes& operator=(LargeBoxes&&) = delete;
    ~LargeBoxes() { ui::set_access_look({}, Language::english); }
};

// The program's way from the open screens to the window (app.cpp, lay_out).
struct Shown {
    render::Presentation p{};
    app::WideStage stage{};
    const render::Rgba32Image* picture = nullptr;
    formats::Palette palette{};
    Point origin{};

    Shown(ui::ScreenStack& stack, Size window, int step, const formats::Vga6Palette& colours) {
        const app::Options player;
        const int own = app::picture_step(
            window, player, Widescreen::crisp, step,
            [&](Size canvas, Size than, bool automatic) { return stack.shows_more(canvas, than, automatic); });
        p = layout(player, Widescreen::crisp, window, own, stack.fills_height());
        const int factor = p.chosen ? app::box_factor(window, player, Widescreen::crisp, own) : 1;
        stack.set_canvas(app::wide_canvas(player, Widescreen::crisp, p),
                         {.now = p.chosen, .box_factor = factor, .other_canvases = step > 0});
        ui::Surface surface;
        surface.set_palette(colours);
        stack.draw(surface);
        picture = &stage.compose(surface, p.logical, nullptr, 10, std::nullopt);
        palette = surface.rgb_palette();
        origin = app::picture_origin(p.logical, stack.picture_size());
    }
    // The pixel of the picture under a pixel of the window, as the mouse gives it to the screens.
    [[nodiscard]] Point pointed(Point window_pixel) const {
        const Point dot = render::window_to_logical(p, window_pixel);
        return {dot.x - origin.x, dot.y - origin.y};
    }
    // What the window shows there, of the two colours that matter.
    [[nodiscard]] std::pair<int, int> colour(Point q) const {
        const auto x = static_cast<std::int32_t>(std::int64_t{q.x - p.dest.x} * p.logical.w / p.dest.w);
        const auto y = static_cast<std::int32_t>(std::int64_t{q.y - p.dest.y} * p.logical.h / p.dest.h);
        const std::size_t at = static_cast<std::size_t>(y) * picture->pitch() + static_cast<std::size_t>(x) * 4;
        return {picture->bytes[at], picture->bytes[at + 1]};
    }
};

// 256 colours that all differ in the two parts that are compared.
formats::Vga6Palette all_different() {
    formats::Vga6Palette out{};
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = {static_cast<std::uint8_t>(i % 64), static_cast<std::uint8_t>(i / 64 * 21), 0};
    }
    return out;
}

}  // namespace

TEST_CASE("picture size: automatic, Classic, Off, Fill and the scenes are as before for every step (#454)",
          "[app][scaling][wide][picture-size]") {
    app::Options player;
    app::Options classic;
    classic.presentation = app::Presentation::classic;
    app::Options scripted;
    scripted.headless = true;
    app::Options fixed = scripted;
    fixed.canvas_width = 960;
    fixed.canvas_height = 540;
    for (const Size window : kWindows) {
        for (int step = 0; step <= kPictureSizeMax; ++step) {
            CAPTURE(window.w, window.h, step);
            const auto same = [&](const app::Options& o, Widescreen setting, bool fills) {
                const render::Presentation now = layout(o, setting, window, step, fills);
                const render::Presentation before =
                    render::compute_presentation(window, app::run_scaling(o, setting, fills));
                return now == before && app::wide_canvas(o, setting, now) == app::wide_canvas(o, setting, before);
            };
            for (const Widescreen setting : {Widescreen::off, Widescreen::crisp, Widescreen::fill}) {
                for (const bool fills : {false, true}) {
                    CHECK(same(classic, setting, fills));
                    CHECK(same(scripted, setting, fills));
                    CHECK(same(fixed, setting, fills));
                }
                CHECK(same(player, setting, true));  // the main menu and the painted scenes
            }
            CHECK(step_for(window, step, {}) == 0);  // a screen that gains nothing: the colony
            CHECK(same(player, Widescreen::off, false));
            CHECK(same(player, Widescreen::fill, false));
            CHECK(layout(classic, Widescreen::crisp, window, step).logical == Size{640, 480});
            // So is a step the window has no room for, and the automatic one itself.
            const int largest = std::min(window.w / 640, window.h / 480);
            const int automatic = layout(player, Widescreen::crisp, window, 0).scale;
            CHECK(same(player, Widescreen::crisp, false) == (step == 0 || step > largest || step == automatic));
        }
    }
    // Classic never sees the value: it is not among the settings it takes from the file.
    ComfortSettings stored;
    stored.picture_size = 2;
    CHECK(effective_comfort_settings(stored, true).picture_size == 0);
    CHECK(effective_comfort_settings(stored, false).picture_size == 2);
}

TEST_CASE("picture size: a chosen step uses every column and row of the window (#454)",
          "[app][scaling][wide][picture-size]") {
    const app::Options player;
    const auto canvas = [&](Size window, int step) {
        return app::wide_canvas(player, Widescreen::crisp, layout(player, Widescreen::crisp, window, step));
    };
    CHECK(canvas({1920, 1080}, 1) == Size{1920, 1080});
    CHECK(canvas({2560, 1440}, 2) == Size{1280, 720});
    CHECK(canvas({2560, 1440}, 1) == Size{1280, 720});  // too many dots: the nearest one
    CHECK(canvas({3840, 2160}, 3) == Size{1280, 720});
    CHECK(canvas({3840, 2160}, 2) == Size{1920, 1080});
    CHECK(canvas({3840, 2160}, 0) == Size{960, 540});
    CHECK(canvas({5120, 2160}, 3) == Size{1708, 720});
    CHECK(canvas({5120, 1440}, 0) == Size{1280, 480});  // automatic ends there, with stars beside it
    CHECK(canvas({5120, 1440}, 2) == Size{2560, 720});
    CHECK(canvas({1366, 768}, 2) == Size{854, 480});  // no room for 2: automatic
    // A screen goes down step by step as long as it shows more, and never below the chosen one.
    CHECK(step_for({3840, 2160}, 2, kEndless) == 2);
    CHECK(step_for({3840, 2160}, 1, kEndless) == 2);      // too many dots: the nearest one
    CHECK(step_for({3840, 2160}, 2, {1280, 720}) == 3);   // everything is in sight at 3x
    CHECK(step_for({3840, 2160}, 2, {960, 540}) == 0);    // and here at the automatic size
    CHECK(step_for({3840, 2160}, 3, {1920, 1080}) == 3);  // the player's word is the end of it
    CHECK(step_for({2560, 1440}, 1, {1280, 720}) == 2);
    CHECK(step_for({1920, 1080}, 1, {961, 540}) == 1);
    CHECK(step_for({1366, 768}, 2, kEndless) == 0);  // no room for 2
    CHECK(step_for({3840, 2160}, 2, kEndless, Widescreen::fill) == 0);
    CHECK(step_for({3840, 2160}, 2, kEndless, Widescreen::off) == 0);
    app::Options classic;
    classic.presentation = app::Presentation::classic;
    CHECK(app::picture_step({3840, 2160}, classic, Widescreen::crisp, 2, [](Size, Size, bool) { return true; }) == 0);
    // Boxes keep the automatic size where that is a whole multiple of the chosen one, and are never larger.
    const auto factor = [&](Size window, int step) { return app::box_factor(window, player, Widescreen::crisp, step); };
    CHECK(factor({1920, 1080}, 0) == 1);
    CHECK(factor({1920, 1080}, 1) == 2);
    CHECK(factor({3840, 2160}, 3) == 1);
    CHECK(factor({3840, 2160}, 2) == 2);
    CHECK(factor({2560, 1440}, 2) == 1);
    CHECK(factor({5120, 2880}, 3) == 2);
    CHECK(factor({1280, 720}, 1) == 1);
    CHECK(app::box_factor({3840, 2160}, player, Widescreen::fill, 2) == 1);
}

TEST_CASE("picture size: every screen fills the window, and what is pointed at is what is drawn there (#454)",
          "[app][scaling][wide][picture-size]") {
    const formats::Vga6Palette colours = all_different();
    for (const Size window : kWindows) {
        for (const Kind& kind : kKinds) {
            std::vector<render::Presentation> seen;
            for (int step = 0; step <= kMostSteps; ++step) {
                const LargeBoxes enlarged(kind.name == "help-box");
                std::optional<Point> pointed;
                std::optional<Point> below;
                ui::ScreenStack stack;
                if (kind.box) {
                    stack.push(std::make_unique<Probe>(kKinds[0], below));
                }
                auto made = std::make_unique<Probe>(kind, pointed);
                const Probe& probe = *made;
                stack.push(std::move(made));
                const Shown shown(stack, window, step, colours);
                const render::Presentation& p = shown.p;
                CAPTURE(window.w, window.h, step, kind.name, p.logical.w, p.logical.h, p.scale);
                if (std::ranges::find(seen, p) != seen.end()) {
                    continue;
                }
                seen.push_back(p);
                // The rule of the owner (Q80): a chosen size stands only where the screen fills the window with it.
                const Size drawn = stack.picture_size();
                if (p.chosen) {
                    CHECK(drawn == p.logical);
                    CHECK((kind.box || kind.full.w > 0));
                }
                const Size canvas{probe.canvas_width(), probe.canvas_height()};
                const render::Rect own = kind.box ? kBoxAt : render::Rect{0, 0, canvas.w, canvas.h};
                int wrong = 0;
                int inside = 0;
                int astray = 0;
                const auto look = [&](Point q) {
                    pointed.reset();
                    ui::InputEvent move;
                    move.type = ui::InputEvent::Type::mouse_move;
                    move.pos = shown.pointed(q);
                    stack.handle(move);
                    if (!pointed || !own.contains(*pointed)) {
                        return;
                    }
                    // The frame's screen gets its 640 columns only; beside them lies its background.
                    if (kind.frame && !render::Rect{0, 0, 640, 480}.contains(*pointed)) {
                        return;
                    }
                    ++inside;
                    const formats::Rgb want = shown.palette.colors[colour_at(*pointed, kind.box)];
                    wrong += shown.colour(q) == std::pair<int, int>{want.r, want.g} ? 0 : 1;
                    // And back again: what a box tells the screen below it, at most its own dot away.
                    if (kind.name != "help-box" && !kind.frame) {
                        const Point back = probe.in_picture(*pointed);
                        const std::int32_t dot = probe.box_scale().factor;
                        astray += std::abs(back.x - move.pos.x) < dot && std::abs(back.y - move.pos.y) < dot ? 0 : 1;
                    }
                };
                for (std::int32_t y = 0; y < window.h; y += 29) {
                    for (std::int32_t x = 0; x < window.w; x += 31) {
                        look({x, y});
                    }
                }
                CHECK(wrong == 0);
                CHECK(astray == 0);
                CHECK(inside > 20);
                // The corners of the picture lie in the window. A window of an odd size loses one outer dot, which is
                // part of a frame.
                for (const Point corner :
                     {shown.origin, Point{shown.origin.x + drawn.w - 1, shown.origin.y + drawn.h - 1}}) {
                    const Point q = render::logical_to_window(p, corner);
                    const std::int32_t dot = (p.dest.w + p.logical.w - 1) / p.logical.w;
                    CHECK((q.x >= -dot && q.y >= -dot && q.x < window.w && q.y < window.h));
                    if (window.w % 2 == 0 && window.h % 2 == 0 && p.chosen) {
                        CHECK((q.x > -dot && q.y > -dot));  // a monitor: nothing is lost
                    }
                }
            }
            CHECK_FALSE(seen.empty());
        }
    }
}

TEST_CASE("picture size: a box over a finer map is the box of the automatic size, pixel for pixel (#454)",
          "[app][scaling][wide][picture-size]") {
    const formats::Vga6Palette colours = all_different();
    struct Case {
        Size window;
        int step;
        bool large;
    };
    for (const Case& c : {Case{{1920, 1080}, 1, false}, Case{{1920, 1200}, 1, false}, Case{{3840, 2160}, 2, false},
                          Case{{5120, 2160}, 2, false}, Case{{1920, 1080}, 1, true}, Case{{3840, 2160}, 2, true}}) {
        CAPTURE(c.window.w, c.window.h, c.step, c.large);
        const LargeBoxes enlarged(c.large);
        std::optional<Point> pointed;
        const auto show = [&](int step) {
            ui::ScreenStack stack;
            stack.push(std::make_unique<Probe>(kKinds[0], pointed));
            stack.push(std::make_unique<Probe>(kKinds.back(), pointed));
            stack.top()->set_frame_shift(-37, 11);  // as beside a star
            return std::make_unique<Shown>(stack, c.window, step, colours);
        };
        const auto before = show(0);
        const auto now = show(c.step);
        REQUIRE(now->p.chosen);
        // A box has colours of its own: the same ones at the same pixels of the window, and nowhere else.
        std::set<std::pair<int, int>> of_box;
        for (int i = 1 + kColours; i <= 2 * kColours; ++i) {
            of_box.emplace(now->palette.colors[static_cast<std::size_t>(i)].r,
                           now->palette.colors[static_cast<std::size_t>(i)].g);
        }
        int box = 0;
        int other = 0;
        for (std::int32_t y = 0; y < c.window.h; y += 3) {
            for (std::int32_t x = 0; x < c.window.w; x += 3) {
                const auto a = before->colour({x, y});
                const auto b = now->colour({x, y});
                const bool there = of_box.contains(a);
                box += there ? 1 : 0;
                other += there != of_box.contains(b) || (there && a != b) ? 1 : 0;
            }
        }
        CHECK(box > 5000);
        CHECK(other == 0);
    }
}

TEST_CASE("picture size: from the map to a colony and back nothing moves (#454)", "[app][wide][picture-size]") {
    const formats::Vga6Palette colours = all_different();
    std::optional<Point> on_list;
    std::optional<Point> on_colony;
    ui::ScreenStack stack;
    auto made = std::make_unique<Probe>(kKinds[2], on_list);
    const Probe& list = *made;
    stack.push(std::move(made));
    const Size window{1920, 1080};
    const Point hand{1800, 1000};
    CHECK(Shown(stack, window, 1, colours).p.scale == 1);
    CHECK(list.canvas_width() == 1920);
    const int resized = list.resized;
    stack.push(std::make_unique<Probe>(kKinds[3], on_colony));
    {
        const Shown colony(stack, window, 1, colours);
        CHECK(colony.p.scale == 2);  // the automatic size, the whole window
        CHECK(stack.picture_size() == colony.p.logical);
        ui::InputEvent move;
        move.type = ui::InputEvent::Type::mouse_move;
        move.pos = colony.pointed(hand);
        stack.handle(move);
        CHECK(on_colony == Point{900, 500});
    }
    CHECK(list.resized == resized);  // it keeps its canvas while it is hidden, so its line and its place too
    CHECK(list.canvas_width() == 1920);
    ui::InputEvent close;
    close.key = ui::Key::escape;
    stack.handle(close);
    CHECK(stack.top()->name() == "list");
    const Shown back(stack, window, 1, colours);
    CHECK(back.p.scale == 1);
    CHECK(list.resized == resized);
    CHECK(back.pointed(hand) == hand);
    // Another window meanwhile: it hears of it when it is seen.
    CHECK(Shown(stack, {3840, 2160}, 0, colours).p.scale == 4);
    CHECK(list.canvas_width() == 960);
}

// ---- the row of the page Graphics
// ------------------------------------------------------------------------------------

namespace {

// The page Graphics over a window of any size.
struct Page {
    Size window{3840, 2160};
    app::PictureRow row{[this] { return window; }};
    ComfortSettings values;

    std::string shown(Language language = Language::english) {
        row.refresh(values);
        return std::string{ui::setting_choice_label(values, row.row()).in(language)};
    }
    void click(int direction = 0) {
        row.refresh(values);
        (void)ui::step_setting(values, row.row(), direction);
    }
};

}  // namespace

TEST_CASE("picture size: the row offers the steps of the window, the next click is a little smaller (#454)",
          "[app][settings][picture-size]") {
    Page page;
    CHECK(page.shown() == "Automatic (4x)");
    CHECK(page.shown(Language::german) == "Automatisch (4x)");
    page.click();
    CHECK(page.values.picture_size == 3);
    CHECK(page.shown() == "3x");
    page.click();
    CHECK(page.values.picture_size == 2);
    page.click(1);  // the right arrow ends at the smallest
    CHECK(page.values.picture_size == 2);
    page.click(-1);
    CHECK(page.values.picture_size == 3);
    page.click(-1);
    CHECK(page.values.picture_size == 0);
    page.click();
    page.click();
    page.click();
    CHECK(page.values == ComfortSettings{});  // round again

    page.window = {1920, 1080};
    CHECK(page.shown() == "Automatic (2x)");
    CHECK(page.row.row().choices.size() == 2);
    page.window = {1280, 720};
    CHECK(page.shown() == "Automatic (1.5x)");
    CHECK(page.shown(Language::german) == "Automatisch (1,5x)");
    page.click();
    CHECK(page.shown() == "1x");
    page.window = {640, 480};
    page.values = {};
    CHECK(page.shown() == "Automatic (1x)");
    page.click();
    CHECK(page.values == ComfortSettings{});  // there is nothing else
}

TEST_CASE("picture size: a step from another window stays chosen, and the page says what is shown (#454)",
          "[app][settings][picture-size]") {
    Page page;
    page.values.picture_size = 3;
    CHECK(page.shown() == "3x");
    CHECK_FALSE(page.row.note(page.row.row()));
    page.window = {1920, 1080};  // too large
    CHECK(page.shown() == "3x");
    REQUIRE(page.row.note(page.row.row()));
    CHECK(page.row.note(page.row.row())->en.starts_with("3x does not fit"));
    page.window = {2560, 1440};  // the automatic size of this one
    CHECK(page.shown() == "3x");
    CHECK_FALSE(page.row.note(page.row.row()));
    page.window = {3840, 2160};
    page.values.picture_size = 1;  // too small
    CHECK(page.shown() == "1x");
    REQUIRE(page.row.note(page.row.row()));
    CHECK(page.row.note(page.row.row())->en.ends_with("it shows 2x."));
    ui::SettingRow other;
    other.key = "vsync";
    CHECK_FALSE(page.row.note(other));
    CHECK(page.values.picture_size == 1);  // looking changes nothing
}

TEST_CASE("picture size: only with Crisp, and Defaults sets back both (#454)", "[app][settings][picture-size]") {
    app::PictureRow row([] { return Size{3840, 2160}; });
    ComfortSettings values;
    CHECK_FALSE(app::picture_size_lock(values, row.row()));
    values.widescreen = Widescreen::fill;
    CHECK(app::picture_size_lock(values, row.row()));
    values.widescreen = Widescreen::off;
    CHECK(app::picture_size_lock(values, row.row()));
    ui::SettingRow other;
    other.key = "vsync";
    CHECK_FALSE(app::picture_size_lock(values, other));

    values.widescreen = Widescreen::fill;
    values.picture_size = 2;
    std::vector<ui::SettingRow> all = ui::settings_rows();
    all.push_back(row.row());
    ComfortSettings told;
    ui::SettingsScreen screen(nullptr, values, [&told](const ComfortSettings& v, bool) { told = v; },
                              {.title = {"T", "T"}, .rows = ui::page_rows(ui::SettingsPage::graphics, all)});
    screen.set_lock([&screen](const ui::SettingRow& r) { return app::picture_size_lock(screen.values(), r); });
    screen.set_refresh([&row](ComfortSettings& v, std::vector<ui::SettingRow>& rows) { row.refresh(rows, v); });
    // The button Defaults.
    const render::Rect button = screen.layout().button(ui::PageButton::standard);
    for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
        ui::InputEvent e;
        e.type = type;
        e.pos = {button.x + button.w / 2, button.y + button.h / 2};
        screen.handle(e);
    }
    CHECK(told.widescreen == Widescreen::crisp);
    CHECK(told.picture_size == 0);
}
