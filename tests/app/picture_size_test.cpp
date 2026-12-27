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
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../src/app/src/wide_stage.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/picture_row.hpp"
#include "openmoo2/app/settings_host.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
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
        stack.set_canvas(
            app::wide_canvas(player, Widescreen::crisp, p),
            {.now = p.chosen,
             .box_factor = factor,
             .other_canvases = step > 0,
             .automatic = app::wide_canvas(player, Widescreen::crisp, layout(player, Widescreen::crisp, window, 0))});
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
            CHECK(layout(classic, Widescreen::crisp, window, step).logical == Size{640, 480});
            // So is a step the window has no room for, and the automatic one itself.
            const int largest = std::min(window.w / 640, window.h / 480);
            const int automatic = layout(player, Widescreen::crisp, window, 0).scale;
            CHECK(same(player, Widescreen::crisp, false) == (step == 0 || step > largest || step == automatic));
            // "Fill" takes the same steps, and has the window's largest whole one to choose as well (#1117).
            const int filled = layout(player, Widescreen::fill, window, 0).scale;
            CHECK(same(player, Widescreen::fill, false) == (step == 0 || step > largest || step == filled));
            if (const auto chosen = layout(player, Widescreen::fill, window, step); chosen.chosen) {
                const auto crisp = layout(player, Widescreen::crisp, window, step);
                CHECK(chosen.logical == crisp.logical);
                CHECK(chosen.dest == crisp.dest);
                CHECK(chosen.dest.w >= window.w);
                CHECK(chosen.dest.h >= window.h);
            }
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
    CHECK(step_for({3840, 2160}, 2, kEndless, Widescreen::fill) == 2);
    CHECK(step_for({3840, 2160}, 2, {960, 540}, Widescreen::fill) == 4);  // 480 rows before, all of 540 now
    CHECK(step_for({3840, 2160}, 2, {854, 480}, Widescreen::fill) == 0);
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
    // With "Fill" the largest whole step stands for the softened picture; without a step nothing changes.
    CHECK(app::box_factor({3840, 2160}, player, Widescreen::fill, 2) == 2);
    CHECK(app::box_factor({3840, 2160}, player, Widescreen::fill, 4) == 1);
    CHECK(app::box_factor({1920, 1080}, player, Widescreen::fill, 1) == 2);
    CHECK(app::box_factor({3840, 2160}, player, Widescreen::fill, 0) == 1);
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

// The settings with "Crisp", where the automatic size is a whole one in most windows.
ComfortSettings crisp() {
    ComfortSettings out;
    out.widescreen = Widescreen::crisp;
    return out;
}

// The page Graphics over a window of any size.
struct Page {
    Size window{3840, 2160};
    app::PictureRow row{[this] { return window; }};
    ComfortSettings values = crisp();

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
    CHECK(page.values == crisp());  // round again

