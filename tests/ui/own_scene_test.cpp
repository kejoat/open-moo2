// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Audience, news and the invaders' room in a picture of the player's own (#1021): the middle fits the original's
// painting, only what moves is the original's, and nothing changes without a picture. All paintings are made up here.
#include "openmoo2/ui/own_scene.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <utility>
#include <vector>

#include "openmoo2/render/true_colour.hpp"
#include "openmoo2/ui/audience_screen.hpp"
#include "openmoo2/ui/human_answer_screen.hpp"
#include "openmoo2/ui/invader_room_screen.hpp"
#include "openmoo2/ui/news_screen.hpp"

using namespace openmoo2;

namespace {

// Colours 0 .. 127 are greys from black to white, 128 .. 255 reds.
formats::PalettePart colours() {
    formats::PalettePart part;
    for (std::size_t i = 0; i < 256; ++i) {
        const auto v = static_cast<std::uint8_t>(i % 128 / 2);
        part.colours.push_back(i < 128 ? formats::Vga6{v, v, v} : formats::Vga6{v, 0, 0});
    }
    return part;
}

// A soft painting: grey hills between the colours 30 and 70.
render::Framebuffer8 painting() {
    render::Framebuffer8 out(ui::kScreenSize);
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            out.put({x, y},
                    static_cast<std::uint8_t>(30 + (std::abs((x % 160) - 80) / 4) + (std::abs((y % 160) - 80) / 4)));
        }
    }
    return out;
}

formats::Palette rgb() {
    ui::Surface s;
    s.apply(colours());
    return s.rgb_palette();
}

// The player's picture: the painting, `darker` in every colour, enlarged, and blue sides.
std::shared_ptr<const formats::RgbImage> picture_of(const render::Framebuffer8& middle, render::Size size,
                                                    int darker = 0) {
    render::Rgba32Image small;
    render::to_rgba32(middle, rgb(), small);
    const std::int32_t width = 640 * size.h / 480;
    render::Rgba32Image large;
    render::resample({.bytes = small.bytes, .size = small.size, .channels = 4}, {0, 0, 480.0 / size.h}, {width, size.h},
                     large);
    auto out = std::make_shared<formats::RgbImage>();
    out->width = static_cast<std::uint32_t>(size.w);
    out->height = static_cast<std::uint32_t>(size.h);
    const std::int32_t left = (size.w - width) / 2;
    for (std::int32_t y = 0; y < size.h; ++y) {
        for (std::int32_t x = 0; x < size.w; ++x) {
            const bool side = x < left || x >= left + width;
            const std::uint8_t* from = side ? nullptr
                                            : &large.bytes[(static_cast<std::size_t>(y) * large.pitch()) +
                                                           (static_cast<std::size_t>(x - left) * 4)];
            for (std::size_t k = 0; k < 3; ++k) {
                out->rgb.push_back(
                    static_cast<std::uint8_t>(side ? (k == 2 ? 200 : 0) : std::max(from[k] - darker, 0)));
            }
        }
    }
    return out;
}

std::shared_ptr<const ui::OwnHalls> pictures(std::shared_ptr<const formats::RgbImage> picture, int* opened = nullptr) {
    auto out = std::make_shared<ui::OwnHalls>();
    const render::Size size{static_cast<std::int32_t>(picture->width), static_cast<std::int32_t>(picture->height)};
    out->halls.push_back({.name = "a.png", .size = size});
    out->open = [picture, opened](std::size_t) {
        if (opened != nullptr) {
            ++*opened;
        }
        return picture;
    };
    return out;
}

// The painting in the middle of a window, as high as it.
ui::SceneFrame frame_of(render::Size window) {
    const double scale = window.h / 480.0;
    return {.area = window, .left = (window.w - (640 * scale)) / 2, .top = 0, .scale = scale};
}

