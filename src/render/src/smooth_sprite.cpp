// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/render/smooth_sprite.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace openmoo2::render {
namespace {

constexpr std::size_t kParts = 4;             // red, green, blue, cover
constexpr float kNothing = 1.0F / 128.0F;     // less cover than this is not drawn
constexpr float kAll = 1.0F - kNothing;       // more hides what is below
constexpr std::size_t kMixes = 64 * 64 * 64;  // 6 bits per colour part, as the palette has

// Calls `put` with column, row and value of every lit pixel.
template <typename Put>
void for_each_lit(const Sprite& s, const Put& put) {
    if (s.coding == Sprite::Coding::raw) {
        for (std::int32_t y = 0; y < s.size.h; ++y) {
            for (std::int32_t x = 0; x < s.size.w; ++x) {
                const std::uint8_t v = s.bytes[static_cast<std::size_t>(y) * static_cast<std::size_t>(s.size.w) +
                                               static_cast<std::size_t>(x)];
                if (v != 0) {
                    put(x, y, v);
                }
            }
        }
        return;
    }
    for (const SpriteRun& r : s.runs) {
        for (std::uint32_t k = 0; k < r.count; ++k) {
            const std::int32_t x = r.column + static_cast<std::int32_t>(k);
            const std::uint8_t v = s.bytes[r.offset + k];
            if (v != 0 && x >= 0 && x < s.size.w && r.row >= 0 && r.row < s.size.h) {
                put(x, r.row, v);
            }
        }
    }
}

// Which old pixels the new pixels `from` .. `to` are made of, for a picture that begins at `start` and is `size` long:
// a tent as wide as an old pixel when enlarged, as a new one when made smaller. What reaches out of the picture counts
// as transparent.
struct Weights {
    struct Pixel {
        std::int32_t first = 0;  // old pixel
        std::int32_t count = 0;
        std::size_t at = 0;  // into `values`
    };
    std::vector<Pixel> pixels{};
    std::vector<float> values{};

    Weights(std::int32_t from, std::int32_t to, double start, double size, std::int32_t old) {
        const double step = old / size;
        const double reach = std::max(step, 1.0);
        pixels.reserve(static_cast<std::size_t>(to - from + 1));
        for (std::int32_t n = from; n <= to; ++n) {
            const double middle = (n + 0.5 - start) * step - 0.5;
            const auto low = static_cast<std::int32_t>(std::floor(middle - reach)) + 1;
            const auto high = static_cast<std::int32_t>(std::ceil(middle + reach)) - 1;
            const auto part = [&](std::int32_t k) { return 1.0 - std::abs(k - middle) / reach; };
            double whole = 0.0;
            for (std::int32_t k = low; k <= high; ++k) {
                whole += part(k);
            }
            const std::int32_t first = std::max(low, 0);
            const std::int32_t last = std::min(high, old - 1);
            pixels.push_back({first, std::max(last - first + 1, 0), values.size()});
            for (std::int32_t k = first; k <= last; ++k) {
                values.push_back(static_cast<float>(part(k) / whole));
            }
        }
    }
};

}  // namespace

void SmoothPainter::use(const formats::Vga6Palette& palette, std::size_t steady) {
    const bool same = steady_ == steady && std::equal(palette.begin(), palette.end(), palette_.begin(),
                                                      [](const formats::Vga6& a, const formats::Vga6& b) {
                                                          return a.r == b.r && a.g == b.g && a.b == b.b;
                                                      });
    if (same) {
        return;
    }
    palette_ = palette;
    steady_ = steady;
    nearest_.assign(kMixes, std::int16_t{-1});
    colours_.clear();
    large_.clear();
    oldest_ = 0;
}

std::uint8_t SmoothPainter::nearest(float r, float g, float b) {
    const auto part = [](float v) { return std::clamp(static_cast<std::int32_t>(v + 0.5F), 0, 63); };
    const std::int32_t red = part(r);
    const std::int32_t green = part(g);
    const std::int32_t blue = part(b);
    std::int16_t& known = nearest_[static_cast<std::size_t>((red * 64 + green) * 64 + blue)];
    if (known < 0) {
        std::int32_t best = std::numeric_limits<std::int32_t>::max();
        for (std::size_t i = 0; i < steady_; ++i) {
            const std::int32_t dr = palette_[i].r - red;
            const std::int32_t dg = palette_[i].g - green;
            const std::int32_t db = palette_[i].b - blue;
            const std::int32_t d = dr * dr + dg * dg + db * db;
            if (d < best) {
                best = d;
                known = static_cast<std::int16_t>(i);
            }
        }
    }
    return static_cast<std::uint8_t>(known);
}