    page.window = {1920, 1080};
    CHECK(page.shown() == "Automatic (2x)");
    CHECK(page.row.row().choices.size() == 2);
    page.window = {1280, 720};
    CHECK(page.shown() == "Automatic (1.5x)");
    CHECK(page.shown(Language::german) == "Automatisch (1,5x)");
    page.click();
    CHECK(page.shown() == "1x");
    page.window = {640, 480};
    page.values = crisp();
    CHECK(page.shown() == "Automatic (1x)");
    page.click();
    CHECK(page.values == crisp());  // there is nothing else, and the page says why
    REQUIRE(page.row.note(page.row.row()));
    CHECK(page.row.note(page.row.row())->en == "This window is too small for another size.");
    for (const Size window : {Size{3840, 1080}, Size{3840, 1200}, Size{1440, 2560}}) {
        CAPTURE(window.w, window.h);
        page.window = window;
        CHECK(page.shown() == "Automatic (2x)");
        REQUIRE(page.row.note(page.row.row()));
        CHECK(page.row.note(page.row.row())->en == "No smaller size in this window: 1x would be too small to read.");
        // Chosen in another window: that is the reason, not that it would not fit.
        page.values.picture_size = 1;
        CHECK(page.shown() == "1x");
        REQUIRE(page.row.note(page.row.row()));
        CHECK(page.row.note(page.row.row())->en ==
              "1x would be too small to read in this window: it shows the automatic size.");
        page.values.picture_size = 0;
    }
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

TEST_CASE("picture size: a scene beside a screen of another scale gets a fade, at every step (#1117)",
          "[app][scaling][wide][picture-size]") {
    const app::Options player;
    const auto fades = [&](Size window, Widescreen setting, int step) {
        return app::scene_changes_scale(window, player, setting, step);
    };
    CHECK_FALSE(fades({1920, 1080}, Widescreen::fill, 0));  // the scene has the size of every other screen
    CHECK(fades({1920, 1080}, Widescreen::fill, 1));
    CHECK(fades({1920, 1080}, Widescreen::fill, 2));
    CHECK(fades({1920, 1080}, Widescreen::crisp, 0));
    CHECK_FALSE(fades({2560, 1440}, Widescreen::crisp, 0));  // 480 rows both ways
    CHECK(fades({2560, 1440}, Widescreen::crisp, 2));
    CHECK_FALSE(fades({1920, 1080}, Widescreen::off, 1));
    app::Options classic;
    classic.presentation = app::Presentation::classic;
    CHECK_FALSE(app::scene_changes_scale({1920, 1080}, classic, Widescreen::fill, 1));
}

TEST_CASE("picture size: with Fill, too, not with Off, and Defaults sets back both (#454, #1117)",
          "[app][settings][picture-size]") {
    app::PictureRow row([] { return Size{3840, 2160}; });
    ComfortSettings values;
    values.widescreen = Widescreen::crisp;
    CHECK_FALSE(app::picture_size_lock(values, row.row()));
    values.widescreen = Widescreen::fill;
    CHECK_FALSE(app::picture_size_lock(values, row.row()));
    // Automatic is softened there, so the window's largest whole step is a choice of its own.
    app::PictureRow filled([] { return Size{1920, 1080}; });
    filled.refresh(values);
    REQUIRE(filled.row().choices.size() == 3);
    CHECK(filled.row().choices[0].label.en == "Automatic (2.3x)");
    CHECK(filled.row().choices[1].label.en == "2x");
    CHECK(filled.row().choices[2].label.de == "1x");
    values.widescreen = Widescreen::off;
    CHECK(app::picture_size_lock(values, row.row()));
    ui::SettingRow other;
    other.key = "vsync";
    CHECK_FALSE(app::picture_size_lock(values, other));

    values.widescreen = Widescreen::off;  // no default, whatever new players get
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
    const Point on_it{button.x + button.w / 2, button.y + button.h / 2};
    CHECK(screen.click_sound(on_it) == ui::ClickSound::button);
    for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
        ui::InputEvent e;
        e.type = type;
        e.pos = on_it;
        screen.handle(e);
    }
    CHECK(told.widescreen == default_comfort_settings().widescreen);
    CHECK(told.picture_size == 0);
    // What a new player has is the default: nothing is left to set back.
    ui::SettingsScreen fresh(nullptr, default_comfort_settings(), {},
                             {.title = {"T", "T"}, .rows = ui::page_rows(ui::SettingsPage::graphics, all)});
    CHECK(fresh.click_sound(on_it) == ui::ClickSound::none);
}

namespace {

// A key opens the screen behind it with the original's fade.
class Opener final : public ui::Screen {
public:
    explicit Opener(std::unique_ptr<ui::Screen> behind) : behind_(std::move(behind)) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "opener"; }
    ui::Transition handle(const ui::InputEvent& event) override {
        return event.type == ui::InputEvent::Type::key_down
                   ? ui::Transition::push(std::move(behind_)).fading(true, true)
                   : ui::Transition::stay();
    }
    void draw(ui::Surface& surface) override { surface.fill(0); }

private:
    std::unique_ptr<ui::Screen> behind_;
};

}  // namespace

TEST_CASE("picture size: after a fade the new screen hears once where the pointer rests (#454)",
          "[app][wide][picture-size]") {
    std::optional<Point> pointed;
    ui::ScreenStack stack;
    stack.set_fade_speed(100);
    stack.push(std::make_unique<Opener>(std::make_unique<Probe>(kKinds[3], pointed)));
    app::PointerNews news;
    CHECK_FALSE(news.tell(stack, {500, 300}));  // nothing has changed
    ui::InputEvent open;
    open.key = ui::Key::enter;
    stack.handle(open);
    REQUIRE(stack.fading());
    news.size_changed();
    int waited = 0;
    while (stack.fading() && waited < 1000) {
        CHECK_FALSE(news.tell(stack, {500, 300}));
        CHECK_FALSE(pointed);
        stack.tick();
        ++waited;
    }
    CHECK(waited > 1);
    REQUIRE(stack.top()->name() == "colony");
    CHECK(news.tell(stack, {500, 300}));
    CHECK(pointed == Point{500, 300});
    pointed.reset();
    CHECK_FALSE(news.tell(stack, {500, 300}));  // once is enough: the keys' choice stays
    CHECK_FALSE(pointed);
}

