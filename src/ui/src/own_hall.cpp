// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The council hall from a picture of the player's own: which picture, where it lies, and how heads and candidates are
// put into it.
#include "openmoo2/ui/own_hall.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "openmoo2/core/log.hpp"
#include "openmoo2/render/true_colour.hpp"

namespace openmoo2::ui {
namespace {

// The layers kept for the next pictures: the ten pictures of a speaking head at 4K need about 25 MB.
constexpr std::size_t kMostLayerBytes = std::size_t{128} * 1024 * 1024;
// So much of a window is seen at least, or nobody sits there.
constexpr double kLeastSeen = 0.8;
// How much larger than its window a head is made.
constexpr double kHeadLarger = 1.03;
// The mirror image at the sides of a picture that is too narrow is black from here on (pixels of the 640x480 screen).
constexpr double kMirrorReach = 240;
// Without the mirror image the outermost columns of the picture fade: as many as lie beside the original's painting,
// but within these bounds. The lower one may reach into the painting, there it gives way to the picture anyway
// (own_scene.cpp).
constexpr double kLeastFade = 24;
constexpr double kMostFade = 120;
// The original's figures are mixed with its hall: a part of the hall shines through, the same in the upper rows and
// more and more down to the feet, where nothing of the figure is left (measured with the edges of the hall that are
// found again in the figures of all 13 races, 2026-12-24; rows of the 640x480 screen).
constexpr double kShineAbove = 0.36;
constexpr double kShineGrows = 347;
constexpr double kShineAll = 445;
// So much of the player's hall shines through instead: less, because its lit steps lie right behind the figures.
constexpr double kNewShineAbove = 0.1;
// Where the old hall has grown to this part of its way, the figure is gone: what is left of it there is too little.
constexpr double kGoneAt = 0.85;

// 0 up to `from`, 1 from `to` on, soft between.
double soft_step(double from, double to, double v) {
    v = std::clamp((v - from) / (to - from), 0.0, 1.0);
    return v * v * (3 - (2 * v));
}

// A sprite with its own pixels: which of them it sets, and their colour numbers.
struct Pixels {
    std::int32_t w = 0;
    std::int32_t h = 0;
    render::Framebuffer8 colours;
    std::vector<std::uint8_t> set;
};

Pixels pixels_of(const render::Sprite& sprite) {
    Pixels out{sprite.size.w, sprite.size.h, render::Framebuffer8(sprite.size, 0), {}};
    render::Framebuffer8 other(sprite.size, 255);
    render::draw_sprite(out.colours, sprite, {0, 0}, nullptr);
    render::draw_sprite(other, sprite, {0, 0}, nullptr);
    const auto a = out.colours.pixels();
    const auto b = other.pixels();
    out.set.resize(a.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        out.set[i] = a[i] == b[i] ? 1 : 0;
    }
    return out;
}

// Middle and spread of an ellipse; a matrix of 2 x 2, row by row.
struct Spread {
    double x = 0;
    double y = 0;
    double xx = 1;
    double xy = 0;
    double yy = 1;
};
using Matrix = std::array<double, 4>;

Spread spread_of(const Pixels& p) {
    double n = 0;
    double x = 0;
    double y = 0;
    double xx = 0;
    double xy = 0;
    double yy = 0;
    for (std::int32_t v = 0; v < p.h; ++v) {
        for (std::int32_t u = 0; u < p.w; ++u) {
            if (p.set[(static_cast<std::size_t>(v) * static_cast<std::size_t>(p.w)) + static_cast<std::size_t>(u)] !=
                0) {
                n += 1;
                x += u;
                y += v;
                xx += static_cast<double>(u) * u;
                xy += static_cast<double>(u) * v;
                yy += static_cast<double>(v) * v;
            }
        }
    }
    if (n < 16) {
        return {.x = p.w / 2.0, .y = p.h / 2.0};
    }
    x /= n;
    y /= n;
    return {x, y, std::max((xx / n) - (x * x), 1.0), (xy / n) - (x * y), std::max((yy / n) - (y * y), 1.0)};
}

Spread spread_of(const render::PictureWindow& w) {
    const double xx = w.w * w.w / 16.0;
    const double yy = w.h * w.h / 16.0;
    return {static_cast<double>(w.x), static_cast<double>(w.y), xx, w.lean / 1000.0 * std::sqrt(xx * yy), yy};
}

// The matrix that makes the ellipse out of a circle, its inverse, and a product.
Matrix root_of(const Spread& s) {
    const double d = std::sqrt(std::max((s.xx * s.yy) - (s.xy * s.xy), 1e-6));
    const double t = std::sqrt(s.xx + s.yy + (2 * d));
    return {(s.xx + d) / t, s.xy / t, s.xy / t, (s.yy + d) / t};
}

Matrix inverse(const Matrix& m) {
    const double d = (m[0] * m[3]) - (m[1] * m[2]);
    return {m[3] / d, -m[1] / d, -m[2] / d, m[0] / d};
}

Matrix product(const Matrix& a, const Matrix& b) {
    return {(a[0] * b[0]) + (a[1] * b[2]), (a[0] * b[1]) + (a[1] * b[3]), (a[2] * b[0]) + (a[3] * b[2]),
            (a[2] * b[1]) + (a[3] * b[3])};
}

using Colour = std::array<double, 3>;

// A head as a picture without holes: beside it lies the dark ground of its window.
struct HeadPicture {
    std::int32_t w = 0;
    std::int32_t h = 0;
    std::vector<Colour> colours;
    Colour ground{};