const SmoothPainter::Colours& SmoothPainter::colours_of(const Sprite& sprite) {
    const auto [it, fresh] = colours_.try_emplace(&sprite);
    if (fresh) {
        const auto width = static_cast<std::size_t>(sprite.size.w);
        it->second.assign(width * static_cast<std::size_t>(sprite.size.h) * kParts, 0.0F);
        for_each_lit(sprite, [&](std::int32_t x, std::int32_t y, std::uint8_t v) {
            float* p = &it->second[(static_cast<std::size_t>(y) * width + static_cast<std::size_t>(x)) * kParts];
            p[0] = palette_[v].r;
            p[1] = palette_[v].g;
            p[2] = palette_[v].b;
            p[3] = 1.0F;
        });
    }
    return it->second;
}

const std::vector<SmoothPainter::Dot>& SmoothPainter::dots(const Sprite& sprite) {
    const auto [it, fresh] = dots_.try_emplace(&sprite);
    if (fresh) {
        for_each_lit(sprite, [&](std::int32_t x, std::int32_t y, std::uint8_t v) {
            it->second.push_back({static_cast<std::int16_t>(x), static_cast<std::int16_t>(y), v});
        });
    }
    return it->second;
}

// Adds `share` of the picture at its new size to `sum`, which covers `part`: first the columns, then the rows.
void SmoothPainter::add(std::vector<float>& sum, const Sprite& sprite, float share, const ExactRect& to,
                        const ClipRect& part) {
    const Colours& old = colours_of(sprite);
    const Weights across(part.x1, part.x2, to.x, to.w, sprite.size.w);
    const Weights down(part.y1, part.y2, to.y, to.h, sprite.size.h);
    std::int32_t first = sprite.size.h;
    std::int32_t last = -1;
    for (const Weights::Pixel& p : down.pixels) {
        if (p.count > 0) {
            first = std::min(first, p.first);
            last = std::max(last, p.first + p.count - 1);
        }
    }
    if (first > last) {
        return;
    }
    const std::size_t line = across.pixels.size() * kParts;
    const auto old_width = static_cast<std::size_t>(sprite.size.w);
    rows_.assign(static_cast<std::size_t>(last - first + 1) * line, 0.0F);
    float* into = rows_.data();
    for (std::int32_t y = first; y <= last; ++y) {
        const float* row = &old[static_cast<std::size_t>(y) * old_width * kParts];
        for (const Weights::Pixel& p : across.pixels) {
            const float* from = row + static_cast<std::size_t>(p.first) * kParts;
            for (std::int32_t k = 0; k < p.count; ++k, from += kParts) {
                const float weight = across.values[p.at + static_cast<std::size_t>(k)];
                for (std::size_t c = 0; c < kParts; ++c) {
                    into[c] += weight * from[c];
                }
            }
            into += kParts;
        }
    }
    float* out = sum.data();
    for (const Weights::Pixel& p : down.pixels) {
        for (std::int32_t k = 0; k < p.count; ++k) {
            const float weight = share * down.values[p.at + static_cast<std::size_t>(k)];
            const float* from = &rows_[static_cast<std::size_t>(p.first + k - first) * line];
            for (std::size_t c = 0; c < line; ++c) {
                out[c] += weight * from[c];
            }
        }
        out += line;
    }
}

// The picture at its new size, worked out only when it is another one than last time.
const std::vector<float>& SmoothPainter::ready(const Sprite& first, const Sprite* second, float share,
                                               const ExactRect& to, const ClipRect& part) {
    constexpr std::size_t kLarge = 64 * 64;  // pixels; smaller ones are not worth keeping
    constexpr std::size_t kKept = 16;
    const std::size_t pixels =
        static_cast<std::size_t>(part.x2 - part.x1 + 1) * static_cast<std::size_t>(part.y2 - part.y1 + 1);
    Ready* r = &small_;
    if (pixels > kLarge) {
        const auto same = std::ranges::find_if(large_, [&](const Ready& k) {
            return k.first == &first && k.second == second && k.share == share && k.to == to && k.part == part;
        });
        if (same != large_.end()) {
            return same->sum;
        }
        if (large_.size() < kKept) {
            r = &large_.emplace_back();
        } else {
            r = &large_[oldest_];
            oldest_ = (oldest_ + 1) % kKept;
        }
    }
    r->first = &first;
    r->second = second;
    r->share = share;
    r->to = to;
    r->part = part;
    r->sum.assign(pixels * kParts, 0.0F);
    if (share < 1.0F) {
        add(r->sum, first, 1.0F - share, to, part);
    }
    if (share > 0.0F) {
        add(r->sum, *second, share, to, part);
    }
    return r->sum;
}

