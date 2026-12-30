// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/stop_picture.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "openmoo2/formats/palette.hpp"

namespace openmoo2::ui {
namespace {

struct Colour {
    double r = 0, g = 0, b = 0;
};
constexpr formats::Vga6 kGround{};  // black, as the room behind the pictures

double distance(const Colour& a, const Colour& b) noexcept {
    return (a.r - b.r) * (a.r - b.r) + (a.g - b.g) * (a.g - b.g) + (a.b - b.b) * (a.b - b.b);
}
Colour of(const formats::Vga6& c) noexcept {
    return {static_cast<double>(c.r), static_cast<double>(c.g), static_cast<double>(c.b)};
}
std::size_t nearest_of(const std::vector<formats::Vga6>& colours, const Colour& wanted) {
    std::size_t out = 0;
    double least = std::numeric_limits<double>::max();
    for (std::size_t i = 0; i < colours.size(); ++i) {
        if (const double far = distance(of(colours[i]), wanted); far < least) {
            least = far;
            out = i;
        }
    }
    return out;
}

// How large the thing on a picture is and where: the number of its dots, their middle, their edges.
struct Shape {
    double dots = 0, x = 0, y = 0;
    std::int32_t left = std::numeric_limits<std::int32_t>::max(), top = left, right = 0, bottom = 0;
};
Shape shape_of(const PixelImage& image) {
    Shape s;
    for (std::int32_t y = 0; y < image.size.h; ++y) {
        for (std::int32_t x = 0; x < image.size.w; ++x) {
            if (image.at(x, y) == PixelImage::kClear) {
                continue;
            }
            s.dots += 1;
            s.x += x + 0.5;
            s.y += y + 0.5;
            s.left = std::min(s.left, x);
            s.right = std::max(s.right, x + 1);
            s.top = std::min(s.top, y);
            s.bottom = y + 1;
        }
    }
    if (s.dots > 0) {
        s.x /= s.dots;
        s.y /= s.dots;
    }
    return s;
}

// Where the still picture lies on the turning one: its point (u, v) is at (x + u * scale, y + v * scale).
struct Place {
    double scale = 1, x = 0, y = 0;
};
std::int32_t whole(double v) noexcept {
    return static_cast<std::int32_t>(std::floor(v));
}
// The part of both shapes that both cover, asked at every other dot.
double overlap(const PixelImage& frame, const PixelImage& still, const Place& p) {
    std::int32_t both = 0;
    std::int32_t one = 0;
    for (std::int32_t y = 0; y < frame.size.h; y += 2) {
        for (std::int32_t x = 0; x < frame.size.w; x += 2) {
            const bool a = frame.at(x, y) != PixelImage::kClear;
            const bool b =
                still.at(whole((x + 0.5 - p.x) / p.scale), whole((y + 0.5 - p.y) / p.scale)) != PixelImage::kClear;
            both += a && b ? 1 : 0;
            one += a || b ? 1 : 0;
        }
    }
    return one > 0 ? static_cast<double>(both) / one : 0;
}

}  // namespace

StopPicture::StopPicture(std::shared_ptr<const TurningPicture> turning, const PixelImage& still,
                         const formats::PalettePart& colours, std::int32_t factor)
    : turning_(std::move(turning)), factor_(factor), nearest_(nearest_frame(*turning_, still, colours)) {
    lay(still, colours);
    join_colours();
}

void StopPicture::lay(const PixelImage& still, const formats::PalettePart& colours) {
    const PixelImage& frame = turning_->frames.at(nearest_);
    const Shape a = shape_of(frame);
    const Shape b = shape_of(still);
    still_.palette = colours;
    still_.image = PixelImage({frame.size.w * factor_, frame.size.h * factor_});
    if (a.dots == 0 || b.dots == 0 || colours.colours.empty()) {
        return;
    }
    // As many dots and the same middle; then a little larger, smaller and to all sides, where they cover each other
    // best.
    constexpr double kSimilar = 0.8;
    const double same = std::sqrt(a.dots / b.dots);
    Place best;
    double most = -1;
    for (const double by : {1.0, 0.96, 0.98, 1.02, 1.04}) {
        for (const int right : {0, -2, 2}) {
            for (const int down : {0, -2, 2}) {
                const double scale = same * by;
                const Place p{scale, a.x - b.x * scale + right, a.y - b.y * scale + down};
                if (const double now = overlap(frame, still, p); now > most) {
                    most = now;
                    best = p;
                }
            }
        }
    }
    similar_ = most >= kSimilar;
    // Another view may be longer: then it is made to fit the place of the turning one.
    const double wide = b.right - b.left;
    const double high = b.bottom - b.top;
    const double fits = std::min({best.scale, frame.size.w / wide, frame.size.h / high});
    if (fits < best.scale) {
        best = {fits, a.x - b.x * fits, a.y - b.y * fits};
    }
    best.x = std::clamp(best.x, -b.left * best.scale, frame.size.w - b.right * best.scale + 1e-9);
    best.y = std::clamp(best.y, -b.top * best.scale, frame.size.h - b.bottom * best.scale + 1e-9);
    // Each dot is mixed out of the four it lies between, so that the enlarged picture has no steps.
    std::vector<std::int16_t> known(std::size_t{1} << 15U, -1);  // the nearest colour, by 5 bits of each part
    for (std::int32_t y = 0; y < still_.image.size.h; ++y) {
        for (std::int32_t x = 0; x < still_.image.size.w; ++x) {
            const double u = ((x + 0.5) / factor_ - best.x) / best.scale - 0.5;
            const double v = ((y + 0.5) / factor_ - best.y) / best.scale - 0.5;
            Colour sum;
            double solid = 0;
            for (const int i : {0, 1}) {
                for (const int k : {0, 1}) {
                    const std::int32_t at_x = whole(u) + i;
                    const std::int32_t at_y = whole(v) + k;
                    const std::int32_t index = still.at(at_x, at_y) - colours.start;
                    if (index < 0 || index >= static_cast<std::int32_t>(colours.colours.size())) {
                        continue;
                    }
                    const double part = (1 - std::abs(u - at_x)) * (1 - std::abs(v - at_y));
                    const Colour c = of(colours.colours[static_cast<std::size_t>(index)]);
                    solid += part;
                    sum = {sum.r + c.r * part, sum.g + c.g * part, sum.b + c.b * part};
                }
            }
            if (solid < 0.5) {
                continue;
            }
            const Colour c{sum.r / solid, sum.g / solid, sum.b / solid};
            const auto five = [](double part) { return static_cast<std::size_t>(std::clamp(part, 0.0, 63.0) / 2); };
            std::int16_t& own = known[(five(c.r) << 10U) | (five(c.g) << 5U) | five(c.b)];
            if (own < 0) {
                own = static_cast<std::int16_t>(nearest_of(colours.colours, c));
            }
            still_.image.set(x, y, static_cast<std::int16_t>(colours.start + own));
        }
    }
}

// The screen has room for 64 colours of a picture, one of them the ground, into which a picture vanishes. Where both
// have more, the two most alike become one until they fit.
void StopPicture::join_colours() {
    constexpr std::size_t kRoom = formats::Palette::kColors - kTurningColours - 1;
    struct Group {
        Colour colour;
        std::vector<std::size_t> members;
    };
    std::vector<Group> groups;
    const std::vector<formats::Vga6>& a = turning_->palette.colours;
    const std::vector<formats::Vga6>& b = still_.palette.colours;
    for (std::size_t i = 0; i < a.size() + b.size(); ++i) {
        groups.push_back({of(i < a.size() ? a[i] : b[i - a.size()]), {i}});
    }
    while (groups.size() > kRoom) {
        std::pair<std::size_t, std::size_t> closest{0, 1};
        double least = std::numeric_limits<double>::max();
        for (std::size_t i = 0; i < groups.size(); ++i) {
            for (std::size_t k = i + 1; k < groups.size(); ++k) {
                if (const double far = distance(groups[i].colour, groups[k].colour); far < least) {
                    least = far;
                    closest = {i, k};
                }
            }
        }
        Group& into = groups[closest.first];
        const Group& from = groups[closest.second];
        const auto n = static_cast<double>(into.members.size());
        const auto m = static_cast<double>(from.members.size());
        const auto mean = [&](double x, double y) { return (x * n + y * m) / (n + m); };
        into.colour = {mean(into.colour.r, from.colour.r), mean(into.colour.g, from.colour.g),
                       mean(into.colour.b, from.colour.b)};
        into.members.insert(into.members.end(), from.members.begin(), from.members.end());
        groups.erase(groups.begin() + static_cast<std::ptrdiff_t>(closest.second));
    }
    of_turning_.assign(a.size(), 0);
    of_still_.assign(b.size(), 0);
    fade_.palette = {.start = kTurningColours, .colours = {}};
    for (std::size_t g = 0; g < groups.size(); ++g) {
        const auto part = [](double v) { return static_cast<std::uint8_t>(std::lround(v)); };
        fade_.palette.colours.push_back({part(groups[g].colour.r), part(groups[g].colour.g), part(groups[g].colour.b)});
        for (const std::size_t i : groups[g].members) {
            (i < a.size() ? of_turning_[i] : of_still_[i - a.size()]) = g;
        }
    }
    fade_.palette.colours.push_back(kGround);
}

const StopPicture::Shown& StopPicture::fade(std::size_t frame, int part, const Behind& behind) {
    if (frame == faded_frame_ && part == faded_part_ && behind.at == faded_at_ && behind.light.size() == faded_room_) {
        return fade_;
    }
    faded_frame_ = frame;
    faded_part_ = part;
    faded_at_ = behind.at;
    faded_room_ = behind.light.size();
    const PixelImage& from = turning_->frames.at(frame);
    fade_.image = PixelImage(still_.image.size);
    // What two colours give, by their places in the joined palette. Behind these stand the colours of the room, for
    // what is clear.
    const std::vector<formats::Vga6>& joined = fade_.palette.colours;
    std::vector<formats::Vga6> colours = joined;
    colours.insert(colours.end(), behind.colours.begin(), behind.colours.end());
    constexpr std::int16_t kUnknown = PixelImage::kClear - 1;
    std::vector<std::int16_t> mixed(colours.size() * colours.size(), kUnknown);
    const auto room = [&](std::int32_t x, std::int32_t y) {
        const render::Point p{behind.at.x + x, behind.at.y + y};
        const bool inside = p.x >= 0 && p.x < behind.width && p.y >= 0;
        const std::size_t at = inside ? static_cast<std::size_t>(p.y) * static_cast<std::size_t>(behind.width) +
                                            static_cast<std::size_t>(p.x)
                                      : behind.light.size();
        return joined.size() + (at < behind.light.size() ? std::size_t{behind.light[at]} : 0);
    };
    const auto place = [](std::int16_t value, int start, const std::vector<std::size_t>& of_part, std::size_t ground) {
        const std::int32_t index = value - start;
        return value == PixelImage::kClear || index < 0 || index >= static_cast<std::int32_t>(of_part.size())
                   ? ground
                   : of_part[static_cast<std::size_t>(index)];
    };
    const double way = static_cast<double>(part) / kFadeTicks;
    for (std::int32_t y = 0; y < fade_.image.size.h; ++y) {
        for (std::int32_t x = 0; x < fade_.image.size.w; ++x) {
            const std::size_t ground = room(x, y);
            const std::size_t a =
                place(from.at(x / factor_, y / factor_), turning_->palette.start, of_turning_, ground);
            const std::size_t b = place(still_.image.at(x, y), still_.palette.start, of_still_, ground);
            if (a == ground && b == ground) {
                continue;
            }
            std::int16_t& out = mixed[a * colours.size() + b];
            if (out == kUnknown) {
                const Colour c = of(colours[a]);
                const Colour d = of(colours[b]);
                const Colour e{c.r + (d.r - c.r) * way, c.g + (d.g - c.g) * way, c.b + (d.b - c.b) * way};
                const std::size_t best = nearest_of(joined, e);
                const bool bare = a == ground || b == ground;
                out = bare && distance(of(colours[ground]), e) <= distance(of(joined[best]), e)
                          ? PixelImage::kClear
                          : static_cast<std::int16_t>(kTurningColours + best);
            }
            fade_.image.set(x, y, out);
        }
    }
    return fade_;
}

}  // namespace openmoo2::ui
