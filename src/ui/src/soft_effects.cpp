// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/soft_effects.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <numeric>
#include <utility>

#include "openmoo2/ui/access.hpp"

namespace openmoo2::ui {
namespace {

// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): only measurements change it
SoftWays g_ways = kSoftChosen;

float linear_of(int six) {
    const double c = six / 63.0;
    return static_cast<float>(c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4));
}

// Linear light to the palette's 0..63, with a fraction.
float six_of(float light) {
    constexpr int kSteps = 4096;
    static const std::vector<float> kTable = [] {
        std::vector<float> t;
        for (int i = 0; i <= kSteps; ++i) {
            const double v = static_cast<double>(i) / kSteps;
            t.push_back(static_cast<float>(63 * (v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - 0.055)));
        }
        return t;
    }();
    return kTable[static_cast<std::size_t>(std::clamp(light, 0.0F, 1.0F) * static_cast<float>(kSteps))];
}

// The nearest entry of the palette; the beams' own colours change from volley to volley and are never taken.
class Nearest {
public:
    void use(const formats::Vga6Palette& palette, double hue) {
        const int wanted = static_cast<int>(hue);
        bool same = !table_.empty() && hue_ == wanted;
        hue_ = wanted;
        for (std::size_t i = 0; same && i < palette.size(); ++i) {
            same = beam(i) ||
                   (palette[i].r == palette_[i].r && palette[i].g == palette_[i].g && palette[i].b == palette_[i].b);
        }
        if (!same) {
            palette_ = palette;
            table_.assign(std::size_t{64} * 64 * 64, -1);
        }
    }
    std::uint8_t of(int r, int g, int b) {
        std::int16_t& slot = table_[static_cast<std::size_t>((r * 64 + g) * 64 + b)];
        if (slot < 0) {
            int best = 1 << 30;
            for (std::size_t i = 1; i < 255; ++i) {
                if (beam(i)) {
                    continue;
                }
                const formats::Vga6& c = palette_[i];
                const int dr = c.r - r;
                const int dg = c.g - g;
                const int db = c.b - b;
                const int miss =
                    dr * dr * 3 + dg * dg * 4 + db * db * 2 + hue_ * ((dr - dg) * (dr - dg) + (dg - db) * (dg - db));
                if (miss < best) {
                    best = miss;
                    slot = static_cast<std::int16_t>(i);
                }
            }
        }
        return static_cast<std::uint8_t>(slot);
    }

private:
    static bool beam(std::size_t i) {
        constexpr auto kFirst = static_cast<std::size_t>(kBeamColours);
        return i >= kFirst && i < kFirst + 32;
    }
    formats::Vga6Palette palette_{};
    std::vector<std::int16_t> table_{};
    int hue_ = 0;
};

Nearest& nearest() {
    static Nearest one;
    return one;
}

using Colour = std::array<float, 3>;
using Light = std::vector<Colour>;

// The mean of the square of 2 * radius + 1 pixels round each, twice, so that it has no corners.
void blur(Light& light, int w, int h, int radius) {
    Light line;
    const auto run = [&](std::size_t from, std::size_t step, int count) {
        line.resize(static_cast<std::size_t>(count));
        for (std::size_t i = 0; i < line.size(); ++i) {
            line[i] = light[from + step * i];
        }
        const auto at = [&](int i) -> const Colour& {
            return line[static_cast<std::size_t>(std::clamp(i, 0, count - 1))];
        };
        Colour sum{};
        for (int i = -radius; i <= radius; ++i) {
            for (std::size_t c = 0; c < 3; ++c) {
                sum[c] += at(i)[c];
            }
        }
        const float part = 1.0F / static_cast<float>(2 * radius + 1);
        for (int i = 0; i < count; ++i) {
            for (std::size_t c = 0; c < 3; ++c) {
                light[from + step * static_cast<std::size_t>(i)][c] = std::max(0.0F, sum[c] * part);
                sum[c] += at(i + radius + 1)[c] - at(i - radius)[c];
            }
        }
    };
    for (int pass = 0; pass < 2; ++pass) {
        for (int y = 0; y < h; ++y) {
            run(static_cast<std::size_t>(y) * static_cast<std::size_t>(w), 1, w);
        }
        for (int x = 0; x < w; ++x) {
            run(static_cast<std::size_t>(x), static_cast<std::size_t>(w), h);
        }
    }
}

float light_of(const Colour& c) {
    return 0.2126F * c[0] + 0.7152F * c[1] + 0.0722F * c[2];
}

// ---- what is followed ------------------------------------------------------------------------------------------

constexpr std::size_t kMost = 24;  // pictures of a thing
using Shares = std::array<double, kMost>;

struct Followed {
    SoftThing thing{};
    int frames = 0;
    int diameter = 0;
    Shares shares{};
    std::uint32_t seen = 0;   // when the battle showed it last
    std::uint32_t moved = 0;  // when the shares were worked out last
    bool drawn = false;       // in the picture that is being made
    // A shield knows its end: it goes through its last pictures so that it is gone when the battle has finished with
    // it.
    int left = 0;               // pictures of the battle until then
    std::uint32_t left_at = 0;  // when that number was told first
    std::uint32_t came_at = 0;  // when this volley's first picture was shown
    double pace = 3.3;          // ticks a picture of the battle stays, as seen so far
    double whole = 0;           // ticks from its first picture to its end
    bool leaves = false;
    double place = 0;    // among the last pictures
    double ends_at = 0;  // tick