// The pixels of the canvas a picture touches: one more on each side for its soft edge. Empty (x1 > x2) when none.
ClipRect SmoothPainter::part_of(const Framebuffer8& fb, const ClipRect& clip, const Sprite& first,
                                const ExactRect& to) const noexcept {
    if (steady_ == 0 || to.w <= 0.0 || to.h <= 0.0 || first.size.w <= 0 || first.size.h <= 0) {
        return {1, 1, 0, 0};
    }
    return {std::max({static_cast<std::int32_t>(std::floor(to.x)) - 1, clip.x1, 0}),
            std::max({static_cast<std::int32_t>(std::floor(to.y)) - 1, clip.y1, 0}),
            std::min({static_cast<std::int32_t>(std::ceil(to.x + to.w)), clip.x2, fb.width() - 1}),
            std::min({static_cast<std::int32_t>(std::ceil(to.y + to.h)), clip.y2, fb.height() - 1})};
}

void SmoothPainter::picture(Framebuffer8& fb, const ClipRect& clip, const Sprite& first, const Sprite* second,
                            double share, const ExactRect& to) {
    const ClipRect part = part_of(fb, clip, first, to);
    if (part.x1 > part.x2 || part.y1 > part.y2) {
        return;
    }
    const auto columns = static_cast<std::size_t>(part.x2 - part.x1 + 1);
    const float other = second == nullptr ? 0.0F : static_cast<float>(std::clamp(share, 0.0, 1.0));
    const float* p = ready(first, second, other, to, part).data();
    for (std::int32_t y = part.y1; y <= part.y2; ++y) {
        std::uint8_t* out = fb.row(y).data() + part.x1;
        for (std::size_t x = 0; x < columns; ++x, p += kParts, ++out) {
            const float cover = p[3];
            if (cover >= kAll) {
                *out = nearest(p[0], p[1], p[2]);
            } else if (cover > kNothing) {
                const formats::Vga6& under = palette_[*out];
                const float rest = 1.0F - cover;
                *out = nearest(p[0] + rest * under.r, p[1] + rest * under.g, p[2] + rest * under.b);
            }
        }
    }
}