namespace {

// Hears of the pointer, and that it is away.
class Listener final : public ui::Screen {
public:
    explicit Listener(std::vector<std::string>& heard) : heard_(heard) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "listener"; }
    ui::Transition handle(const ui::InputEvent& event) override {
        heard_.push_back(event.type == ui::InputEvent::Type::mouse_move ? "move" : "other");
        return ui::Transition::stay();
    }
    void pointer_left() override { heard_.emplace_back("left"); }
    void draw(ui::Surface& surface) override { surface.fill(0); }

private:
    std::vector<std::string>& heard_;
};

}  // namespace

TEST_CASE("picture size: another window tells a wide screen where the pointer rests, and nothing scrolls (#1556)",
          "[app][wide][picture-size]") {
    using Heard = std::vector<std::string>;
    const app::Options player;
    const auto automatic = [&](Size window) { return layout(player, Widescreen::crisp, window, 0); };
    const render::Presentation wide = automatic({2560, 1080});
    const render::Presentation narrow = automatic({1024, 768});
    CHECK(app::pointer_has_moved(wide, narrow, true, true));
    CHECK_FALSE(app::pointer_has_moved(wide, wide, true, true));     // the same picture
    CHECK_FALSE(app::pointer_has_moved(wide, narrow, true, false));  // Classic, Widescreen off
    CHECK_FALSE(app::pointer_has_moved(wide, narrow, false, true));  // another screen or setting, as before
    const render::Presentation chosen = layout(player, Widescreen::crisp, {2560, 1080}, 1);
    REQUIRE(chosen.chosen);
    CHECK(app::pointer_has_moved(wide, chosen, false, true));

    Heard heard;
    ui::ScreenStack stack;
    stack.push(std::make_unique<Listener>(heard));
    app::PointerNews news;
    const auto told = [&](bool outside) {
        heard.clear();
        CHECK(news.tell(stack, {500, 300}, outside));
        return heard;
    };
    news.size_changed(true);  // the place is a guess until the pointer moves
    CHECK(told(false) == Heard{"move", "left"});
    news.size_changed();
    CHECK(told(false) == Heard{"move"});  // the guess is forgotten
    news.size_changed();
    CHECK(told(true) == Heard{"move", "left"});  // the pointer is outside the window
}

// ---- the page over the map: its own line changes its size under the pointer ----------------------------------------

namespace {

// The program's way with the page open over the map (app.cpp, lay_out_again), with a hand that stays at a pixel of the
// window.
struct PageOverMap {
    Size window;
    formats::Vga6Palette colours = all_different();
    std::optional<Point> on_map;
    int monitor = 0;  // rows that would change something else, right above the line
    int resolution = 0;
    int clicked_beside = 0;
    std::vector<ui::SettingChoice> choices{{0, {"a", "a"}}, {1, {"b", "b"}}, {2, {"c", "c"}}};
    app::PictureRow row{[this] { return window; }};
    ComfortSettings told;
    ui::ScreenStack stack;
    ui::SettingsScreen* page = nullptr;
    std::optional<Shown> now;
    Point hand{};

