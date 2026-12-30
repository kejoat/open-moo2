// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Audience, news and the invaders' room in a picture of the player's own.
#include "openmoo2/ui/own_scene.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <utility>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/render/true_colour.hpp"

namespace openmoo2::ui {
namespace {

constexpr auto kColumns = static_cast<std::size_t>(kScreenSize.w);
constexpr auto kRows = static_cast<std::size_t>(kScreenSize.h);
constexpr int kSeen = 8;              // a colour that differs less (of 255) is grain of the painting
constexpr std::ptrdiff_t kGrown = 4;  // pixels around what moves that are the original's, too
constexpr std::int32_t kSoft = 2;     // the soft edge around them: twice the mean of so many pixels to each side
constexpr std::int32_t kEdge = 24;  // towards the left and right edge of the painting everything becomes the picture's

// One of the two directions of a pass over the 640x480 pixels: calls work(first pixel, distance of the pixels, count).
template <typename Work>
void lines(bool rows, const Work& work) {
    for (std::size_t i = 0; i < (rows ? kRows : kColumns); ++i) {
        work(rows ? i * kColumns : i, rows ? std::size_t{1} : kColumns, rows ? kColumns : kRows);
    }
}

// Every pixel becomes the largest of its neighbours up to `reach` away.
void grow(MovingPixels& pixels, std::ptrdiff_t reach) {
    MovingPixels from;
    for (const bool rows : {true, false}) {
        from = pixels;
        lines(rows, [&](std::size_t first, std::size_t step, std::size_t count) {
            std::ptrdiff_t last = -2 * reach - 1;
            const auto end = static_cast<std::ptrdiff_t>(count);
            for (std::ptrdiff_t p = 0; p < end + reach; ++p) {  // `last` = the last set pixel up to p
                if (p < end && from[first + (static_cast<std::size_t>(p) * step)] != 0) {
                    last = p;
                }
                if (p >= reach && p - last <= 2 * reach) {
                    pixels[first + (static_cast<std::size_t>(p - reach) * step)] = 1;
                }
            }
        });
    }
}

// Every value becomes the mean of its neighbours, twice.
void soften(std::vector<float>& values) {
    std::vector<float> line;
    for (const bool rows : {true, false, true, false}) {
        lines(rows, [&](std::size_t first, std::size_t step, std::size_t count) {
            line.resize(count);
            for (std::size_t p = 0; p < count; ++p) {
                line[p] = values[first + (p * step)];
            }
            const auto end = static_cast<std::ptrdiff_t>(count) - 1;
            for (std::ptrdiff_t p = 0; p <= end; ++p) {
                float sum = 0;
                for (std::ptrdiff_t k = p - kSoft; k <= p + kSoft; ++k) {
                    sum += line[static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(k, 0, end))];
                }
                values[first + (static_cast<std::size_t>(p) * step)] = sum / ((2 * kSoft) + 1);
            }
        });
    }
}

// Numbers for the pictures of all painters: two scenes one after the other never have the same.
std::uint64_t next_number() {
    static std::uint64_t number = std::uint64_t{1} << 32;
    return ++number;
}

}  // namespace

void add_moving(MovingPixels& moving, const ScenePainting& painting, const render::Framebuffer8& other) {
    moving.resize(kColumns * kRows, 0);
    if (other.size() != kScreenSize || painting.still.size() != kScreenSize) {
        return;
    }
    const auto a = painting.still.pixels();
    const auto b = other.pixels();
    for (std::size_t i = 0; i < moving.size(); ++i) {
        if (a[i] == b[i]) {
            continue;
        }
        const formats::Rgb& x = painting.colours.colors[a[i]];
        const formats::Rgb& y = painting.colours.colors[b[i]];
        if (std::max({std::abs(x.r - y.r), std::abs(x.g - y.g), std::abs(x.b - y.b)}) > kSeen) {
            moving[i] = 1;
        }
    }
}

