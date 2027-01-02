// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "hologram.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <utility>

namespace openmoo2::ui {
namespace {

constexpr double kDark = 7;        // the light of the colour the effect mixes in
constexpr double kUntouched = .8;  // a row that keeps this share of its light can lend it to others

std::size_t place(const Dots& dots, std::int32_t x, std::int32_t y) {
    return static_cast<std::size_t>(y) * static_cast<std::size_t>(dots.size.w) + static_cast<std::size_t>(x);
}

// Light in even steps for the eye; what is as dark as the effect's own colour is all the same.
double tone(double light) {
    return std::log1p(std::max(light - 6, 0.0) / 6);
}

// By how much row `y` is brighter than the one above it, as a logarithm: the middle value, in which bright dots count
// more.
double step_to_row(const Dots& dots, std::int32_t y, std::vector<std::pair<double, double>>& room) {
    room.clear();
    double all = 0;
    for (std::int32_t x = 0; x < dots.size.w; ++x) {
        const std::size_t here = place(dots, x, y);
        const std::size_t above = place(dots, x, y - 1);
        if (dots.solid[here] == 0 || dots.solid[above] == 0) {
            continue;
        }
        const double a = std::max(dots.colour[above].light() - kDark, 0.0);
        const double b = std::max(dots.colour[here].light() - kDark, 0.0);
        if (a + b > 5) {  // two dark dots say nothing
            room.emplace_back(std::log((b + 1) / (a + 1)), a + b);
            all += a + b;
        }
    }
    constexpr std::size_t kFewest = 3;  // a mast is thin
    if (room.size() < kFewest) {
        return 0;
    }
    std::ranges::sort(room);
    double passed = 0;
    for (const auto& [step, weight] : room) {
        passed += weight;
        if (passed * 2 >= all) {
            return step;
        }
    }
    return 0;
}

// The share of its light each row still has, 1 = all.
std::vector<double> shares_of_rows(const Dots& dots, const std::vector<double>& own) {
    std::vector<double> dip = dips_of_rows(dots);
    const std::size_t rows = dip.size();
    for (std::size_t y = 0; y < rows && y < own.size(); ++y) {
        dip[y] -= own[y];
    }
    constexpr double kSeen = -.05;
    std::vector<double> out(rows, 1);
    for (std::size_t y = 0; y < rows; ++y) {
        bool again = false;
        for (const std::size_t far : {std::size_t{3}, std::size_t{4}}) {
            again = again || (y >= far && dip[y - far] < kSeen) || (y + far < rows && dip[y + far] < kSeen);
        }
        if (again && dip[y] < kSeen) {
            out[y] = std::exp(dip[y]);
        }
    }
    return out;
}

// The nearest row within three that has its light, going up or down.
std::optional<std::int32_t> bright_row(const std::vector<double>& shares, std::int32_t y, std::int32_t way) {
    for (std::int32_t k = 1; k <= 3; ++k) {
        const std::int32_t at = y + way * k;
        if (at < 0 || at >= static_cast<std::int32_t>(shares.size())) {
            return std::nullopt;
        }
        if (shares[static_cast<std::size_t>(at)] > kUntouched) {
            return at;
        }
    }
    return std::nullopt;
}

// The colour at (x, y) as the rows `up` and `down` have it, along the slanting line on which these two agree best.
std::optional<DotColour> between_rows(const Dots& dots, std::int32_t x, std::int32_t y, std::int32_t up,
                                      std::int32_t down) {
    std::optional<DotColour> out;
    double least = 0;
    const double way = static_cast<double>(y - up) / (down - up);
    for (const std::int32_t slant : {0, -1, 1, -2, 2}) {
        if (x - std::abs(slant) < 0 || x + std::abs(slant) >= dots.size.w) {
            continue;
        }
        const std::size_t above = place(dots, x + slant, up);
        const std::size_t below = place(dots, x - slant, down);
        if (dots.solid[above] == 0 || dots.solid[below] == 0) {
            continue;
        }
        const DotColour& a = dots.colour[above];
        const DotColour& b = dots.colour[below];
        const double far = std::abs(a.r - b.r) + std::abs(a.g - b.g) + std::abs(a.b - b.b) + 3.0 * std::abs(slant);
        if (!out || far < least) {
            least = far;
            out = DotColour{a.r + (b.r - a.r) * way, a.g + (b.g - a.g) * way, a.b + (b.b - a.b) * way};
        }
    }
    return out;
}

// `of` with another light. The small sum keeps nearly black dots from getting a strong colour.
DotColour with_light(const DotColour& of, double light) {
    constexpr double kCalm = 2;
    const double by = (light + kCalm) / (of.light() + kCalm);
    const auto part = [by](double v) { return std::clamp((v + kCalm) * by - kCalm, 0.0, 63.0); };
    return {part(of.r), part(of.g), part(of.b)};
}

// exp(-v) for 0 <= v < 4 from a table: it is asked a million times for a picture.
constexpr float kFarthest = 4;
constexpr std::size_t kSteps = 256;
float falling(float v) {
    static const std::array<float, kSteps + 1> kTable = [] {
        std::array<float, kSteps + 1> out{};
        for (std::size_t i = 0; i < out.size(); ++i) {
            out.at(i) = std::exp(-(static_cast<float>(i) + .5F) * kFarthest / static_cast<float>(kSteps));
        }
        return out;
    }();
    return kTable[static_cast<std::size_t>(v * (static_cast<float>(kSteps) / kFarthest))];
}

// The frame with an empty margin, so that no neighbour has to be looked for outside it.
constexpr std::int32_t kReach = 3;            // how far a dot looks for others like it
constexpr std::int32_t kMargin = kReach + 1;  // and the dots round that one
struct Field {
    std::size_t across = 0;
    std::size_t down = 0;
    std::vector<float> tones{};
    std::vector<float> solid{};   // 1 or 0
    std::vector<float> narrow{};  // 1 / (2 x 9 x width x width) of the dot's own measure of "alike"
    std::vector<float> r{}, g{}, b{};
};

// What a dot has gathered: light from those that are much alike, colour from more.
struct Gathered {
    float light = 0, light_weight = 0;
    float r = 0, g = 0, b = 0, weight = 0;
};

Field field_of(const Dots& dots, double noise) {
    Field out;
    out.across = static_cast<std::size_t>(dots.size.w + 2 * kMargin);
    out.down = static_cast<std::size_t>(dots.size.h + 2 * kMargin);
    const std::size_t all = out.across * out.down;
    for (std::vector<float>* part : {&out.tones, &out.solid, &out.narrow, &out.r, &out.g, &out.b}) {
        part->assign(all, 0);
    }
    double sum = 0;
    double count = 0;
    for (std::int32_t y = 0; y < dots.size.h; ++y) {
        for (std::int32_t x = 0; x < dots.size.w; ++x) {
            const std::size_t from = place(dots, x, y);
            if (dots.solid[from] == 0) {
                continue;
            }
            const std::size_t to =
                static_cast<std::size_t>(y + kMargin) * out.across + static_cast<std::size_t>(x + kMargin);
            const DotColour& c = dots.colour[from];
            out.tones[to] = static_cast<float>(tone(c.light()));
            out.solid[to] = 1;
            out.r[to] = static_cast<float>(c.r);
            out.g[to] = static_cast<float>(c.g);
            out.b[to] = static_cast<float>(c.b);
            sum += out.tones[to];
            count += 1;
        }
    }
    // The noise grows with the light, so bright places may differ more and still be alike.
    constexpr double kWide = 1.7;
    const double mean = count > 0 ? std::max(sum / count, .05) : 1;
    for (std::size_t i = out.across; i + out.across < all; ++i) {
        if (out.solid[i] > 0) {
            float near = 0;
            float known = 0;
            for (const std::size_t row : {i - out.across, i, i + out.across}) {
                near += out.tones[row - 1] + out.tones[row] + out.tones[row + 1];
                known += out.solid[row - 1] + out.solid[row] + out.solid[row + 1];
            }
            const double wide = kWide * noise * std::clamp(static_cast<double>(near / known) / mean, .7, 2.2);
            out.narrow[i] = static_cast<float>(1 / (18 * wide * wide));
        }
    }
    return out;
}

// Dot `to` takes from dot `from`; `apart` = how much the surroundings of the two differ, `step` = the dots themselves.
void take(const Field& field, std::vector<Gathered>& out, std::size_t to, std::size_t from, float apart, float step) {
    const float far = apart * field.narrow[to];
    constexpr float kColour = 1.0F / 9;  // colour is taken from dots that differ three times as much
    const float soft = far * kColour;
    // A dot three widths off is another thing, whatever stands round it: step^2 > 9 width^2.
    const float alone = step * step * field.narrow[to] * 2;
    if (soft >= kFarthest || alone * kColour >= 1) {
        return;
    }
    Gathered& sum = out[to];
    const float weight = falling(soft);
    sum.r += field.r[from] * weight;
    sum.g += field.g[from] * weight;
    sum.b += field.b[from] * weight;
    sum.weight += weight;
    if (far < kFarthest && alone < 1) {
        const float sharp = falling(far);
        sum.light += (field.r[from] + field.g[from] + field.b[from]) * sharp;
        sum.light_weight += sharp;
    }
}

}  // namespace

std::vector<double> dips_of_rows(const Dots& dots) {
    const auto rows = static_cast<std::size_t>(std::max(dots.size.h, 0));
    std::vector<double> level(rows);
    std::vector<std::pair<double, double>> room;
    for (std::size_t y = 1; y < rows; ++y) {
        level[y] = level[y - 1] + step_to_row(dots, static_cast<std::int32_t>(y), room);
    }
    // One or two dark rows between brighter ones are a dip under the line that joins those.
    const auto around = [rows](const std::vector<double>& of, std::size_t y, const auto& pick) {
        const double before = y > 0 ? of[y - 1] : of[y];
        return pick(pick(before, of[y]), y + 1 < rows ? of[y + 1] : of[y]);
    };
    std::vector<double> high(rows);
    for (std::size_t y = 0; y < rows; ++y) {
        high[y] = around(level, y, [](double a, double b) { return std::max(a, b); });
    }
    std::vector<double> dip(rows);
    for (std::size_t y = 0; y < rows; ++y) {
        dip[y] = level[y] - around(high, y, [](double a, double b) { return std::min(a, b); });
    }
    return dip;
}

void lift_rows(Dots& dots, const std::vector<double>& own) {
    if (dots.size.w <= 0 || dots.size.h <= 0) {
        return;
    }
    const std::vector<double> shares = shares_of_rows(dots, own);
    const Dots before = dots;
    for (std::int32_t y = 0; y < dots.size.h; ++y) {
        const double share = shares[static_cast<std::size_t>(y)];
        if (share >= 1) {
            continue;
        }
        const auto up = bright_row(shares, y, -1);
        const auto down = bright_row(shares, y, 1);
        // The less a row has left, the coarser its steps of light: then the rows beside it know more.
        const double known = std::min(1.0, share / .6 * (share / .6));
        const double seam = static_cast<std::size_t>(y) < own.size() ? std::exp(own[static_cast<std::size_t>(y)]) : 1;
        for (std::int32_t x = 0; x < dots.size.w; ++x) {
            const std::size_t at = place(dots, x, y);
            if (before.solid[at] == 0) {
                continue;
            }
            const DotColour& now = before.colour[at];
            const double light = now.light();
            const double lifted = light > kDark ? kDark + (light - kDark) / std::max(share, .3) : light;
            const auto beside = up && down ? between_rows(before, x, y, *up, *down) : std::nullopt;
            if (!beside) {
                dots.colour[at] = with_light(now, lifted);
                continue;
            }
            // The colour of a dark row is mostly that of the effect, so it comes from the rows beside it.
            const double near = beside->light();
            const double here = near > kDark ? kDark + (near - kDark) * seam : near;
            dots.colour[at] = with_light(*beside, lifted * known + here * (1 - known));
        }
    }
}

double roughness(const Dots& dots) {
    double sum = 0;
    double count = 0;
    for (std::int32_t y = 0; y < dots.size.h; ++y) {
        for (std::int32_t x = 1; x + 1 < dots.size.w; ++x) {
            const std::size_t at = place(dots, x, y);
            if (dots.solid[at - 1] != 0 && dots.solid[at] != 0 && dots.solid[at + 1] != 0) {
                sum += std::abs(tone(dots.colour[at].light()) -
                                (tone(dots.colour[at - 1].light()) + tone(dots.colour[at + 1].light())) / 2);
                count += 1;
            }
        }
    }
    return count > 0 ? sum / count : 0;
}

void smooth_noise(Dots& dots, double noise) {
    if (dots.size.w <= 0 || dots.size.h <= 0 || noise <= 0) {
        return;
    }
    const Field field = field_of(dots, noise);
    const std::size_t all = field.tones.size();
    std::vector<Gathered> gathered(all);
    for (std::size_t i = 0; i < all; ++i) {
        if (field.solid[i] > 0) {
            take(field, gathered, i, i, 0, 0);
        }
    }
    // Every pair of dots once, both ways. First how much the two dots differ, then the same summed up over the three by
    // three dots round them: along the rows, then down.
    std::vector<float> apart(all);
    std::vector<float> rows(all);
    for (std::int32_t down = 0; down <= kReach; ++down) {
        for (std::int32_t right = down == 0 ? 1 : -kReach; right <= kReach; ++right) {
            const std::size_t off = static_cast<std::size_t>(down * static_cast<std::int32_t>(field.across) + right);
            const std::size_t end = all - off;
            std::ranges::fill(apart, 0.0F);
            for (std::size_t i = 0; i < end; ++i) {
                const float step = field.tones[i] - field.tones[i + off];
                apart[i] = step * step * field.solid[i] * field.solid[i + off];
            }
            for (std::size_t i = 1; i + 1 < all; ++i) {
                rows[i] = apart[i - 1] + apart[i] + apart[i + 1];
            }
            for (std::size_t i = field.across; i + field.across < all && i < end; ++i) {
                if (field.solid[i] > 0 && field.solid[i + off] > 0) {
                    const float sum = rows[i - field.across] + rows[i] + rows[i + field.across];
                    const float step = field.tones[i] - field.tones[i + off];
                    take(field, gathered, i, i + off, sum, step);
                    take(field, gathered, i + off, i, sum, step);
                }
            }
        }
    }
    constexpr double kTexture = .35;  // what stays of the difference to the mean: without it a flat plate is a smear
    for (std::int32_t y = 0; y < dots.size.h; ++y) {
        for (std::int32_t x = 0; x < dots.size.w; ++x) {
            const std::size_t at = place(dots, x, y);
            if (dots.solid[at] == 0) {
                continue;
            }
            const Gathered& sum =
                gathered[static_cast<std::size_t>(y + kMargin) * field.across + static_cast<std::size_t>(x + kMargin)];
            const double even = static_cast<double>(sum.light / sum.light_weight) / 3;
            const double light = even + (dots.colour[at].light() - even) * kTexture;
            dots.colour[at] = with_light({.r = static_cast<double>(sum.r / sum.weight),
                                          .g = static_cast<double>(sum.g / sum.weight),
                                          .b = static_cast<double>(sum.b / sum.weight)},
                                         light);
        }
    }
}

}  // namespace openmoo2::ui