    [[nodiscard]] const SoftWay& way() const noexcept {
        return thing.kind == SoftThing::Kind::web ? g_ways.web : g_ways.shield;
    }
    [[nodiscard]] double most() const noexcept { return std::accumulate(shares.begin(), shares.end(), 0.0); }

    void leave(double ticks) noexcept {
        constexpr double kLastOfRow = 6;
        if (!leaves) {
            leaves = true;
            place = kLastOfRow;
            ends_at = std::max(access_clock() + ticks, came_at + way().least);
        }
    }
    // Whether it is time to go, by what the battle tells.
    void count_down(const SoftMoment& now) noexcept {
        const std::uint32_t clock = access_clock();
        if (now.left > left) {  // the next volley
            whole = now.left * pace;
            leaves = false;
            left_at = came_at = clock;
        } else if (now.left < left) {
            constexpr double kShortest = 0.5;
            constexpr double kLongest = 10;
            pace = std::clamp(static_cast<double>(clock - left_at) / (left - now.left), kShortest, kLongest);
            left_at = clock;
        }
        left = now.left;
        constexpr int kAfterRow = 7;
        constexpr double kMostOfIt = 0.55;  // of its time
        const double full = (frames - kAfterRow + 1) * way().fade;
        if (left > 0) {
            const double rest = std::max(0.0, left * pace - (clock - left_at));
            if (rest <= std::min(full, whole * kMostOfIt)) {
                leave(rest);
            }
        } else if (!now.under_fire && now.frame >= kAfterRow) {
            leave(full);
        } else {
            leaves = false;
        }
    }
    // Where a shield that goes stands now: between two of its last pictures, in the end nothing.
    [[nodiscard]] Shares last_pictures() {
        const double since = access_clock() - moved;
        place += since * (frames - place) / std::max(ends_at - moved, std::max(since, 1.0));
        Shares aim{};
        const auto first = static_cast<std::size_t>(place);
        const double part = place - std::floor(place);
        if (first < static_cast<std::size_t>(frames)) {
            aim.at(first) = 1 - part;
        }
        if (first + 1 < static_cast<std::size_t>(frames)) {
            aim.at(first + 1) = part;
        }
        return aim;
    }
    void move_on(const Shares& aim) {
        const std::uint32_t now = access_clock();
        const double left_over =
            std::pow(1 - (leaves ? way().ebb : way().follow), std::min<std::uint32_t>(now - moved, 600));
        for (std::size_t i = 0; i < kMost; ++i) {
            shares[i] = aim[i] + (shares[i] - aim[i]) * left_over;
        }
        moved = now;
    }
};
std::vector<Followed>& followed() {
    static std::vector<Followed> all;
    return all;
}

}  // namespace

bool soft_effects() noexcept {
    return access_look().epilepsy;
}

const SoftWays& soft_ways() noexcept {
    return g_ways;
}

void set_soft_ways(const SoftWays& ways) noexcept {
    g_ways = ways;
}

SoftMix::SoftMix(Surface& surface, render::ClipRect area, const SoftWay& way) : surface_(surface), way_(way) {
    const render::ClipRect all = surface.clip().value_or(whole_surface(surface));
    area_ = {std::max({area.x1, all.x1, 0}), std::max({area.y1, all.y1, 0}),
             std::min({area.x2, all.x2, surface.width() - 1}), std::min({area.y2, all.y2, surface.height() - 1})};
    under_ = read();
}