ScenePainting painting_of(const std::optional<formats::PalettePart>& palette,
                          const std::vector<std::shared_ptr<const render::Sprite>>& frames, std::size_t rest,
                          std::size_t end, std::size_t loop) {
    ScenePainting out;
    Surface colours;
    if (palette) {
        colours.apply(*palette);
    }
    out.colours = colours.rgb_palette();
    render::Framebuffer8 picture(kScreenSize);
    const auto draw = [&](std::size_t i) {
        if (frames[i]) {
            render::draw_sprite(picture, *frames[i], {0, 0}, nullptr);
        }
    };
    end = std::min(end, frames.size());
    for (std::size_t i = 0; i < end; ++i) {
        draw(i);
        if (i == rest) {
            out.still = picture;
        } else if (i > rest) {
            add_moving(out.moving, out, picture);
        }
    }
    for (std::size_t i = std::max(loop, rest); i < end; ++i) {  // the second round lies over the first one
        draw(i);
        add_moving(out.moving, out, picture);
    }
    out.moving.resize(kColumns * kRows, 0);
    out.holes = hole_colours(out.colours);
    return out;
}

std::array<std::uint8_t, 2> hole_colours(const formats::Palette& colours, std::size_t end) {
    std::array<std::uint8_t, 2> out{1, 1};
    const auto light = [&](std::size_t i) {
        const formats::Rgb& c = colours.colors[i];
        return c.r + c.g + c.b;
    };
    for (std::size_t i = 1; i < std::min(end, colours.colors.size()); ++i) {
        if (light(i) < light(out[0])) {
            out[0] = static_cast<std::uint8_t>(i);
        }
        if (light(i) > light(out[1])) {
            out[1] = static_cast<std::uint8_t>(i);
        }
    }
    return out;
}

HallPlace place_scene(render::Size picture, const SceneFrame& frame) {
    if (picture.w <= 0 || picture.h <= 0) {
        return {};
    }
    const double scale = kScreenSize.h * frame.scale / picture.h;
    return {frame.left + (((kScreenSize.w * frame.scale) - (picture.w * scale)) / 2), frame.top, scale};
}

ScenePainter::ScenePainter(const formats::RgbImage& picture, const SceneFrame& frame, ScenePainting painting)
    : painting_(std::move(painting)) {
    paint_own_picture(
        picture,
        place_scene({static_cast<std::int32_t>(picture.width), static_cast<std::int32_t>(picture.height)}, frame),
        frame, own_, painting_.sides);
    const auto left = static_cast<std::int32_t>(std::floor(frame.left));
    const auto top = static_cast<std::int32_t>(std::floor(frame.top));
    const auto right = static_cast<std::int32_t>(std::ceil(frame.left + (kScreenSize.w * frame.scale)));
    const auto bottom = static_cast<std::int32_t>(std::ceil(frame.top + (kScreenSize.h * frame.scale)));
    place_ = render::intersect({left, top, right - left, bottom - top}, {0, 0, frame.area.w, frame.area.h});
    const double step = 1 / frame.scale;
    columns_ = render::reaches_of(place_.w, (place_.x - frame.left) * step, step);
    lines_ = render::reaches_of(place_.h, (place_.y - frame.top) * step, step);
}

// How much of every pixel is the original's, and the columns in which that is anything at all.
void ScenePainter::cover(const MovingPixels& moving) {
    moving_ = moving;
    MovingPixels grown = moving;
    grow(grown, kGrown);
    cover_.assign(grown.begin(), grown.end());
    soften(cover_);
    MovingPixels used(cover_.size());
    for (std::size_t i = 0; i < cover_.size(); ++i) {
        const std::size_t x = i % kColumns;
        cover_[i] *= std::min(static_cast<float>(std::min(x, kColumns - 1 - x)) / kEdge, 1.0F);
        used[i] = cover_[i] > 0 ? 1 : 0;
    }
    // A pixel of the window looks at neighbours of the painting's pixel under it (render::reaches_of).
    grow(used, static_cast<std::ptrdiff_t>(std::max(columns_.taps, lines_.taps)));
    runs_.assign(kRows, {});
    const std::int32_t middle = static_cast<std::int32_t>(columns_.taps / 2) - 1;
    for (std::size_t y = 0; y < kRows; ++y) {
        for (std::int32_t x = 0; x < place_.w; ++x) {
            const std::int32_t under =
                std::clamp(columns_.first[static_cast<std::size_t>(x)] + middle, 0, kScreenSize.w - 1);
            if (used[(y * kColumns) + static_cast<std::size_t>(under)] == 0) {
                continue;
            }
            if (runs_[y].empty() || runs_[y].back().to != x) {
                runs_[y].push_back({x, x});
            }
            runs_[y].back().to = x + 1;
        }
    }
    const std::size_t width = static_cast<std::size_t>(place_.w) * 4;
    sums_.assign(width, 0);
    wide_.assign(kRows * width, 0);
    for (std::size_t i = 3; i < wide_.size(); i += 4) {
        wide_[i] = 1;
    }
    picture_ = own_;
}