void SmoothPainter::veil(Framebuffer8& fb, const ClipRect& clip, const Sprite& picture, const ExactRect& to,
                         double strength) {
    constexpr float kDark = 0.6F;   // of the picture's own light
    constexpr float kGrain = 0.6F;  // how strongly a pixel that is drawn covers; the rest is done by drawing fewer
    // In which order the pixels of an 8 x 8 field are drawn: evenly spread, whatever their number.
    constexpr auto kOrder = [] {
        std::array<std::uint8_t, 64> out{};
        for (std::size_t n = 0; n < out.size(); ++n) {
            const std::size_t x = n % 8;
            const std::size_t y = n / 8;
            std::size_t v = 0;
            for (std::size_t bit = 0; bit < 3; ++bit) {
                const std::size_t b = (x >> bit) & 1U;
                const std::size_t c = (y >> bit) & 1U;
                v |= (((b ^ c) << 1U) | c) << (2 * (2 - bit));
            }
            out[n] = static_cast<std::uint8_t>(v);
        }
        return out;
    }();
    const ClipRect part = part_of(fb, clip, picture, to);
    if (part.x1 > part.x2 || part.y1 > part.y2 || strength <= 0.0) {
        return;
    }
    // One pixel of the picture for each one of the canvas: in the grain a finer way would not be seen, and most pixels
    // are left out before the picture is asked at all.
    const Colours& colours = colours_of(picture);
    const auto full = static_cast<float>(std::min(strength, 1.0));
    struct Column {
        std::size_t at = 0;   // into a row of the picture
        float square = 0.0F;  // of the distance from the middle; 1 at the edge
    };
    std::vector<Column> columns;
    columns.reserve(static_cast<std::size_t>(part.x2 - part.x1 + 1));
    const auto old_pixel = [](double part_of_side, std::int32_t size) {
        return static_cast<std::size_t>(
            std::clamp(static_cast<std::int32_t>(std::floor(part_of_side * size)), 0, size - 1));
    };
    const auto from_middle = [](double part_of_side) {
        const auto d = static_cast<float>(part_of_side * 2.0 - 1.0);
        return d * d;
    };
    for (std::int32_t x = part.x1; x <= part.x2; ++x) {
        const double u = (x + 0.5 - to.x) / to.w;
        columns.push_back({old_pixel(u, picture.size.w) * kParts, from_middle(u)});
    }
    for (std::int32_t y = part.y1; y <= part.y2; ++y) {
        const double v = (y + 0.5 - to.y) / to.h;
        const float down = 1.0F - from_middle(v);
        if (down <= 0.0F) {
            continue;
        }
        const float* row = &colours[old_pixel(v, picture.size.h) * static_cast<std::size_t>(picture.size.w) * kParts];
        std::uint8_t* out = fb.row(y).data() + part.x1;
        std::int32_t x = part.x1;
        for (const Column& c : columns) {
            const float inner = down - c.square;
            const std::uint8_t turn = kOrder[static_cast<std::size_t>((y & 7) * 8 + (x & 7))];
            const float least = kGrain * (static_cast<float>(turn) + 0.5F);
            ++x;
            std::uint8_t& pixel = *out++;
            if (inner <= 0.0F || full * inner * inner * (3.0F - 2.0F * inner) * 64.0F <= least) {
                continue;
            }
            const float* p = row + c.at;
            if (p[3] <= 0.0F) {
                continue;
            }
            constexpr float kLight = kGrain * kDark;
            constexpr float kRest = 1.0F - kGrain;
            const formats::Vga6& under = palette_[pixel];
            const std::uint8_t mixed = nearest(kLight * p[0] + kRest * under.r, kLight * p[1] + kRest * under.g,
                                               kLight * p[2] + kRest * under.b);
            // A veil only adds light: a bright cloud or star behind it stays as it is.
            const auto sum = [](const formats::Vga6& k) { return k.r + k.g + k.b; };
            if (sum(palette_[mixed]) > sum(under)) {
                pixel = mixed;
            }
        }
    }
}

void SmoothPainter::line(Framebuffer8& fb, const ClipRect& clip, const Line& line, const LinePattern& pattern,
                         std::int32_t counter) {
    const double dx = line.x2 - line.x1;
    const double dy = line.y2 - line.y1;
    const bool flat = std::abs(dx) >= std::abs(dy);
    const double length = flat ? dx : dy;
    if (steady_ == 0 || std::abs(length) < 0.5) {
        return;
    }
    const double slope = (flat ? dy : dx) / length;
    const double start = flat ? line.x1 : line.y1;
    const double beside = flat ? line.y1 : line.x1;
    const ClipRect area{std::max(clip.x1, 0), std::max(clip.y1, 0), std::min(clip.x2, fb.width() - 1),
                        std::min(clip.y2, fb.height() - 1)};
    const auto first = static_cast<std::int32_t>(std::floor(std::min(start, start + length)));
    const auto last = static_cast<std::int32_t>(std::floor(std::max(start, start + length)));
    const std::int32_t from = std::max(first, flat ? area.x1 : area.y1);
    const std::int32_t to = std::min(last, flat ? area.x2 : area.y2);
    for (std::int32_t i = from; i <= to; ++i) {
        const double middle = beside + (i + 0.5 - start) * slope;
        const double low = middle - line.width / 2.0;
        const double high = middle + line.width / 2.0;
        const std::int32_t along = length > 0 ? i - first : last - i;
        const formats::Vga6& ink = palette_[pattern[static_cast<std::size_t>(((along - counter) % 8 + 8) % 8)]];
        for (auto j = static_cast<std::int32_t>(std::floor(low)); j < high; ++j) {
            const render::Point at = flat ? Point{i, j} : Point{j, i};
            const auto cover = static_cast<float>(std::min(high, j + 1.0) - std::max(low, static_cast<double>(j)));
            if (cover <= kNothing || at.x < area.x1 || at.x > area.x2 || at.y < area.y1 || at.y > area.y2) {
                continue;
            }
            const formats::Vga6& under = palette_[fb.at(at)];
            const float rest = 1.0F - cover;
            fb.put(at, nearest(cover * ink.r + rest * under.r, cover * ink.g + rest * under.g,
                               cover * ink.b + rest * under.b));
        }
    }
}

}  // namespace openmoo2::render