    [[nodiscard]] const Colour& at(std::int32_t x, std::int32_t y) const {
        return x < 0 || y < 0 || x >= w || y >= h
                   ? ground
                   : colours[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w)) + static_cast<std::size_t>(x)];
    }
    // Between the pixels: the soft curve through the four nearest ones each way (Catmull and Rom).
    [[nodiscard]] Colour between(double x, double y) const {
        const double fx = std::floor(x);
        const double fy = std::floor(y);
        const auto weights = [](double t) -> std::array<double, 4> {
            return {t * ((t * (2 - t)) - 1) / 2, ((t * t * ((3 * t) - 5)) + 2) / 2, t * ((t * (4 - (3 * t))) + 1) / 2,
                    t * t * (t - 1) / 2};
        };
        const std::array<double, 4> wx = weights(x - fx);
        const std::array<double, 4> wy = weights(y - fy);
        Colour out{};
        for (std::int32_t v = 0; v < 4; ++v) {
            for (std::int32_t u = 0; u < 4; ++u) {
                const Colour& c = at(static_cast<std::int32_t>(fx) + u - 1, static_cast<std::int32_t>(fy) + v - 1);
                const double weight = wx[static_cast<std::size_t>(u)] * wy[static_cast<std::size_t>(v)];
                for (std::size_t k = 0; k < 3; ++k) {
                    out[k] += weight * c[k];
                }
            }
        }
        return out;
    }
};

Colour colour_of(const formats::Palette& palette, std::uint8_t index) {
    const formats::Rgb c = palette.colors[index];
    return {static_cast<double>(c.r), static_cast<double>(c.g), static_cast<double>(c.b)};
}

HeadPicture head_picture(const Pixels& p, const formats::Palette& palette) {
    HeadPicture out{p.w, p.h, std::vector<Colour>(p.set.size()), {}};
    // The ground: the mean of the darkest tenth of the head's pixels.
    std::vector<std::pair<double, std::size_t>> light;
    for (std::size_t i = 0; i < p.set.size(); ++i) {
        out.colours[i] = colour_of(palette, p.colours.pixels()[i]);
        if (p.set[i] != 0) {
            light.emplace_back(out.colours[i][0] + out.colours[i][1] + out.colours[i][2], i);
        }
    }
    const std::size_t tenth = std::max<std::size_t>(light.size() / 10, 1);
    if (light.size() > tenth) {
        std::ranges::nth_element(light, light.begin() + static_cast<std::ptrdiff_t>(tenth));
        light.resize(tenth);
    }
    for (const auto& [sum, i] : light) {
        for (std::size_t k = 0; k < 3; ++k) {
            out.ground[k] += out.colours[i][k] / static_cast<double>(light.size());
        }
    }
    for (std::size_t i = 0; i < p.set.size(); ++i) {
        if (p.set[i] == 0) {
            out.colours[i] = out.ground;
        }
    }
    return out;
}