// A row of the painting as it is now: what it adds to the player's picture, and how much of that stays; as wide as the
// window shows it. Where the original covers all: its own colour, less the part of the painting that shines through,
// for that part comes from the player's picture. Where nothing has moved and all shines through, nothing is added.
void ScenePainter::widen(std::size_t row, const render::Framebuffer8& now) {
    if (runs_[row].empty()) {
        return;
    }
    const bool solid = static_cast<std::int32_t>(row) >= painting_.solid_from;
    const auto shine = static_cast<float>(solid ? 0 : painting_.shine);
    const auto here = now.pixels().subspan(row * kColumns, kColumns);
    const auto still = painting_.still.pixels().subspan(row * kColumns, kColumns);
    std::array<float, kColumns * 4> narrow{};
    for (std::size_t x = 0; x < kColumns; ++x) {
        const float covered = cover_[(row * kColumns) + x];
        const formats::Rgb& a = painting_.colours.colors[here[x]];
        const formats::Rgb& b = painting_.colours.colors[still[x]];
        float* to = &narrow[x * 4];
        to[0] = covered * (static_cast<float>(a.r) - (shine * static_cast<float>(b.r)));
        to[1] = covered * (static_cast<float>(a.g) - (shine * static_cast<float>(b.g)));
        to[2] = covered * (static_cast<float>(a.b) - (shine * static_cast<float>(b.b)));
        to[3] = 1 - (covered * (1 - shine));
    }
    float* out = &wide_[row * static_cast<std::size_t>(place_.w) * 4];
    for (const Run& run : runs_[row]) {
        for (std::int32_t x = run.from; x < run.to; ++x) {
            const float* weight = &columns_.weights[static_cast<std::size_t>(x) * columns_.taps];
            float sum[4] = {0, 0, 0, 0};
            for (std::size_t k = 0; k < columns_.taps; ++k) {
                const std::int32_t at = std::clamp(
                    columns_.first[static_cast<std::size_t>(x)] + static_cast<std::int32_t>(k), 0, kScreenSize.w - 1);
                const float* from = &narrow[static_cast<std::size_t>(at) * 4];
                for (std::size_t c = 0; c < 4; ++c) {
                    sum[c] += weight[k] * from[c];
                }
            }
            std::copy_n(sum, 4, &out[static_cast<std::size_t>(x) * 4]);
        }
    }
}

// The row of the painting for a number that may lie beside it.
static std::size_t painting_row(std::int32_t row) {
    return static_cast<std::size_t>(std::clamp(row, 0, kScreenSize.h - 1));
}

// A row of the window: the player's picture as far as it stays, and what is added.
void ScenePainter::lay(std::int32_t line) {
    const auto y = static_cast<std::size_t>(line);
    const std::int32_t first = lines_.first[y];
    const std::size_t to =
        (static_cast<std::size_t>(line + place_.y) * own_.pitch()) + (static_cast<std::size_t>(place_.x) * 4);
    const float* weight = &lines_.weights[y * lines_.taps];
    for (const Run& run : runs_[painting_row(first + static_cast<std::int32_t>(lines_.taps / 2) - 1)]) {
        const std::size_t from = static_cast<std::size_t>(run.from) * 4;
        const std::size_t end = static_cast<std::size_t>(run.to) * 4;
        float* sum = sums_.data();
        std::fill(sum + from, sum + end, 0.0F);
        for (std::size_t k = 0; k < lines_.taps; ++k) {
            const float w = weight[k];
            const float* row =
                &wide_[painting_row(first + static_cast<std::int32_t>(k)) * static_cast<std::size_t>(place_.w) * 4];
            for (std::size_t i = from; i < end; ++i) {
                sum[i] += w * row[i];
            }
        }
        const std::uint8_t* own = &own_.bytes[to];
        std::uint8_t* out = &picture_.bytes[to];
        for (std::size_t i = from; i < end; i += 4) {
            const float stays = sum[i + 3];
            for (std::size_t c = 0; c < 3; ++c) {
                const float value = (static_cast<float>(own[i + c]) * stays) + sum[i + c] + 0.5F;
                out[i + c] = static_cast<std::uint8_t>(std::clamp(value, 0.0F, 255.0F));
            }
        }
    }
}