std::array<int, 3> at(const render::Rgba32Image& p, std::int32_t x, std::int32_t y) {
    const std::uint8_t* c = &p.bytes[(static_cast<std::size_t>(y) * p.pitch()) + (static_cast<std::size_t>(x) * 4)];
    return {c[0], c[1], c[2]};
}
int apart(const std::array<int, 3>& a, const std::array<int, 3>& b) {
    return std::max({std::abs(a[0] - b[0]), std::abs(a[1] - b[1]), std::abs(a[2] - b[2])});
}

// The scene's painting with a red block of 100x100 pixels at (300, 200) that comes and goes.
ui::ScenePainting scene(double shine = 0) {
    ui::ScenePainting out;
    out.still = painting();
    out.colours = rgb();
    render::Framebuffer8 with = out.still;
    with.fill_rect({300, 200, 100, 100}, 250);
    ui::add_moving(out.moving, out, with);
    out.shine = shine;
    out.holes = ui::hole_colours(out.colours);
    return out;
}

// A sprite of the whole screen.
std::shared_ptr<const render::Sprite> sprite(const render::Framebuffer8& picture) {
    auto out = std::make_shared<render::Sprite>();
    out->size = picture.size();
    out->coding = render::Sprite::Coding::raw;
    out->bytes.assign(picture.pixels().begin(), picture.pixels().end());
    return out;
}

constexpr render::Size kWide{1280, 720};

}  // namespace

TEST_CASE("own scene: the middle of the picture lies on the painting in every window", "[ui][own]") {
    const auto same = picture_of(painting(), {1600, 900});
    render::Rgba32Image small;
    render::to_rgba32(painting(), rgb(), small);
    for (const render::Size window :
         {render::Size{1280, 720}, render::Size{1920, 1200}, render::Size{1024, 768}, render::Size{1720, 720}}) {
        CAPTURE(window.w, window.h);
        const ui::SceneFrame frame = frame_of(window);
        ui::ScenePainter painter(*same, frame, scene());
        const render::Rgba32Image& p = painter.paint(painting(), true);
        REQUIRE(p.size == window);
        render::Rgba32Image old;
        const auto left = static_cast<std::int32_t>(std::lround(frame.left));
        const auto width = static_cast<std::int32_t>(std::lround(640 * frame.scale));
        render::resample({.bytes = small.bytes, .size = small.size, .channels = 4}, {0, 0, 1 / frame.scale},
                         {width, window.h}, old);
        int most = 0;
        for (std::int32_t y = 2; y < window.h - 2; y += 7) {
            for (std::int32_t x = 4; x < width - 4; x += 5) {
                most = std::max(most, apart(at(p, left + x, y), at(old, x, y)));
            }
        }
        CHECK(most <= 6);  // twice enlarged against once
        if (frame.left > 20) {
            CHECK(at(p, left - 12, window.h / 2) == std::array<int, 3>{0, 0, 200});  // the player's side
        }
    }
}