// Which part of a pixel's neighbourhood of 3 x 3 the figure sets: less than 1 at its outline.
double set_around(const Pixels& p, std::int32_t x, std::int32_t y) {
    int n = 0;
    for (std::int32_t v = std::max(y - 1, 0); v <= std::min(y + 1, p.h - 1); ++v) {
        for (std::int32_t u = std::max(x - 1, 0); u <= std::min(x + 1, p.w - 1); ++u) {
            n += p.set[(static_cast<std::size_t>(v) * static_cast<std::size_t>(p.w)) + static_cast<std::size_t>(u)];
        }
    }
    return n / 9.0;
}

std::uint8_t to_byte(double v) {
    return static_cast<std::uint8_t>(std::clamp(v + 0.5, 0.0, 255.0));
}

}  // namespace

std::optional<std::size_t> choose_hall(const OwnHalls& halls, render::Size window,
                                       std::span<const std::size_t> not_these) {
    std::optional<std::size_t> covering;
    std::optional<std::size_t> widest;
    const auto narrower = [&](std::size_t a, std::size_t b) {
        const render::Size x = halls.halls[a].size;
        const render::Size y = halls.halls[b].size;
        return std::int64_t{x.w} * y.h < std::int64_t{y.w} * x.h;
    };
    for (std::size_t i = 0; i < halls.halls.size(); ++i) {
        const render::Size size = halls.halls[i].size;
        if (size.w <= 0 || size.h <= 0 || std::ranges::find(not_these, i) != not_these.end()) {
            continue;
        }
        const bool covers =
            std::int64_t{window.w} * size.h * 100 <= std::int64_t{window.h} * size.w * (100 + kHallWider);
        if (covers && (!covering || narrower(i, *covering))) {
            covering = i;
        }
        if (!widest || narrower(*widest, i)) {
            widest = i;
        }
    }
    return covering ? covering : widest;
}

HallPlace place_hall(render::Size picture, render::Size area) {
    if (picture.w <= 0 || picture.h <= 0) {
        return {};
    }
    const double by_height = static_cast<double>(area.h) / picture.h;
    const double by_width = static_cast<double>(area.w) / picture.w;
    const bool too_narrow = by_width * 100 > by_height * (100 + kHallWider);
    const double scale = too_narrow ? by_height : std::max(by_height, by_width);
    return {(area.w - (picture.w * scale)) / 2, (area.h - (picture.h * scale)) / 2, scale};
}

void paint_own_picture(const formats::RgbImage& picture, const HallPlace& place, const SceneFrame& frame,
                       render::Rgba32Image& out, OwnSides sides) {
    const render::PixelView from{
        .bytes = picture.rgb,
        .size = {static_cast<std::int32_t>(picture.width), static_cast<std::int32_t>(picture.height)},
        .channels = 3};
    const double step = 1 / place.scale;
    if (place.left < 1) {
        render::resample(from, {-place.left * step, -place.top * step, step}, frame.area, out);
        return;
    }
    const auto left = static_cast<std::int32_t>(std::lround(place.left));
    const std::int32_t width = frame.area.w - (2 * left);
    render::Rgba32Image inner;
    render::resample(from, {(left - place.left) * step, -place.top * step, step}, {width, frame.area.h}, inner);
    out.size = frame.area;
    out.bytes.assign(out.pitch() * static_cast<std::size_t>(frame.area.h), 255);
    const double reach = kMirrorReach * frame.scale;
    const double fade = std::clamp(frame.left - place.left, kLeastFade * frame.scale, kMostFade * frame.scale);
    // How much of a column's light is left; `outside` 1 = the first one beside the picture, `inside` 0 = its outermost.
    const auto light_of = [&](std::int32_t outside, std::int32_t inside) {
        if (sides == OwnSides::fading) {
            return outside > 0 ? 0 : soft_step(0, fade, inside);
        }
        return outside == 0 ? 1 : std::clamp(1 - ((outside - 1) / reach), 0.0, 1.0);
    };
    for (std::int32_t x = 0; x < frame.area.w; ++x) {
        const std::int32_t outside = std::max({left - x, x - left - width + 1, 0});  // 1 = beside the picture
        const std::int32_t column = outside == 0 ? x - left : x < left ? outside - 1 : width - outside;
        const double light = light_of(outside, std::min(x - left, left + width - 1 - x));
        for (std::int32_t y = 0; y < frame.area.h; ++y) {
            const auto line = static_cast<std::size_t>(y);
            std::uint8_t* to = &out.bytes[(line * out.pitch()) + (static_cast<std::size_t>(x) * 4)];
            for (std::size_t k = 0; k < 3; ++k) {
                to[k] = column < 0 || column >= width || light <= 0
                            ? std::uint8_t{0}
                            : to_byte(light *
                                      inner.bytes[(line * inner.pitch()) + (static_cast<std::size_t>(column) * 4) + k]);
            }
        }
    }
}