std::vector<std::uint8_t> SoftMix::read() const {
    std::vector<std::uint8_t> out;
    for (std::int32_t y = area_.y1; y <= area_.y2 && area_.x1 <= area_.x2; ++y) {
        const auto row = surface_.pixels().row(y);
        out.insert(out.end(), row.begin() + area_.x1, row.begin() + area_.x2 + 1);
    }
    return out;
}

void SoftMix::write(const std::vector<std::uint8_t>& pixels) {
    const std::ptrdiff_t w = area_.x2 - area_.x1 + 1;
    for (std::int32_t y = area_.y1; y <= area_.y2 && w > 0; ++y) {
        std::copy_n(pixels.begin() + (y - area_.y1) * w, w, surface_.pixels().row(y).begin() + area_.x1);
    }
}

void SoftMix::add(double share, bool row, const std::function<void()>& draw) {
    if (under_.empty()) {
        return;
    }
    draw();
    parts_.push_back({share, row, read()});
    write(under_);
}

void SoftMix::finish() {
    if (under_.empty()) {
        return;
    }
    const formats::Vga6Palette& palette = surface_.palette();
    nearest().use(palette, way_.hue);
    std::array<Colour, 256> light{};
    for (std::size_t i = 0; i < light.size(); ++i) {
        light[i] = {linear_of(palette[i].r), linear_of(palette[i].g), linear_of(palette[i].b)};
    }
    const int w = area_.x2 - area_.x1 + 1;
    const int h = area_.y2 - area_.y1 + 1;
    const std::size_t count = under_.size();
    double total = 0;
    int row = 0;
    for (const Part& p : parts_) {
        total += p.share;
        row += p.row ? 1 : 0;
    }
    const double scale = total > 1 ? 1 / total : 1;
    const auto rest = static_cast<float>(1 - total * scale);
    // The light round each place in every picture of the row, and its mean.
    std::vector<Light> around;
    Light mean;
    const bool evens = row > 1 && way_.even > 0;
    if (evens) {
        mean.assign(count, {});
        for (const Part& p : parts_) {
            if (!p.row) {
                continue;
            }
            Light one(count);
            for (std::size_t i = 0; i < count; ++i) {
                one[i] = light[p.pixels[i]];
            }
            blur(one, w, h, way_.blur);
            for (std::size_t i = 0; i < count; ++i) {
                for (std::size_t c = 0; c < 3; ++c) {
                    mean[i][c] += one[i][c] / static_cast<float>(row);
                }
            }
            around.push_back(std::move(one));
        }
    }
    std::vector<std::uint8_t> out = under_;
    for (std::size_t i = 0; i < count; ++i) {
        const auto same = [&](const Part& p) { return p.pixels[i] == under_[i]; };
        if (std::ranges::all_of(parts_, same)) {
            continue;
        }
        Colour sum{};
        for (std::size_t c = 0; c < 3; ++c) {
            sum[c] = light[under_[i]][c] * rest;
        }
        std::size_t of_row = 0;
        for (const Part& p : parts_) {
            const auto share = static_cast<float>(p.share * scale);
            Colour colour = light[p.pixels[i]];
            if (p.row && evens) {
                const Colour& near_it = around[of_row++][i];
                constexpr float kLeast = 0.004F;
                const auto even = static_cast<float>(way_.even);
                const float gain = std::pow((light_of(mean[i]) + kLeast) / (light_of(near_it) + kLeast), even);
                for (std::size_t c = 0; c < 3; ++c) {
                    colour[c] *= std::clamp(gain, 0.2F, 5.0F);
                }
            }
            for (std::size_t c = 0; c < 3; ++c) {
                sum[c] += std::min(colour[c], 1.0F) * share;
            }
        }
        const auto step = [](float v) { return std::clamp(static_cast<int>(six_of(v) + 0.5F), 0, 63); };
        out[i] = nearest().of(step(sum[0]), step(sum[1]), step(sum[2]));
    }
    write(out);
}

std::vector<double> soft_row(double ticks, int count) {
    std::vector<double> out(static_cast<std::size_t>(std::max(count, 1)), 0.0);
    const double at = std::fmod(access_clock() / std::max(ticks, 1.0), static_cast<double>(out.size()));
    const auto first = static_cast<std::size_t>(at) % out.size();
    const double part = at - std::floor(at);
    const double soft = part * part * (3 - 2 * part);
    out[first] += 1 - soft;
    out[(first + 1) % out.size()] += soft;
    return out;
}