TEST_CASE("own scene: only what moves is the original's", "[ui][own]") {
    const auto darker = picture_of(painting(), {1600, 900}, 20);
    const ui::SceneFrame frame = frame_of(kWide);
    ui::ScenePainter alone(*darker, frame, scene());
    const render::Rgba32Image own = alone.paint(painting(), false);  // nothing has moved: the picture itself
    render::Framebuffer8 now = painting();
    now.fill_rect({300, 200, 100, 100}, 250);
    const auto on = [&](std::int32_t x, std::int32_t y) {
        return render::Point{static_cast<std::int32_t>(frame.left + ((x + 0.5) * frame.scale)),
                             static_cast<std::int32_t>((y + 0.5) * frame.scale)};
    };
    const auto pixel = [&](const render::Rgba32Image& p, std::int32_t x, std::int32_t y) {
        const render::Point q = on(x, y);
        return at(p, q.x, q.y);
    };
    const std::array<int, 3> red{rgb().colors[250].r, 0, 0};
    SECTION("what covers the room hides the picture") {
        ui::ScenePainter painter(*darker, frame, scene());
        const render::Rgba32Image& p = painter.paint(now, true);
        CHECK(apart(pixel(p, 350, 250), red) <= 1);
        CHECK(apart(pixel(p, 303, 203), red) <= 12);
        for (const render::Point q : {render::Point{285, 250}, render::Point{415, 250}, render::Point{20, 20}}) {
            CHECK(pixel(p, q.x, q.y) == pixel(own, q.x, q.y));
        }
        // It has moved away: its place shows the original's painting, no edge wanders.
        const std::uint64_t number = painter.number();
        const render::Rgba32Image& gone = painter.paint(painting(), true);
        CHECK(painter.number() != number);
        CHECK(pixel(gone, 350, 250)[0] > pixel(own, 350, 250)[0] + 10);
        // While a room fills, that place is the picture's.
        CHECK(pixel(painter.paint(painting(), false), 350, 250) == pixel(own, 350, 250));
    }
    SECTION("half transparent: the picture shines through instead of the painting") {
        ui::ScenePainting half = scene(0.5);
        half.solid_from = 260;
        ui::ScenePainter painter(*darker, frame, half);
        const render::Rgba32Image& p = painter.paint(now, true);
        CHECK(std::abs(pixel(p, 350, 230)[0] - (red[0] - 10)) <= 1);  // half of the 20 it is darker
        CHECK(apart(pixel(p, 350, 290), red) <= 1);                   // solid below
    }
    SECTION("only light: the difference lies on the picture") {
        render::Framebuffer8 light = painting();
        for (auto& c : light.pixels()) {
            c = static_cast<std::uint8_t>(c + 20);
        }
        ui::ScenePainting fire = scene(1);
        std::ranges::fill(fire.moving, std::uint8_t{1});
        ui::ScenePainter painter(*darker, frame, fire);
        const render::Rgba32Image& p = painter.paint(light, true);
        const int more = rgb().colors[70].r - rgb().colors[50].r;
        CHECK(std::abs(pixel(p, 320, 240)[0] - pixel(own, 320, 240)[0] - more) <= 4);
        // It fades towards the edge of the painting, so the player's side begins without a step.
        CHECK(std::abs(pixel(p, 12, 240)[0] - pixel(own, 12, 240)[0] - (more / 2)) <= 6);
        CHECK(apart(at(p, static_cast<int>(frame.left) + 1, 300), at(own, static_cast<int>(frame.left) + 1, 300)) <= 3);
        CHECK(at(p, static_cast<int>(frame.left) - 8, 300) == at(own, static_cast<int>(frame.left) - 8, 300));
    }
    SECTION("the same picture is painted once") {
        ui::ScenePainter painter(*darker, frame, scene());
        (void)painter.paint(now, true);
        const std::uint64_t number = painter.number();
        (void)painter.paint(now, true);
        CHECK(painter.number() == number);
        ui::ScenePainter other(*darker, frame, scene());
        (void)other.paint(now, true);
        CHECK(other.number() != number);
    }
}

TEST_CASE("own scene: a window or a file that does not fit leaves the original's painting", "[ui][own]") {
    int opened = 0;
    int asked = 0;
    ui::OwnScene own("test");
    const auto about = [&asked] {
        ++asked;
        return scene();
    };
    CHECK_FALSE(own.fit(frame_of(kWide), about));  // no pictures
    CHECK(own.paint(painting()).picture == nullptr);
    own = ui::OwnScene("test");
    own.set_pictures(pictures(picture_of(painting(), {1600, 900}), &opened));
    CHECK_FALSE(own.fit({}, about));  // no window of its own (Classic, scripts)
    // A window higher than 4:3 would have rows without a picture.
    CHECK_FALSE(own.fit({.area = {1280, 1024}, .left = 0, .top = 32, .scale = 2}, about));
    CHECK(opened == 0);
    CHECK(asked == 0);
    CHECK(own.fit(frame_of(kWide), about));
    CHECK(own.fit(frame_of(kWide), about));
    CHECK(opened == 1);
    CHECK(asked == 1);
    const ui::TrueScene shown = own.paint(painting());
    REQUIRE(shown.picture != nullptr);
    CHECK(shown.picture->size == kWide);
    CHECK(shown.holes[0] != shown.holes[1]);
    // The file cannot be read any more, or has another size now.
    auto bad = std::make_shared<ui::OwnHalls>(*pictures(picture_of(painting(), {1600, 900})));
    bad->open = [](std::size_t) { return std::shared_ptr<const formats::RgbImage>{}; };
    ui::OwnScene broken("test");
    broken.set_pictures(bad);
    CHECK_FALSE(broken.fit(frame_of(kWide), about));
    bad->open = [](std::size_t) { return picture_of(painting(), {800, 450}); };
    ui::OwnScene changed("test");
    changed.set_pictures(bad);
    CHECK_FALSE(changed.fit(frame_of(kWide), about));
}