    explicit PageOverMap(Size size, int step = 0) : window(size) {
        told.picture_size = step;
        std::vector<ui::SettingRow> all = ui::settings_rows();
        const auto other = [&](std::string_view key, int& value) {
            ui::SettingRow r;
            r.key = key;
            r.kind = ui::SettingKind::choice;
            r.label = r.help = {"x", "x"};
            r.get = [&value](const ComfortSettings&) { return value; };
            r.set = [&value](ComfortSettings&, int n) { value = n; };
            r.choices = choices;
            all.push_back(r);
        };
        other("start_as", clicked_beside);
        other("monitor", monitor);
        other("resolution", resolution);
        other("vsync", clicked_beside);
        row.refresh(told);
        all.push_back(row.row());
        auto made = std::make_unique<ui::SettingsScreen>(
            nullptr, told, [this](const ComfortSettings& v, bool) { told = v; },
            ui::SettingsList{.title = {"T", "T"}, .rows = ui::page_rows(ui::SettingsPage::graphics, all)});
        made->set_refresh([this](ComfortSettings& v, std::vector<ui::SettingRow>& rows) { row.refresh(rows, v); });
        page = made.get();
        stack.push(std::make_unique<Probe>(kKinds[0], on_map));
        stack.push(std::move(made));
        now.emplace(stack, window, told.picture_size, colours);
    }
    // The place of a line of the page, `column` dots from its left edge, at most its right end.
    [[nodiscard]] Point line(std::string_view key, std::int32_t column) const {
        for (std::size_t v = 0; v < page->layout().visible(); ++v) {
            const ui::SettingsLine* l = page->line_at(v);
            if (l != nullptr && !l->heading && page->rows()[l->row].key == key) {
                const render::Rect r = page->layout().line(v);
                return {r.x + std::min(column, r.w - 1), r.y + r.h / 2};
            }
        }
        throw std::logic_error("no line of the page has the key " + std::string{key});
    }
    // The hand goes to a place of the page.
    void go(Point own) {
        const Point at = page->in_picture(own);
        hand = render::logical_to_window(now->p, {at.x + now->origin.x, at.y + now->origin.y});
        send(ui::InputEvent::Type::mouse_move);
    }
    void send(ui::InputEvent::Type type) {
        ui::InputEvent e;
        e.type = type;
        e.pos = now->pointed(hand);
        stack.handle(e);
    }
    void press(ui::Key key) {
        ui::InputEvent e;
        e.key = key;
        stack.handle(e);
        follow();
    }
    void click() {
        send(ui::InputEvent::Type::mouse_down);
        send(ui::InputEvent::Type::mouse_up);
        follow();
    }
    void follow(std::optional<Size> other_window = std::nullopt) {
        const render::Presentation before = now->p;
        const Point own = page->in_frame(now->pointed(hand));
        window = other_window.value_or(window);
        now.emplace(stack, window, told.picture_size, colours);
        if (now->p == before) {
            return;
        }
        page->resized(other_window ? std::nullopt : std::optional{own}, now->pointed(hand));
        send(ui::InputEvent::Type::mouse_move);
    }
    [[nodiscard]] std::string_view focus() const {
        return page->focus() ? page->rows()[*page->focus()].key : std::string_view{};
    }
    // The whole page lies in the window.
    [[nodiscard]] bool inside() const {
        const render::Rect r = page->in_picture(page->layout().panel().rect());
        const Point first = render::logical_to_window(now->p, {r.x + now->origin.x, r.y + now->origin.y});
        const Point last =
            render::logical_to_window(now->p, {r.x + r.w - 1 + now->origin.x, r.y + r.h - 1 + now->origin.y});
        return first.x >= 0 && first.y >= 0 && last.x < window.w && last.y < window.h;
    }
};

constexpr std::array<Size, 9> kPageWindows{{{2560, 1440},
                                            {3840, 2160},
                                            {3440, 1440},
                                            {5120, 1440},
                                            {5120, 2160},
                                            {2560, 1600},
                                            {1280, 720},
                                            {1366, 768},
                                            {1920, 1080}}};

}  // namespace

TEST_CASE("picture size: clicks at the same pixel of the window stay on the line (#454)",
          "[app][settings][picture-size]") {
    for (const Size window : kPageWindows) {
        for (const std::int32_t column : {2, 40, 170, 300, 400}) {
            CAPTURE(window.w, window.h, column);
            PageOverMap f(window);
            f.go(f.line("picture_size", column));
            REQUIRE(f.focus() == "picture_size");
            const Point place = f.page->in_picture(Point{0, 0});
            const std::size_t sizes = f.row.row().choices.size();
            REQUIRE(sizes >= 2);
            std::set<int> seen;
            for (std::size_t n = 0; n < sizes; ++n) {
                CAPTURE(n);
                f.click();
                seen.insert(f.told.picture_size);
                CHECK(f.focus() == "picture_size");
                CHECK(f.inside());
            }
            CHECK(seen.size() == sizes);  // every click another size, the last one automatic again
            CHECK(f.told.picture_size == 0);
            CHECK(f.page->in_picture(Point{0, 0}) == place);  // and the page where it was
            CHECK(f.monitor == 0);
            CHECK(f.resolution == 0);
            CHECK(f.clicked_beside == 0);
            CHECK(f.told == ComfortSettings{});
        }
    }
}

TEST_CASE("picture size: where the line cannot stay under the pointer a click there does nothing (#454)",
          "[app][settings][picture-size]") {
    // Opened at the smaller size, in the middle; the larger page has no room to move up or down.
    PageOverMap f({2560, 1440}, 2);
    f.go(f.line("picture_size", 170));
    f.click();
    REQUIRE(f.told.picture_size == 0);
    CHECK(f.inside());
    const Point own = f.page->in_frame(f.now->pointed(f.hand));
    REQUIRE(own.y != f.line("picture_size", 170).y);
    CHECK(f.focus() == "picture_size");  // the changed line keeps the light and its explanation
    CHECK(f.page->click_sound(own) == ui::ClickSound::none);
    const ComfortSettings before = f.told;
    for (int n = 0; n < 3; ++n) {
        f.click();
    }
    CHECK(f.told == before);
    CHECK(f.monitor + f.resolution + f.clicked_beside == 0);
    // Once the pointer moves, everything counts again where it is.
    f.go(f.line("monitor", 170));
    CHECK(f.focus() == "monitor");
    f.click();
    CHECK(f.monitor == 1);
    f.go(f.line("picture_size", 170));
    f.click();
    CHECK(f.told.picture_size == 2);
    CHECK(f.monitor == 1);
}