double soft_presence(int slot) {
    struct Web {
        double there = 0;
        std::uint32_t moved = 0;
        bool known = false;
    };
    static std::map<int, Web> webs;
    constexpr std::uint32_t kGone = 30;  // ticks without it: another web, or another battle
    Web& web = webs[slot];
    const std::uint32_t now = access_clock();
    if (!web.known || now - web.moved > kGone) {
        web = {0, now, true};
    }
    web.there = 1 - (1 - web.there) * std::pow(1 - g_ways.web.follow, now - web.moved);
    web.moved = now;
    return web.there;
}

void soft_note(const SoftThing& thing, const SoftMoment& now) {
    auto& all = followed();
    auto it = std::ranges::find(all, thing, &Followed::thing);
    const std::uint32_t clock = access_clock();
    if (it == all.end()) {
        Followed fresh;
        fresh.thing = thing;
        fresh.moved = fresh.left_at = clock;
        all.push_back(fresh);
        it = all.end() - 1;
    }
    it->frames = std::min(now.frames, static_cast<int>(kMost));
    it->diameter = now.diameter;
    it->seen = clock;
    Shares aim{};
    if (thing.kind == SoftThing::Kind::web) {
        // Its last pictures are whole balls of flames with nothing in common: mixed they are one brown. So the first of
        // them stays, until the web round the ship has taken its place.
        constexpr int kWhole = 6;
        const int last = std::max(it->frames - kWhole, 0);
        // Round a ship that burns already they would fill the dark gaps of its web with a brown veil: there only the
        // ball is seen that grows, as long as it covers less than a third.
        constexpr int kSmall = 9;
        if (!now.burning || now.frame <= kSmall) {
            aim.at(static_cast<std::size_t>(std::clamp(now.frame, 0, last))) = 1;
        }
    } else {
        it->count_down(now);
        constexpr int kRowFrom = 4;
        constexpr int kRow = 3;
        if (it->leaves) {
            aim = it->last_pictures();
        } else if (now.under_fire && it->frames >= kRowFrom + kRow) {
            std::ranges::copy(soft_row(g_ways.shield.ticks, kRow), aim.begin() + kRowFrom);
        } else if (now.frame >= 0 && now.frame < it->frames) {
            aim.at(static_cast<std::size_t>(now.frame)) = 1;
        }
    }
    it->move_on(aim);
}

void soft_draw(Surface& surface, const TacticalSetup& setup, bool webs, bool rest,
               const std::function<render::Size(const SoftThing& thing)>& size, const SoftDraw& draw) {
    constexpr double kNothing = 0.01;
    const std::uint32_t now = access_clock();
    for (Followed& f : followed()) {
        if ((f.thing.kind == SoftThing::Kind::web) != webs) {
            continue;
        }
        if (rest && std::exchange(f.drawn, false)) {
            continue;
        }
        f.drawn = !rest;
        if (f.seen != now) {
            if (webs) {
                f.move_on({});
            } else {
                f.leave(0);
                f.left = 0;  // whatever comes next is another volley
                f.move_on(f.last_pictures());
            }
        }
        if (f.most() < kNothing) {
            continue;
        }
        const render::Size of = size(f.thing);
        SoftThing here = f.thing;
        here.at = {f.thing.at.x - setup.view_x * kTacticalCell, f.thing.at.y - setup.view_y * kTacticalCell};
        constexpr int kRoom = 2;
        SoftMix mix(surface, {here.at.x - kRoom, here.at.y - kRoom, here.at.x + of.w + kRoom, here.at.y + of.h + kRoom},
                    f.way());
        const bool in_row = !webs && f.shares[4] + f.shares[5] + f.shares[6] > kNothing;
        for (int k = 0; k < f.frames; ++k) {
            const bool row = in_row && k >= 4 && k <= 6;
            if (const double share = f.shares[static_cast<std::size_t>(k)]; share > 0.004 || row) {
                mix.add(share, row, [&] { draw(here, k, f.diameter); });
            }
        }
        mix.finish();
    }
    std::erase_if(followed(), [now](const Followed& f) { return f.seen != now && f.most() < kNothing; });
}

}  // namespace openmoo2::ui