TEST_CASE("own scene: beside its picture an audience is black, the other scenes have the mirror image (#2618)",
          "[ui][own]") {
    const auto own = pictures(picture_of(painting(), {1600, 900}));  // blue sides; 1280 columns wide in 720 rows
    auto art = std::make_shared<ui::AudienceArt>();
    art->palette = colours();
    art->entrance.assign(ui::kAudienceEntranceFrames, painting());
    art->loop.assign(ui::kAudienceLoopPictures, painting());
    art->still = painting();
    ui::AudienceScreen audience({}, art);
    audience.set_own_pictures(own);
    ui::HumanAnswerScreen answer({}, art, {}, {}, ui::HumanAnswer{});
    answer.set_own_pictures(own);
    auto stories = std::make_shared<ui::NewsArt>();
    stories->palette = colours();
    stories->frames = {sprite(painting())};
    stories->stories = {{6, "a", "b"}};
    ui::NewsScreen news(stories, true);
    news.set_own_pictures(own);
    auto cave = std::make_shared<ui::InvaderRoomArt>();
    cave->palette = colours();
    cave->frames = {sprite(painting()), sprite(painting())};
    cave->loop = 1;
    ui::InvaderRoomScreen invaders(cave);
    invaders.set_own_pictures(own, nullptr);
    const auto black = std::array<int, 3>{0, 0, 0};

    // Much wider than the picture: 560 columns at each side.
    const ui::SceneFrame wide = frame_of({2400, 720});
    const render::Rgba32Image studio = *news.true_scene(wide).picture;
    CHECK(at(studio, 559, 300)[2] > 190);
    CHECK(at(studio, 1840, 300)[2] > 190);
    CHECK(at(*invaders.true_scene(wide).picture, 559, 300)[2] > 190);
    for (ui::Screen* const room : {static_cast<ui::Screen*>(&audience), static_cast<ui::Screen*>(&answer)}) {
        const render::Rgba32Image& hall = *room->true_scene(wide).picture;
        for (const std::int32_t x : {0, 300, 559, 560, 1839, 1840, 2399}) {
            CAPTURE(x);
            CHECK(at(hall, x, 300) == black);
        }
        int before = 0;
        for (std::int32_t x = 560; x < 714; ++x) {  // it rises evenly at both sides, without a step
            CAPTURE(x);
            const int blue = at(hall, x, 300)[2];
            CHECK(blue >= before);
            CHECK(blue <= before + 4);
            CHECK(std::abs(at(hall, 2399 - x, 300)[2] - blue) <= 1);
            before = blue;
        }
        CHECK(before > 190);
        for (std::int32_t x = 760; x < 1640; x += 7) {  // the original's painting is not touched
            CHECK(at(hall, x, 300) == at(studio, x, 300));
        }
    }
    // A window that the picture covers shows all of it.
    const ui::SceneFrame covered = frame_of(kWide);
    const render::Rgba32Image all = *news.true_scene(covered).picture;
    CHECK(audience.true_scene(covered).picture->bytes == all.bytes);
}

