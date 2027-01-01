// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "picture_fit.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>

namespace openmoo2::ui {
namespace {

// The dots of the old picture that one dot of the new one covers, along one side, each with its share.
struct SourcePixels {
    std::int32_t first = 0;
    std::vector<double> shares{};
};
std::vector<SourcePixels> covered(std::int32_t from, std::int32_t to) {
    std::vector<SourcePixels> out(static_cast<std::size_t>(to));
    const double step = static_cast<double>(from) / to;
    for (std::int32_t i = 0; i < to; ++i) {
        const double begin = i * step;
        const double end = std::min<double>(begin + step, from);
        SourcePixels& c = out[static_cast<std::size_t>(i)];
        c.first = static_cast<std::int32_t>(begin);
        for (std::int32_t at = c.first; at < end; ++at) {
            c.shares.push_back(std::min(end, at + 1.0) - std::max<double>(begin, at));
        }
    }
    return out;
}

}  // namespace

render::Rect visible_part(const PixelImage& image) {
    std::int32_t left = image.size.w;
    std::int32_t top = image.size.h;
    std::int32_t right = 0;
    std::int32_t bottom = 0;
    for (std::int32_t y = 0; y < image.size.h; ++y) {
        for (std::int32_t x = 0; x < image.size.w; ++x) {
            if (image.at(x, y) != PixelImage::kClear) {
                left = std::min(left, x);
                right = std::max(right, x + 1);
                top = std::min(top, y);
                bottom = y + 1;
            }
        }
    }
    return right > left ? render::Rect{left, top, right - left, bottom - top} : render::Rect{};
}

render::Size fitted(render::Size thing, render::Size most) noexcept {
    if (thing.w <= 0 || thing.h <= 0 || most.w <= 0 || most.h <= 0) {
        return {};
    }
    const double scale = std::min({static_cast<double>(most.w) / thing.w, static_cast<double>(most.h) / thing.h,
                                   static_cast<double>(kMostTimes)});
    const auto part = [scale](std::int32_t side) {
        return std::max(static_cast<std::int32_t>(std::lround(side * scale)), 1);
    };
    return {part(thing.w), part(thing.h)};
}

PictureFit::PictureFit(const formats::PalettePart& colours) : colours_(colours), known_(std::size_t{1} << 15U, -1) {}

const formats::Vga6* PictureFit::colour_of(std::int16_t value) const noexcept {
    const std::int32_t index = value - colours_.start;
    const bool own =
        value != PixelImage::kClear && index >= 0 && index < static_cast<std::int32_t>(colours_.colours.size());
    return own ? &colours_.colours[static_cast<std::size_t>(index)] : nullptr;
}

std::int16_t PictureFit::nearest(const Colour& wanted) {
    const auto five = [](double part) { return static_cast<std::size_t>(std::clamp(part, 0.0, 63.0) / 2); };
    std::int16_t& known = known_[(five(wanted.r) << 10U) | (five(wanted.g) << 5U) | five(wanted.b)];
    if (known < 0) {
        double least = std::numeric_limits<double>::max();
        for (std::size_t i = 0; i < colours_.colours.size(); ++i) {
            const formats::Vga6& c = colours_.colours[i];
            const double r = c.r - wanted.r;
            const double g = c.g - wanted.g;
            const double b = c.b - wanted.b;
            if (const double far = r * r + g * g + b * b; far < least) {
                least = far;
                known = static_cast<std::int16_t>(colours_.start + static_cast<std::int32_t>(i));
            }
        }
    }
    return known;
}

PixelImage PictureFit::resized(const PixelImage& image, render::Size to) {
    PixelImage out(to);
    if (image.empty() || to.w <= 0 || to.h <= 0) {
        return out;
    }
    const std::vector<SourcePixels> columns = covered(image.size.w, to.w);
    const std::vector<SourcePixels> rows = covered(image.size.h, to.h);
    for (std::int32_t y = 0; y < to.h; ++y) {
        const SourcePixels& down = rows[static_cast<std::size_t>(y)];
        for (std::int32_t x = 0; x < to.w; ++x) {
            const SourcePixels& across = columns[static_cast<std::size_t>(x)];
            Colour sum;
            double all = 0;
            double solid = 0;
            double most = 0;
            std::int16_t main = PixelImage::kClear;  // of what lies there: the value with the largest single share
            bool mixed = false;
            bool own = true;
            for (std::size_t j = 0; j < down.shares.size(); ++j) {
                for (std::size_t i = 0; i < across.shares.size(); ++i) {
                    const double share = down.shares[j] * across.shares[i];
                    all += share;
                    const std::int16_t value = image.at(across.first + static_cast<std::int32_t>(i),
                                                        down.first + static_cast<std::int32_t>(j));
                    if (value == PixelImage::kClear) {
                        continue;
                    }
                    solid += share;
                    mixed = mixed || (main != PixelImage::kClear && value != main);
                    if (share > most) {
                        most = share;
                        main = value;
                    }
                    if (const formats::Vga6* c = colour_of(value)) {
                        sum = {sum.r + c->r * share, sum.g + c->g * share, sum.b + c->b * share};
                    } else {
                        own = false;  // a colour of the window: it is not mixed
                    }
                }
            }
            if (solid * 2 >= all && solid > 0) {
                out.set(x, y, mixed && own ? nearest({sum.r / solid, sum.g / solid, sum.b / solid}) : main);
            }
        }
    }
    return out;
}

PictureFit::Light PictureFit::light_of(const PixelImage& image) const {
    Light out;
    double count = 0;
    double sum = 0;
    double squares = 0;
    for (const std::int16_t value : image.pixels) {
        if (const formats::Vga6* c = colour_of(value)) {
            const double light = (c->r + c->g + c->b) / 3.0;
            count += 1;
            sum += light;
            squares += light * light;
            out.mean = {out.mean.r + c->r, out.mean.g + c->g, out.mean.b + c->b};
        }
    }
    if (count > 0) {
        out.mean = {out.mean.r / count, out.mean.g / count, out.mean.b / count};
        out.spread = std::sqrt(std::max(squares / count - sum / count * sum / count, 0.0));
    }
    return out;
}

// Two rows up and down are needed, because the stripes come back every three or four rows.
PixelImage PictureFit::calmed(const PixelImage& image, const Light& wanted) {
    constexpr std::array<double, 5> kDown{1, 2, 2, 2, 1};
    constexpr std::array<double, 3> kAcross{1, 2, 1};
    std::vector<Colour> mixed(image.pixels.size());
    Light now;
    double count = 0;
    double sum = 0;
    double squares = 0;
    const auto place = [&image](std::int32_t x, std::int32_t y) {
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(image.size.w) + static_cast<std::size_t>(x);
    };
    for (std::int32_t y = 0; y < image.size.h; ++y) {
        for (std::int32_t x = 0; x < image.size.w; ++x) {
            if (colour_of(image.at(x, y)) == nullptr) {
                continue;
            }
            Colour c;
            double weight = 0;
            for (std::int32_t j = 0; j < 5; ++j) {
                for (std::int32_t i = 0; i < 3; ++i) {
                    if (const formats::Vga6* one = colour_of(image.at(x + i - 1, y + j - 2))) {
                        const double part =
                            kDown.at(static_cast<std::size_t>(j)) * kAcross.at(static_cast<std::size_t>(i));
                        weight += part;
                        c = {c.r + one->r * part, c.g + one->g * part, c.b + one->b * part};
                    }
                }
            }
            c = {c.r / weight, c.g / weight, c.b / weight};
            mixed[place(x, y)] = c;
            const double light = (c.r + c.g + c.b) / 3;
            count += 1;
            sum += light;
            squares += light * light;
            now.mean = {now.mean.r + c.r, now.mean.g + c.g, now.mean.b + c.b};
        }
    }
    PixelImage out = image;
    if (count == 0) {
        return out;
    }
    now.mean = {now.mean.r / count, now.mean.g / count, now.mean.b / count};
    now.spread = std::sqrt(std::max(squares / count - sum / count * sum / count, 0.0));
    const double wider = now.spread > 0 ? std::clamp(wanted.spread / now.spread, 0.7, 1.6) : 1;
    for (std::int32_t y = 0; y < image.size.h; ++y) {
        for (std::int32_t x = 0; x < image.size.w; ++x) {
            if (colour_of(image.at(x, y)) != nullptr) {
                const Colour& c = mixed[place(x, y)];
                out.set(x, y,
                        nearest({wanted.mean.r + (c.r - now.mean.r) * wider, wanted.mean.g + (c.g - now.mean.g) * wider,
                                 wanted.mean.b + (c.b - now.mean.b) * wider}));
            }
        }
    }
    return out;
}

void PictureFit::calm(std::vector<PixelImage>& frames, std::size_t disturbed) {
    if (disturbed == 0 || frames.size() <= disturbed) {
        return;
    }
    const Light last = light_of(frames.back());
    const Light first = light_of(frames[disturbed]);
    for (std::size_t f = 0; f < disturbed; ++f) {
        const double way = static_cast<double>(f + 1) / static_cast<double>(disturbed + 1);
        const auto between = [way](double a, double b) { return a + (b - a) * way; };
        frames[f] = calmed(frames[f], {.mean = {between(last.mean.r, first.mean.r), between(last.mean.g, first.mean.g),
                                                between(last.mean.b, first.mean.b)},
                                       .spread = between(last.spread, first.spread)});
    }
}

std::shared_ptr<const TurningPicture> resized(const TurningPicture& turning, render::Size to) {
    auto out = std::make_shared<TurningPicture>();
    out->palette = turning.palette;
    out->turns = turning.turns;
    out->whole = turning.whole;
    out->frames.reserve(turning.frames.size());
    PictureFit fit(turning.palette);
    for (const PixelImage& frame : turning.frames) {
        out->frames.push_back(fit.resized(frame, to));
    }
    return out;
}

}  // namespace openmoo2::ui