TEST_CASE("picture size: the line chosen with the keys stays while the pointer rests elsewhere (#454)",
          "[app][settings][picture-size]") {
    for (const Size window : kPageWindows) {
        CAPTURE(window.w, window.h);
        PageOverMap f(window);
        f.go(f.line("monitor", 170));
        while (f.focus() != "picture_size") {
            f.press(ui::Key::down);
        }
        std::set<int> seen;
        for (std::size_t n = 0; n < f.row.row().choices.size(); ++n) {
            f.press(ui::Key::space);
            seen.insert(f.told.picture_size);
            CHECK(f.focus() == "picture_size");
            CHECK(f.inside());
        }
        CHECK(seen.size() == f.row.row().choices.size());
        CHECK(f.monitor + f.resolution + f.clicked_beside == 0);
        // The pointer beside the page: it stays in the middle.
        PageOverMap away(window);
        away.hand = {3, 3};
        away.send(ui::InputEvent::Type::mouse_move);
        while (away.focus() != "picture_size") {
            away.press(ui::Key::down);
        }
        away.press(ui::Key::space);
        CHECK(away.page->frame_x() == ui::frame_left(away.stack.box_scale().picture.w, 0));
        CHECK(away.page->frame_y() == ui::frame_top(away.stack.box_scale().picture.h, 0));
        CHECK(away.focus() == "picture_size");
    }
}

TEST_CASE("picture size: another window puts the page into its middle again (#454)", "[app][settings][picture-size]") {
    PageOverMap f({2560, 1440});
    f.go(f.line("picture_size", 400));
    f.click();
    REQUIRE(f.told.picture_size == 2);
    REQUIRE(f.page->frame_x() != ui::frame_left(f.stack.box_scale().picture.w, 0));
    f.follow(Size{1920, 1080});
    CHECK(f.page->frame_x() == ui::frame_left(f.stack.box_scale().picture.w, 0));
    CHECK(f.page->frame_y() == ui::frame_top(f.stack.box_scale().picture.h, 0));
    CHECK(f.inside());
    CHECK(f.told.picture_size == 2);  // it stays chosen
}

// The galaxy that fits the window (#1083) is asked for while a menu is open, but it is the map it has to fill.
TEST_CASE("picture size: the canvas of the map, whatever screen is open", "[app][widescreen][newgame]") {
    const app::Options player;
    const auto canvas = [&player](Size window, int chosen) {
        return app::map_canvas(window, player, Widescreen::crisp, chosen);
    };
    CHECK(canvas({1920, 1080}, 0) == Size{960, 540});
    CHECK(canvas({1920, 1080}, 1) == Size{1920, 1080});
    CHECK(canvas({5120, 1440}, 0).w <= 1280);  // the automatic size ends there
    CHECK(canvas({5120, 1440}, 2) == Size{2560, 720});
    app::Options classic;
    classic.presentation = app::Presentation::classic;
    CHECK(app::map_canvas({5120, 1440}, classic, Widescreen::crisp, 2) == Size{640, 480});
    CHECK(app::map_canvas({5120, 1440}, player, Widescreen::off, 2) == Size{640, 480});
    // What the start of a game makes of it, with eight empires in a large galaxy.
    const auto shape = [&canvas](Size window, int chosen) {
        const render::ClipRect area = ui::MapLayout::for_canvas(canvas(window, chosen)).area();
        return sim::shape_for_window(area.x2 - area.x1 + 1, area.y2 - area.y1 + 1, 2, std::uint8_t{8});
    };
    CHECK(shape({5120, 1440}, 0) == sim::GalaxyShape::wide_21_9);
    CHECK(shape({5120, 1440}, 2) == sim::GalaxyShape::wide_32_9);
    CHECK(shape({3440, 1440}, 0) == sim::GalaxyShape::wide_21_9);
    CHECK(shape({3440, 1440}, 2) == sim::GalaxyShape::wide_21_9);
    CHECK(shape({1920, 1080}, 1) == sim::GalaxyShape::wide_16_9);
}