TEST_CASE("own scene: news, invaders and audience leave the painting open only with a picture", "[ui][own]") {
    render::Framebuffer8 moved = painting();
    moved.fill_rect({300, 200, 100, 100}, 250);
    const auto own = pictures(picture_of(painting(), {1600, 900}));
    const auto count = [](const ui::Surface& s, std::uint8_t colour) {
        return std::ranges::count(s.pixels().pixels(), colour);
    };
    const auto check = [&](ui::Screen& with, ui::Screen& without) {
        ui::Surface a;
        ui::Surface b;
        CHECK(without.true_scene(frame_of(kWide)).picture == nullptr);
        without.draw(b);
        with.draw(a);  // before the window is known: as without
        CHECK(std::ranges::equal(a.pixels().pixels(), b.pixels().pixels()));
        const ui::TrueScene scene = with.true_scene(frame_of(kWide));
        REQUIRE(scene.picture != nullptr);
        for (const std::uint8_t hole : scene.holes) {
            with.set_scene_hole(hole);
            with.draw(a);
            CHECK(count(a, hole) == 640 * 480);  // no fonts here: the whole painting is open
        }
        CHECK(a.palette() == b.palette());
        CHECK(with.true_scene({}).picture == nullptr);  // Classic look again
        with.draw(a);
        CHECK(std::ranges::equal(a.pixels().pixels(), b.pixels().pixels()));
    };
    SECTION("news") {
        auto art = std::make_shared<ui::NewsArt>();
        art->palette = colours();
        art->frames = {sprite(painting()), sprite(moved)};
        art->loop = 1;
        art->stories = {{6, "a", "b"}};
        ui::NewsScreen with(art, true);
        ui::NewsScreen without(art, true);
        with.set_own_pictures(own);
        check(with, without);
        for (const std::uint8_t hole : with.true_scene(frame_of(kWide)).holes) {
            CHECK(hole < 184);  // a story's picture never recolours it
        }
    }
    SECTION("invaders: each of the two paintings by itself") {
        auto art = std::make_shared<ui::InvaderRoomArt>();
        art->palette = colours();
        art->frames = {sprite(painting()), sprite(moved), sprite(painting()), sprite(moved)};
        art->loop = 2;
        ui::InvaderRoomScreen with(art);
        ui::InvaderRoomScreen without(art);
        with.set_own_pictures(own, nullptr);
        check(with, without);
        while (with.frame() < art->loop) {
            (void)with.tick();
        }
        CHECK(with.true_scene(frame_of(kWide)).picture == nullptr);  // the speaker has none
        ui::InvaderRoomScreen speaker(art);
        speaker.set_own_pictures(nullptr, own);
        CHECK(speaker.true_scene(frame_of(kWide)).picture == nullptr);
        while (speaker.frame() < art->loop) {
            (void)speaker.tick();
        }
        CHECK(speaker.true_scene(frame_of(kWide)).picture != nullptr);
    }
    SECTION("audience and the answer of a second human") {
        auto art = std::make_shared<ui::AudienceArt>();
        art->palette = colours();
        art->entrance.assign(ui::kAudienceEntranceFrames, painting());
        art->loop.assign(ui::kAudienceLoopPictures, moved);
        art->still = moved;
        ui::AudienceScreen with({}, art);
        ui::AudienceScreen without({}, art);
        with.set_own_pictures(own);
        check(with, without);
        ui::HumanAnswerScreen answer({}, art, {}, {}, ui::HumanAnswer{});
        ui::HumanAnswerScreen plain({}, art, {}, {}, ui::HumanAnswer{});
        answer.set_own_pictures(own);
        check(answer, plain);
        // The ambassador is half transparent, the light at his feet is not.
        const ui::ScenePainting about = ui::audience_painting(*art);
        CHECK(about.shine > 0.5);
        CHECK(about.solid_from == 320);
        CHECK(std::ranges::count(about.moving, 1) == 100 * 100);
    }
}
