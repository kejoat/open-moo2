// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// All settings of the picture together (#1551): a click lands on the dot one sees, whatever use of a wide window, size
// of the picture, resolution and look of an old monitor are set, on ordinary screens and on painted scenes. The window
// is read back after drawing. Without a look in every run with SDL's software renderer; with the looks on a real
// graphics card in a window that is never shown, so by hand: "[monitor]".
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "../../src/app/src/scene_stage.hpp"
#include "../../src/app/src/wide_stage.hpp"
#include "openmoo2/app/options.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/platform/platform.hpp"
#include "openmoo2/platform/window.hpp"
#include "openmoo2/render/scaling.hpp"

using namespace openmoo2;
using render::Point;
using render::Rect;
using render::Size;

namespace {

constexpr std::int32_t kSpot = 7;  // edge of a white spot in dots

render::Rgba32Image black(Size size) {
    render::Rgba32Image out{.size = size, .bytes = {}};
    out.bytes.assign(static_cast<std::size_t>(size.w) * static_cast<std::size_t>(size.h) * 4, 0);
    for (std::size_t i = 3; i < out.bytes.size(); i += 4) {
        out.bytes[i] = 255;
    }
    return out;
}

void fill_white(render::Rgba32Image& picture, Rect r) {
    r = render::intersect(r, {0, 0, picture.size.w, picture.size.h});
    for (std::int32_t y = r.y; y < r.y + r.h; ++y) {
        auto* row = picture.bytes.data() + static_cast<std::size_t>(y) * picture.pitch();
        std::fill_n(row + static_cast<std::size_t>(r.x) * 4, static_cast<std::size_t>(r.w) * 4, std::uint8_t{255});
    }
}

// The four corners, the middles of the four edges, the middle, and one between the middle and each corner.
std::vector<Rect> spots(Size canvas) {
    std::vector<Rect> out;
    for (const std::int32_t y : {0, 1, 2}) {
        for (const std::int32_t x : {0, 1, 2}) {
            out.push_back({(canvas.w - kSpot) * x / 2, (canvas.h - kSpot) * y / 2, kSpot, kSpot});
        }
    }
    for (const std::int32_t y : {1, 3}) {
        for (const std::int32_t x : {1, 3}) {
            out.push_back({(canvas.w - kSpot) * x / 4, (canvas.h - kSpot) * y / 4, kSpot, kSpot});
        }
    }
    return out;
}

// Those of a painted scene. In a picture smaller than its dots only the screen in its middle counts, where the buttons
// are: the scene beside it can lie a dot off there, because the picture has a whole number of pixels.
std::vector<Rect> scene_spots(const render::Presentation& p) {
    if (p.dest.w >= p.logical.w) {
        return spots(p.logical);
    }
    std::vector<Rect> out = spots(render::kClassicSize);
    const Point origin = app::picture_origin(p.logical, render::kClassicSize);
    for (Rect& r : out) {
        r.x += origin.x;
        r.y += origin.y;
    }
    return out;
}

// The spots as an ordinary screen has them, one pixel for a dot.
render::Rgba32Image screen_with_spots(Size canvas) {
    render::Rgba32Image out = black(canvas);
    for (const Rect& r : spots(canvas)) {
        fill_white(out, r);
    }
    return out;
}

// The same dots painted with the window's own pixels, where app::SceneStage lays the screen over a scene.
render::Rgba32Image scene_with_spots(const app::SceneArea& area, const render::Presentation& p) {
    render::Rgba32Image out = black(area.frame.area);
    const Point origin = app::picture_origin(p.logical, render::kClassicSize);
    const auto pixel = [&](double start, std::int32_t dot) {
        return static_cast<std::int32_t>(start + dot * area.frame.scale + 0.5);
    };
    for (const Rect& r : scene_spots(p)) {
        // Shifted by a whole number, so that the cast above rounds the places left of the window down, too.
        constexpr std::int32_t kAway = 100;
        const std::int32_t x0 = pixel(area.frame.left + kAway, r.x - origin.x) - kAway;
        const std::int32_t y0 = pixel(area.frame.top + kAway, r.y - origin.y) - kAway;
        const std::int32_t x1 = pixel(area.frame.left + kAway, r.x + r.w - origin.x) - kAway;
        const std::int32_t y1 = pixel(area.frame.top + kAway, r.y + r.h - origin.y) - kAway;
        fill_white(out, {x0, y0, x1 - x0, y1 - y0});
    }
    return out;
}

template <class Present>
render::Rgba32Image shown(platform::Window& window, Present present) {
    render::Rgba32Image got;
    window.grab_next_frame([&got](const render::Rgba32Image& image) { got = image; });
    present();
    return got;
}

// How many lit pixels of the window a click would take to a dot that is not one of the spots, and which spots are not
// to be seen at all. One dot of play: a pixel on the edge of two dots shows a mixture.
struct Missed {
    std::int64_t pixels = 0;
    std::int64_t spots = 0;
};
Missed missed(const render::Rgba32Image& window, const render::Presentation& p, const std::vector<Rect>& places) {
    constexpr std::uint8_t kLit = 100;  // above what the glow puts round a spot
    std::vector<std::int64_t> seen(places.size(), 0);
    const std::int32_t play = 1 + (p.dest.w > 0 ? p.logical.w / p.dest.w : 0);
    Missed out;
    for (std::int32_t y = 0; y < window.size.h; ++y) {
        const std::uint8_t* at = window.bytes.data() + static_cast<std::size_t>(y) * window.pitch();
        for (std::int32_t x = 0; x < window.size.w; ++x, at += 4) {
            if (at[1] < kLit) {
                continue;
            }
            const Point dot = render::window_to_logical(p, {x, y});
            const auto spot = std::ranges::find_if(places, [&](const Rect& r) {
                return dot.x >= r.x - play && dot.x < r.x + r.w + play && dot.y >= r.y - play &&
                       dot.y < r.y + r.h + play;
            });
            if (spot == places.end()) {
                ++out.pixels;
            } else {
                ++seen[static_cast<std::size_t>(spot - places.begin())];
            }
        }
    }
    out.spots = std::ranges::count(seen, 0);
    return out;
}

// For looking at them: an ordinary screen, the same as a scene, and the scene shown as a film, all on grey ground.
// OPENMOO2_CURVE_DUMP: the folder.
void write_pictures(platform::Window& window, const render::Presentation& p, const app::SceneArea& area) {
    const std::string folder = content::environment_variable("OPENMOO2_CURVE_DUMP");
    if (folder.empty()) {
        return;
    }
    const auto on_grey = [](render::Rgba32Image picture) {
        std::ranges::transform(picture.bytes, picture.bytes.begin(),
                               [](std::uint8_t v) { return std::max(v, std::uint8_t{90}); });
        return picture;
    };
    const auto write = [&](const char* name, const render::Rgba32Image& picture) {
        std::vector<std::uint8_t> rgb;
        for (std::size_t i = 0; i < picture.bytes.size(); i += 4) {
            rgb.insert(rgb.end(), {picture.bytes[i], picture.bytes[i + 1], picture.bytes[i + 2]});
        }
        const auto png = formats::encode_png_rgb(static_cast<std::uint32_t>(picture.size.w),
                                                 static_cast<std::uint32_t>(picture.size.h), rgb);
        std::ofstream file(content::from_utf8(folder) / name, std::ios::binary);
        for (const std::uint8_t byte : png) {
            file.put(static_cast<char>(byte));
        }
        CHECK(file.good());
    };
    const render::Rgba32Image screen = on_grey(screen_with_spots(p.logical));
    const render::Rgba32Image scene = on_grey(scene_with_spots(area, p));
    write("screen.png", shown(window, [&] { window.present(screen, p); }));
    write("scene.png", shown(window, [&] { window.present_scene(scene, area.place, true, p); }));
    write("scene-as-film.png", shown(window, [&] { window.present_film(&scene, area.place, true); }));
}

struct Look {
    std::string name;
    MonitorValues values;
};

// Every use of a wide window x every size of the picture x every resolution x every look, in one window. Returns how
// many pictures were looked at.
int check_all(platform::Window& window, std::span<const Look> looks) {
    constexpr std::array<Size, 5> kResolutions{{{}, {1024, 768}, {1280, 720}, {1600, 1200}, {2560, 1080}}};
    const Size out = window.output_size();
    const app::Options player;
    int looked = 0;
    for (const Look& look : looks) {
        window.set_monitor_look(look.values);
        for (const Widescreen use : {Widescreen::off, Widescreen::crisp, Widescreen::fill}) {
            for (const int step : {0, 1, 2}) {
                for (const Size resolution : kResolutions) {
                    INFO("window " << out.w << "x" << out.h << ", look " << look.name << ", widescreen "
                                   << static_cast<int>(use) << ", picture size " << step << ", resolution "
                                   << resolution.w << "x" << resolution.h);
                    // An ordinary screen.
                    const render::Presentation p =
                        window.layout(app::run_scaling(player, use, false, step), resolution);
                    CHECK(p.curve == look.values.curve);
                    const render::Rgba32Image flat = screen_with_spots(p.logical);
                    const Missed screen = missed(shown(window, [&] { window.present(flat, p); }), p, spots(p.logical));
                    CHECK(screen.pixels == 0);
                    CHECK(screen.spots == 0);
                    ++looked;
                    if (!app::uses_wide_stage(player, use)) {
                        continue;  // the original's picture: no scene is painted there
                    }
                    // A painted scene, which fills the height whatever size is chosen.
                    const render::Presentation q = window.layout(app::run_scaling(player, use, true, step), resolution);
                    const app::SceneArea area = app::scene_area(q, out, render::kClassicSize);
                    const render::Rgba32Image painted = scene_with_spots(area, q);
                    const Missed scene = missed(
                        shown(window, [&] { window.present_scene(painted, area.place, true, q); }), q, scene_spots(q));
                    CHECK(scene.pixels == 0);
                    CHECK(scene.spots == 0);
                    ++looked;
                }
            }
        }
    }
    return looked;
}

}  // namespace