std::vector<render::PictureWindow> seen_windows(const std::vector<render::PictureWindow>& windows,
                                                const HallPlace& place, render::Size area) {
    // The part of a length from `middle - half` to `middle + half` that lies between 0 and `end`.
    const auto part = [](double middle, double half, double end) {
        return (std::min(middle + half, end) - std::max(middle - half, 0.0)) / (2 * half);
    };
    std::vector<render::PictureWindow> out;
    for (const render::PictureWindow& w : windows) {
        const double x = place.left + (w.x * place.scale);
        const double y = place.top + (w.y * place.scale);
        const double seen = std::min(part(x, w.w * place.scale / 2, area.w), part(y, w.h * place.scale / 2, area.h));
        if (seen >= kLeastSeen) {
            out.push_back({.x = static_cast<std::int32_t>(std::lround(x)),
                           .y = static_cast<std::int32_t>(std::lround(y)),
                           .w = static_cast<std::int32_t>(std::lround(w.w * place.scale)),
                           .h = static_cast<std::int32_t>(std::lround(w.h * place.scale)),
                           .lean = w.lean});
        }
    }
    return out;
}

HallPainter::HallPainter(std::shared_ptr<const formats::RgbImage> picture, std::vector<render::PictureWindow> seats,
                         const HallPlace& place, const SceneFrame& frame, const render::Framebuffer8& old_hall,
                         const formats::Palette& colours)
    : seats_(std::move(seats)), frame_(frame), old_hall_(old_hall), colours_(colours) {
    paint_own_picture(*picture, place, frame, backdrop_);
}

bool HallPainter::left_side(std::size_t seat) const noexcept {
    return seat < seats_.size() && seats_[seat].x * 2 < frame_.area.w;
}

// The head in its window: half way between stretching its disc onto the window and keeping the face's proportions.
HallPainter::Layer HallPainter::make_head(const render::Sprite& head, const render::PictureWindow& window) const {
    const Pixels p = pixels_of(head);
    const HeadPicture picture = head_picture(p, colours_);
    const Spread from = spread_of(p);
    const Spread to = spread_of(window);
    Matrix onto = product(root_of(to), inverse(root_of(from)));
    // Large enough for both directions, so the head reaches the window's edge all round; a little more hides its own
    // rim.
    const double even = std::sqrt(std::max(to.xx / from.xx, to.yy / from.yy));
    for (std::size_t k = 0; k < 4; ++k) {
        onto[k] = kHeadLarger * (onto[k] + (k == 0 || k == 3 ? even : 0)) / 2;
    }
    const Matrix back = inverse(onto);
    const Matrix circle = inverse(root_of(to));
    Layer out;
    out.at = {window.x - (window.w / 2) - 2, window.y - (window.h / 2) - 2};
    out.picture.size = {window.w + 4, window.h + 4};
    out.picture.bytes.assign(out.picture.pitch() * static_cast<std::size_t>(out.picture.size.h), 0);
    // One pixel in units of the ellipse, for its soft edge.
    const double pixel = 2.0 / std::max(std::min(window.w, window.h), 1);
    std::uint8_t* pen = out.picture.bytes.data();
    for (std::int32_t y = 0; y < out.picture.size.h; ++y) {
        for (std::int32_t x = 0; x < out.picture.size.w; ++x, pen += 4) {
            const double dx = out.at.x + x - to.x;
            const double dy = out.at.y + y - to.y;
            const double r =
                std::hypot((circle[0] * dx) + (circle[1] * dy), (circle[2] * dx) + (circle[3] * dy)) / 2;  // 1 = edge
            const double cover = std::clamp((1 - r) / (2 * pixel), 0.0, 1.0);
            if (cover <= 0) {
                continue;
            }
            const Colour c =
                picture.between(from.x + (back[0] * dx) + (back[1] * dy), from.y + (back[2] * dx) + (back[3] * dy));
            for (std::size_t k = 0; k < 3; ++k) {
                pen[k] = to_byte(std::clamp(c[k], 0.0, 255.0) * cover);
            }
            pen[3] = to_byte(255 * cover);
        }
    }
    return out;
}

