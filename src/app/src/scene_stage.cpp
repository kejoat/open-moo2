// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A true-colour scene with the 256-colour screen, the pointer and the fade over it.
#include "scene_stage.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include "openmoo2/render/true_colour.hpp"
#include "openmoo2/ui/pointer.hpp"

namespace openmoo2::app {
namespace {

// The part of the scene that shows through a pixel, from its colours over the two hole colours; and the pixel's own
// colour. Both drawings equal: nothing shows through.
struct Glass {
    std::array<std::uint8_t, 4> pixel{};  // colours multiplied by its cover, then the cover
};

Glass glass_of(const formats::Rgb& a, const formats::Rgb& b, const formats::Rgb& hole_a, const formats::Rgb& hole_b) {
    const int apart = (hole_b.r - hole_a.r) + (hole_b.g - hole_a.g) + (hole_b.b - hole_a.b);
    const int here = (b.r - a.r) + (b.g - a.g) + (b.b - a.b);
    const int through = apart <= 0 ? 0 : std::clamp(255 * here / apart, 0, 255);
    const auto own = [&](int of, int hole) {
        return static_cast<std::uint8_t>(std::clamp(of - (hole * through / 255), 0, 255));
    };
    return {{own(a.r, hole_a.r), own(a.g, hole_a.g), own(a.b, hole_a.b), static_cast<std::uint8_t>(255 - through)}};
}

// The one or two pixels of the screen under a pixel of the window, and the part of the second one (of 256).
struct Under {
    std::int32_t first = 0;
    std::int32_t second_part = 0;
};

// Pixels of the screen are enlarged to blocks with sharp edges, as in every other window size (render::Presentation):
// a window pixel on the edge of two blocks takes a part of both.
std::vector<Under> under(std::int32_t count, double start, double scale) {
    std::vector<Under> out(static_cast<std::size_t>(std::max(count, 0)));
    for (std::int32_t i = 0; i < count; ++i) {
        const double from = (i - start) / scale;
        const double to = (i + 1 - start) / scale;
        const double first = std::floor(from + 1e-6);
        const double part = to > first + 1 + 1e-6 ? (to - (first + 1)) / (to - from) : 0;
        out[static_cast<std::size_t>(i)] = {static_cast<std::int32_t>(first),
                                            static_cast<std::int32_t>(std::lround(std::min(part, 1.0) * 256))};
    }
    return out;
}

// Lays a small picture with transparency over the scene, enlarged with sharp edges.
void lay_sharp(render::Rgba32Image& picture, const render::Rgba32Image& layer, double left, double top, double scale) {
    static constexpr std::array<std::uint8_t, 4> kClear{};
    const std::vector<Under> columns = under(picture.size.w, left, scale);
    const std::vector<Under> rows = under(picture.size.h, top, scale);
    // Rows of the layer with nothing in them cost nothing.
    std::vector<std::uint8_t> used(static_cast<std::size_t>(layer.size.h), 0);
    for (std::size_t y = 0; y < used.size(); ++y) {
        const std::uint8_t* row = layer.bytes.data() + (y * layer.pitch());
        for (std::size_t i = 3; i < layer.pitch(); i += 4) {
            used[y] |= static_cast<std::uint8_t>(row[i] != 0 ? 1 : 0);
        }
    }
    const auto row_used = [&](std::int32_t y) {
        return y >= 0 && y < layer.size.h && used[static_cast<std::size_t>(y)] != 0;
    };
    const auto at = [&](std::int32_t x, std::int32_t y) {
        return x < 0 || y < 0 || x >= layer.size.w || y >= layer.size.h
                   ? kClear.data()
                   : layer.bytes.data() + (static_cast<std::size_t>(y) * layer.pitch()) +
                         (static_cast<std::size_t>(x) * 4);
    };
    for (std::int32_t y = 0; y < picture.size.h; ++y) {
        const Under row = rows[static_cast<std::size_t>(y)];
        if (!row_used(row.first) && (row.second_part == 0 || !row_used(row.first + 1))) {
            continue;
        }
        std::uint8_t* to = picture.bytes.data() + (static_cast<std::size_t>(y) * picture.pitch());
        for (std::int32_t x = 0; x < picture.size.w; ++x, to += 4) {
            const Under column = columns[static_cast<std::size_t>(x)];
            if (column.first < -1 || column.first >= layer.size.w) {
                continue;
            }
            const std::uint8_t* a = at(column.first, row.first);
            const std::uint8_t* b = at(column.first + 1, row.first);
            const std::uint8_t* c = at(column.first, row.first + 1);
            const std::uint8_t* d = at(column.first + 1, row.first + 1);
            const std::int32_t u = column.second_part;
            const std::int32_t v = row.second_part;
            std::array<std::int32_t, 4> sum{};
            for (std::size_t k = 0; k < 4; ++k) {
                sum[k] = ((((a[k] * (256 - u)) + (b[k] * u)) * (256 - v)) + (((c[k] * (256 - u)) + (d[k] * u)) * v) +
                          (1 << 15)) >>
                         16;
            }
            if (sum[3] == 0) {
                continue;
            }
            for (std::size_t k = 0; k < 3; ++k) {
                to[k] = static_cast<std::uint8_t>(std::min(255, sum[k] + (((to[k] * (255 - sum[3])) + 127) / 255)));
            }
        }
    }
}

// The pointer's picture with transparency.
render::Rgba32Image pointer_layer(const WideStage::Pointer& pointer, const formats::Palette& palette) {
    constexpr auto kSide = static_cast<std::int32_t>(formats::kCursorSize);
    render::Framebuffer8 patch({kSide, kSide}, 0);
    ui::draw_pointer(patch, *pointer.images, pointer.number, {0, 0});
    render::Rgba32Image out;
    render::to_rgba32(patch, palette, out);
    for (std::size_t i = 0; i < patch.pixels().size(); ++i) {
        if (patch.pixels()[i] == 0) {
            std::fill_n(out.bytes.begin() + static_cast<std::ptrdiff_t>(i * 4), 4, std::uint8_t{0});
        }
    }
    return out;
}

}  // namespace

SceneArea scene_area(const render::Presentation& p, render::Size window, render::Size picture) {
    SceneArea out;
    out.place = render::intersect(p.dest, {0, 0, window.w, window.h});
    if (out.place.empty() || p.logical.w <= 0 || p.logical.h <= 0) {
        return {};
    }
    // Whole numbers: the painted picture has the window's own pixels, unless there are too many of them.
    const double pixels = static_cast<double>(out.place.w) * out.place.h;
    const double part = pixels > kMostScenePixels ? std::sqrt(kMostScenePixels / pixels) : 1;
    out.frame.area = {std::max(static_cast<std::int32_t>(std::lround(out.place.w * part)), 1),
                      std::max(static_cast<std::int32_t>(std::lround(out.place.h * part)), 1)};
    const render::Point origin = picture_origin(p.logical, picture);
    out.frame.scale = part * p.dest.h / p.logical.h;
    // The place is a whole number of pixels, so across it a dot can be a little wider than it is high: over a small
    // picture that adds up to some pixels. The middle of the screen stands where the pointer has it (#1551).
    const double middle = origin.x + (picture.w / 2.0);
    out.frame.left =
        ((p.dest.x - out.place.x + (middle * p.dest.w / p.logical.w)) * part) - (picture.w / 2.0 * out.frame.scale);
    out.frame.top = ((p.dest.y - out.place.y) * part) + (origin.y * out.frame.scale);
    return out;
}

SceneStage::Shown SceneStage::compose(const ui::TrueScene& scene, const ui::SceneFrame& frame,
                                      const ui::Surface& second, std::int32_t fade_level,
                                      const std::optional<WideStage::Pointer>& pointer, render::Point origin) {
    const formats::Palette palette = second.rgb_palette();
    const Made now{.scene = scene.number,
                   .frame = frame,
                   .fade = fade_level,
                   .palette = palette,
                   .pointer = pointer && pointer->images != nullptr ? pointer->number : -1,
                   .at = pointer ? pointer->at : render::Point{}};
    const auto same = [](const render::Framebuffer8& a, const render::Framebuffer8& b) {
        return a.size() == b.size() && std::ranges::equal(a.pixels(), b.pixels());
    };
    if (made_ && now.scene == last_.scene && now.frame == last_.frame && now.fade == last_.fade &&
        now.pointer == last_.pointer && now.at == last_.at && now.palette == last_.palette &&
        same(first_, old_first_) && same(second.pixels(), old_second_)) {
        return {.picture = &picture_, .fresh = false};
    }
    // The scene, and over it what the screens drew.
    picture_ = *scene.picture;
    if (first_.size() == second.pixels().size()) {
        const auto a = first_.pixels();
        const auto b = second.pixels().pixels();
        const formats::Rgb hole_a = palette.colors[scene.holes[0]];
        const formats::Rgb hole_b = palette.colors[scene.holes[1]];
        render::Rgba32Image screen;
        screen.size = first_.size();
        screen.bytes.resize(a.size() * 4);
        for (std::size_t i = 0; i < a.size(); ++i) {
            const Glass glass = a[i] == scene.holes[0] && b[i] == scene.holes[1]
                                    ? Glass{}
                                    : glass_of(palette.colors[a[i]], palette.colors[b[i]], hole_a, hole_b);
            std::ranges::copy(glass.pixel, screen.bytes.begin() + static_cast<std::ptrdiff_t>(i * 4));
        }
        lay_sharp(picture_, screen, frame.left, frame.top, frame.scale);
    }
    if (now.pointer >= 0) {
        lay_sharp(picture_, pointer_layer(*pointer, palette), frame.left + ((pointer->at.x - origin.x) * frame.scale),
                  frame.top + ((pointer->at.y - origin.y) * frame.scale), frame.scale);
    }
    render::dim(picture_, fade_level);
    old_first_ = first_;
    old_second_ = second.pixels();
    last_ = now;
    made_ = true;
    return {.picture = &picture_, .fresh = true};
}

}  // namespace openmoo2::app