TEST_CASE("picture settings: a click lands on the dot one sees, without a look (#1551)", "[platform][scaling]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    const std::array<Look, 1> none{{{"off", {}}}};
    for (const Size size : {Size{1366, 768}, Size{1024, 768}, Size{1720, 720}, Size{800, 1100}}) {
        platform::Window window({.title = "test", .size = size, .resizable = false, .vsync = false, .unseen = true});
        REQUIRE(window.output_size() == size);
        CHECK(check_all(window, none) == 75);
    }
}

TEST_CASE("picture settings: a click lands on the dot one sees, with every look of an old monitor (#1551)",
          "[platform][scaling][monitor]") {
    if (content::environment_variable("SDL_VIDEO_DRIVER") == "offscreen") {
        SKIP("no graphics card in this run");
    }
    std::unique_ptr<platform::Platform> platform;
    try {
        platform = std::make_unique<platform::Platform>(platform::InitOptions{.app_name = "openmoo2-test"});
    } catch (const platform::PlatformError& e) {
        SKIP("no desktop here: " << e.what());
    }
    const std::array<Look, 5> looks{
        {{"off", {}},
         {"light", kMonitorLight},
         {"strong", kMonitorStrong},
         {"curve only", {.curve = 100}},
         {"everything", {.scanlines = 40, .stripes = 30, .glow = 40, .corners = 30, .curve = 100}}}};
    for (const Size size : {Size{1920, 1080}, Size{1600, 1200}, Size{2560, 1080}, Size{1080, 1440}}) {
        platform::Window window(
            {.title = "test", .size = size, .resizable = false, .vsync = false, .hidden = true, .unseen = true});
        if (window.output_size() != size) {
            SKIP("no hidden window of the wanted size here");
        }
        window.set_monitor_look({.curve = 100});
        if (window.monitor_state() != platform::MonitorState::on) {
            SKIP("no graphics card with shaders here");
        }
        if (size == Size{1920, 1080}) {
            // The test can see the fault: a scene shown as a film is bent over the whole window, also over the bars.
            const render::Presentation p = window.layout(app::run_scaling({}, Widescreen::fill, true), {1024, 768});
            const app::SceneArea area = app::scene_area(p, size, render::kClassicSize);
            const render::Rgba32Image painted = scene_with_spots(area, p);
            CHECK(missed(shown(window, [&] { window.present_film(&painted, area.place, true); }), p, scene_spots(p))
                      .pixels > 100);
            write_pictures(window, p, area);
        }
        CHECK(check_all(window, looks) == 375);
    }
}