// A figure in front of the hall: what shines through of the old hall is taken out of its colours, and the new hall
// shines through instead. So no edge of the old floor or wall is left. Its outline becomes soft.
HallPainter::Layer HallPainter::make_figure(const HallShow::Figure& figure) const {
    const Pixels p = pixels_of(*figure.picture);
    // The figure with a clear border of two pixels.
    render::Rgba32Image own;
    own.size = {p.w + 4, p.h + 4};
    own.bytes.assign(own.pitch() * static_cast<std::size_t>(own.size.h), 0);
    for (std::int32_t y = 0; y < p.h; ++y) {
        const std::int32_t row = y + figure.at.y;
        const double grown = std::clamp((row - kShineGrows) / (kShineAll - kShineGrows), 0.0, 1.0);
        const double old_shine = kShineAbove + ((1 - kShineAbove) * grown);
        const double gone = std::min(grown / kGoneAt, 1.0);
        const double cover = (1 - kNewShineAbove) * (1 - (gone * std::sqrt(gone)));
        const double stronger = cover / std::max(1 - old_shine, 0.02);  // the figure's own colours again
        for (std::int32_t x = 0; x < p.w; ++x) {
            const std::size_t i =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(p.w)) + static_cast<std::size_t>(x);
            if (p.set[i] == 0) {
                continue;
            }
            const render::Point on{x + figure.at.x, row};
            const bool over_hall = on.x >= 0 && on.y >= 0 && on.x < old_hall_.width() && on.y < old_hall_.height();
            const Colour behind = over_hall ? colour_of(colours_, old_hall_.at(on)) : Colour{};
            const Colour here = colour_of(colours_, p.colours.pixels()[i]);
            const double soft = soft_step(0.3, 0.95, set_around(p, x, y));
            std::uint8_t* to =
                &own.bytes[(static_cast<std::size_t>(y + 2) * own.pitch()) + (static_cast<std::size_t>(x + 2) * 4)];
            for (std::size_t k = 0; k < 3; ++k) {
                to[k] = to_byte(std::clamp((here[k] - (old_shine * behind[k])) * stronger, 0.0, 255 * cover) * soft);
            }
            to[3] = to_byte(255 * cover * soft);
        }
    }
    const double left = frame_.left + ((figure.at.x + figure.moved - 2) * frame_.scale);
    const double top = frame_.top + ((figure.at.y - 2) * frame_.scale);
    Layer out;
    out.at = {static_cast<std::int32_t>(std::floor(left)), static_cast<std::int32_t>(std::floor(top))};
    const render::Size size{static_cast<std::int32_t>(std::ceil(own.size.w * frame_.scale)) + 1,
                            static_cast<std::int32_t>(std::ceil(own.size.h * frame_.scale)) + 1};
    const double step = 1 / frame_.scale;
    render::resample({.bytes = own.bytes, .size = own.size, .channels = 4},
                     {(out.at.x - left) * step, (out.at.y - top) * step, step}, size, out.picture);
    return out;
}

// Lays the sprite's layer over the picture; it is made once.
void HallPainter::put(const render::Sprite* sprite, std::int32_t place, const std::function<Layer()>& make) {
    if (sprite == nullptr) {
        return;
    }
    const std::pair key{sprite, place};
    auto it = layers_.find(key);
    if (it == layers_.end()) {
        if (layer_bytes_ > kMostLayerBytes) {
            layers_.clear();
            layer_bytes_ = 0;
        }
        it = layers_.emplace(key, make()).first;
        layer_bytes_ += it->second.picture.bytes.size();
    }
    render::lay_over(picture_, it->second.picture, it->second.at);
}

const render::Rgba32Image& HallPainter::paint(const HallShow& show) {
    if (shown_ && *shown_ == show) {
        return picture_;
    }
    picture_ = backdrop_;
    for (const HallShow::Head& head : show.heads) {
        if (head.seat < seats_.size()) {
            put(head.picture, static_cast<std::int32_t>(head.seat),
                [&] { return make_head(*head.picture, seats_[head.seat]); });
        }
    }
    for (const HallShow::Figure& figure : show.figures) {
        put(figure.picture, -1, [&] { return make_figure(figure); });
    }
    shown_ = show;
    ++number_;
    return picture_;
}

}  // namespace openmoo2::ui
