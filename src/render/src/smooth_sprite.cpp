// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/render/smooth_sprite.hpp"

#include <algorithm>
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

// Which old pixels one new pixel is made of: a tent as wide as an old pixel when enlarged, as a new one when made
// smaller. What reaches out of the picture counts as transparent.
struct Tent {
    std::int32_t first = 0;
    std::int32_t last = -1;
    double middle = 0.0;
    double reach = 1.0;
    double whole = 1.0;  // sum of all weights

    Tent(std::int32_t pixel, double start, double size, std::int32_t old) noexcept {
        const double step = old / size;
        middle = (pixel + 0.5 - start) * step - 0.5;
        reach = std::max(step, 1.0);
        const auto from = static_cast<std::int32_t>(std::floor(middle - reach)) + 1;
        const auto to = static_cast<std::int32_t>(std::ceil(middle + reach)) - 1;
        whole = 0.0;
        for (std::int32_t k = from; k <= to; ++k) {
            whole += part(k);
        }
        first = std::max(from, 0);
        last = std::min(to, old - 1);
    }
    [[nodiscard]] double part(std::int32_t k) const noexcept { return 1.0 - std::abs(k - middle) / reach; }
    [[nodiscard]] float weight(std::int32_t k) const noexcept { return static_cast<float>(part(k) / whole); }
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

// Adds `share` of the picture at its new size to sum_, which covers `part`: first the columns, then the rows.
void SmoothPainter::add(const Sprite& sprite, float share, const ExactRect& to, const ClipRect& part) {
    const Colours& old = colours_of(sprite);
    const auto columns = static_cast<std::size_t>(part.x2 - part.x1 + 1);
    const auto old_width = static_cast<std::size_t>(sprite.size.w);
    const std::int32_t first = Tent(part.y1, to.y, to.h, sprite.size.h).first;
    const std::int32_t last = Tent(part.y2, to.y, to.h, sprite.size.h).last;
    if (first > last) {
        return;
    }
    rows_.assign(static_cast<std::size_t>(last - first + 1) * columns * kParts, 0.0F);
    for (std::int32_t x = part.x1; x <= part.x2; ++x) {
        const Tent tent(x, to.x, to.w, sprite.size.w);
        for (std::int32_t k = tent.first; k <= tent.last; ++k) {
            const float weight = tent.weight(k);
            for (std::int32_t y = first; y <= last; ++y) {
                const float* from =
                    &old[(static_cast<std::size_t>(y) * old_width + static_cast<std::size_t>(k)) * kParts];
                float* into =
                    &rows_[(static_cast<std::size_t>(y - first) * columns + static_cast<std::size_t>(x - part.x1)) *
                           kParts];
                for (std::size_t c = 0; c < kParts; ++c) {
                    into[c] += weight * from[c];
                }
            }
        }
    }
    for (std::int32_t y = part.y1; y <= part.y2; ++y) {
        const Tent tent(y, to.y, to.h, sprite.size.h);
        float* into = &sum_[static_cast<std::size_t>(y - part.y1) * columns * kParts];
        for (std::int32_t k = tent.first; k <= tent.last; ++k) {
            const float weight = share * tent.weight(k);
            const float* from = &rows_[static_cast<std::size_t>(k - first) * columns * kParts];
            for (std::size_t c = 0; c < columns * kParts; ++c) {
                into[c] += weight * from[c];
            }
        }
    }
}

void SmoothPainter::picture(Framebuffer8& fb, const ClipRect& clip, const Sprite& first, const Sprite* second,
                            double share, const ExactRect& to) {
    if (steady_ == 0 || to.w <= 0.0 || to.h <= 0.0 || first.size.w <= 0 || first.size.h <= 0) {
        return;
    }
    // One pixel more on each side: the soft edge.
    const ClipRect part{std::max({static_cast<std::int32_t>(std::floor(to.x)) - 1, clip.x1, 0}),
                        std::max({static_cast<std::int32_t>(std::floor(to.y)) - 1, clip.y1, 0}),
                        std::min({static_cast<std::int32_t>(std::ceil(to.x + to.w)), clip.x2, fb.width() - 1}),
                        std::min({static_cast<std::int32_t>(std::ceil(to.y + to.h)), clip.y2, fb.height() - 1})};
    if (part.x1 > part.x2 || part.y1 > part.y2) {
        return;
    }
    const auto columns = static_cast<std::size_t>(part.x2 - part.x1 + 1);
    sum_.assign(columns * static_cast<std::size_t>(part.y2 - part.y1 + 1) * kParts, 0.0F);
    const float other = second == nullptr ? 0.0F : static_cast<float>(std::clamp(share, 0.0, 1.0));
    if (other < 1.0F) {
        add(first, 1.0F - other, to, part);
    }
    if (other > 0.0F) {
        add(*second, other, to, part);
    }
    const float* p = sum_.data();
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