const render::Rgba32Image& ScenePainter::paint(const render::Framebuffer8& now, bool settled) {
    if (now.size() != kScreenSize) {
        return own_;
    }
    const auto start = std::chrono::steady_clock::now();
    MovingPixels at_once;
    if (!settled) {
        add_moving(at_once, painting_, now);
    }
    const MovingPixels& moving = settled ? painting_.moving : at_once;
    const bool same_cover = !runs_.empty() && moving == moving_;
    if (!same_cover) {
        cover(moving);
    }
    // Only what has changed since the last picture is painted again.
    std::array<std::uint8_t, kRows> changed{};
    for (std::size_t y = 0; y < kRows; ++y) {
        const bool same = same_cover && std::ranges::equal(now.pixels().subspan(y * kColumns, kColumns),
                                                           now_.pixels().subspan(y * kColumns, kColumns));
        changed[y] = same ? 0 : 1;
    }
    if (std::ranges::find(changed, 1) == changed.end()) {
        return picture_;
    }
    now_ = now;
    number_ = next_number();
    for (std::size_t y = 0; y < kRows; ++y) {
        if (changed[y] != 0) {
            widen(y, now);
        }
    }
    for (std::int32_t y = 0; y < place_.h; ++y) {
        const std::int32_t first = lines_.first[static_cast<std::size_t>(y)];
        for (std::int32_t k = 0; k < static_cast<std::int32_t>(lines_.taps); ++k) {
            if (changed[painting_row(first + k)] != 0) {
                lay(y);
                break;
            }
        }
    }
    OPENMOO2_LOG_TRACE(
        "ui", "own scene painted in {} us, cover {}",
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count(),
        same_cover ? "kept" : "made");
    return picture_;
}

bool OwnScene::fit(const SceneFrame& frame, const std::function<ScenePainting()>& about) {
    if (frame_ == frame) {
        return shown();
    }
    frame_ = frame;
    painter_.reset();
    // The painting has to reach the window's top and bottom, or rows would be left without a picture.
    const bool full = frame.area.w > 0 && frame.area.h > 0 && frame.top < 1 &&
                      frame.top + (kScreenSize.h * frame.scale) > frame.area.h - 1;
    if (!pictures_ || !pictures_->open || !full) {
        return false;
    }
    const auto start = std::chrono::steady_clock::now();
    // A picture that cannot be read, or no longer has the size seen in the folder, makes room for the next best one;
    // whoever opens it has logged why.
    std::vector<std::size_t> unusable;
    std::optional<std::size_t> chosen;
    std::shared_ptr<const formats::RgbImage> read;
    while (!read && (chosen = choose_hall(*pictures_, frame.area, unusable))) {
        const render::Size size = pictures_->halls[*chosen].size;
        read = pictures_->open(*chosen);
        if (!read || static_cast<std::int32_t>(read->width) != size.w ||
            static_cast<std::int32_t>(read->height) != size.h) {
            read.reset();
            unusable.push_back(*chosen);
        }
    }
    if (!read) {
        return false;
    }
    const OwnHalls::Hall& picture = pictures_->halls[*chosen];
    ScenePainting painting = about();
    holes_ = painting.holes;
    hole_ = holes_[0];
    painter_ = std::make_unique<ScenePainter>(*read, frame, std::move(painting));
    OPENMOO2_LOG_INFO(
        "ui", "{}: own picture {} ({}x{}) in {}x{}, ready in {} ms", name_, log::untrusted(picture.name),
        picture.size.w, picture.size.h, frame.area.w, frame.area.h,
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
    return true;
}

TrueScene OwnScene::paint(const render::Framebuffer8& now, bool settled) {
    if (!painter_) {
        return {};
    }
    const render::Rgba32Image& picture = painter_->paint(now, settled);
    return {.picture = &picture, .number = painter_->number(), .holes = holes_};
}

}  // namespace openmoo2::ui
