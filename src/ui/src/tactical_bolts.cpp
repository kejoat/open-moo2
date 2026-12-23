// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "tactical_bolts.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <utility>

#include "openmoo2/sim/tactical.hpp"

namespace openmoo2::ui {
namespace {

using render::Point;
using Op = TacticalBeamOp;

// One coloured line of a bolt.
// One line of a bolt: its colour run, jumps and tip.
struct Strand {
    int first = 0;    // colour at the tail
    int colours = 0;  // ... and how many it rises to the head
    int chance = 0;
    int jitter = 0;
    int low = 0;
    int high = 0;
    bool pulse = false;
    int frame = 0;
    bool tip = false;
};

// Where the strands of a wide bolt lie beside its middle by direction (16): four near ones, two outer ones; x, y each.
using Offsets = std::array<std::array<std::int8_t, 12>, 16>;
constexpr Offsets kAtHead{{{0, -1, 0, 1, -1, -1, -1, 1, -1, -2, -1, 2},
                           {-1, -1, 0, 1, -1, 0, -1, 1, -2, -1, -1, 2},
                           {-1, 0, 1, 0, -1, 0, 0, 1, 1, 1, -1, -1},
                           {-1, 0, 1, 1, -1, 1, 0, 1, -2, 1, 1, 2},
                           {-1, 0, 0, 1, -1, 1, 1, 1, -2, 1, 2, 1},
                           {1, 0, -1, 1, 1, 1, 0, 1, 2, 1, -1, 2},
                           {1, 0, -1, 0, 1, 0, 0, 1, -1, 1, 1, -1},
                           {1, -1, 0, 1, 1, 0, 1, 1, 2, -1, 1, 2},
                           {0, -1, 0, 1, 1, -1, 1, 1, 1, -2, 1, 2},
                           {1, 1, 0, -1, 1, 0, 1, -1, 2, 1, 1, -2},
                           {1, 0, -1, 0, 1, 0, 0, -1, -1, -1, 1, 1},
                           {1, 0, -1, -1, 1, -1, 0, -1, 2, -1, -1, -2},
                           {1, 0, -1, -1, -1, -1, 1, -1, 2, -1, -1, -2},
                           {-1, 0, 1, -1, -1, -1, 0, -1, -2, -1, 1, -2},
                           {-1, 0, 1, 0, -1, 0, 0, -1, 1, -1, -1, 1},
                           {-1, 1, 0, -1, -1, 0, -1, -1, -2, 1, -1, -2}}};
constexpr Offsets kAtTail{{{0, 1, 0, -1, 1, -1, 1, 1, 1, 2, 1, -2},
                           {0, -1, 1, 1, 1, 0, 1, -1, 1, -2, 2, 1},
                           {-1, 0, 1, 0, 1, 0, 0, -1, 1, 1, -1, -1},
                           {-1, -1, 1, 0, 1, -1, 0, -1, -1, -2, 2, -1},
                           {-1, -1, 1, 0, -1, -1, 1, -1, -1, -2, 2, -1},
                           {1, -1, -1, 0, -1, -1, 0, -1, 1, -2, -2, -1},
                           {1, 0, -1, 0, -1, 0, 0, -1, -1, 1, 1, -1},
                           {0, -1, -1, 1, -1, 0, -1, -1, -1, -2, -2, 1},
                           {0, 1, 0, -1, -1, -1, -1, 1, -1, 2, -1, -2},
                           {0, 1, -1, -1, -1, 0, -1, 1, -1, 2, -2, -1},
                           {1, 0, -1, 0, -1, 0, 0, 1, -1, -1, 1, 1},
                           {1, 1, -1, 0, -1, 1, 0, 1, 1, 2, -2, 1},
                           {0, 1, -1, 0, -1, 1, 1, 1, 2, 1, -2, 1},
                           {-1, 1, 1, 0, 1, 1, 0, 1, -1, 2, 2, 1},
                           {-1, 0, 1, 0, 1, 0, 0, 1, 1, -1, -1, 1},
                           {0, 1, 1, -1, 1, 0, 1, 1, 1, 2, 2, -1}}};

// One pixel of the plan.
void add_dot(BeamOps& ops, Point at, int colour) {
    Op op;
    op.kind = Op::Kind::dot;
    op.at = at;
    op.colours = {static_cast<std::uint8_t>(colour)};
    ops.push_back(std::move(op));
}

// The colours rise from the tail to the head with random jumps; the bytes wrap as in the original.
void add_strand(BeamOps& ops, sim::Rng& rng, Point a, Point b, const Strand& s) {
    const std::uint32_t seed = rng.seed();  // every strand of a bolt flickers alike
    const int length = std::max(std::abs(b.x - a.x), std::abs(b.y - a.y));
    const int n = length + 1;
    const int count = length + 3;
    std::vector<std::uint8_t> c(static_cast<std::size_t>(count) + 1, 0);
    const auto put = [&c](int k, int v) {
        if (k >= 0 && k < static_cast<int>(c.size())) {
            c[static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(v & 0xFF);
        }
    };
    const auto get = [&c](int k) {
        return k >= 0 && k < static_cast<int>(c.size()) ? static_cast<int>(c[static_cast<std::size_t>(k)]) : 0;
    };
    const auto rnd = [&rng](int k) { return static_cast<int>(rng.rnd(static_cast<std::uint32_t>(k))); };
    const bool upwards = b.y < a.y;  // the line is drawn from its upper end
    const int step = (s.colours << 16) / n;
    int at = 32000 / n;
    int jump = 0;
    for (int k = 0; k <= n; ++k) {
        put(1 + (upwards ? n - k : k), s.first + (at >> 16) + jump);
        at += step;
        jump = rnd(100) < s.chance ? rnd(2 * s.jitter + 1) - s.jitter : 0;
    }
    put(upwards ? 1 + length : 0, s.first);
    put(upwards ? 0 : 1 + length, s.first + s.colours - 1);
    if (s.pulse) {
        for (int k = s.frame % 8; k < count; k += 8) {
            put(k, get(k) + 3);
        }
    }
    for (int k = 0; k < count; ++k) {
        put(k, std::clamp(get(k), s.low, s.high));
    }
    constexpr int kTip = 6;
    if (s.tip && (upwards || n >= kTip)) {
        for (int k = 0; k < kTip; ++k) {
            const int i = upwards ? 1 + k : n - 1 - k;
            put(i, get(i) + 3);
        }
    }
    for (int k = 0; k < count; ++k) {
        put(k, std::min(get(k), s.first + s.colours));
    }
    rng.set_seed(seed);
    Op op;
    op.kind = Op::Kind::line;
    op.at = a;
    op.to = b;
    op.colours = std::move(c);
    ops.push_back(std::move(op));
}

// The strand of one part of a bolt, and the bolt's middle line.
Strand strand_of(const Bolt& t, Bolt::Part part, int jitter, bool tip) {
    return {t.base + part.from,
            part.to - part.from,
            t.chance,
            jitter,
            t.base,
            t.base + t.colours - 1,
            t.pulse,
            t.frame,
            tip};
}

Strand core_of(const Bolt& t) {
    Strand core = strand_of(t, t.core, t.jitter, t.tip);
    if (!t.rising) {
        core.first += core.colours * 3 / 4;
        core.colours = 0;
    }
    return core;
}

}  // namespace

// See the header: ramp to the body colour, across to the core, brighter at the end.
std::array<formats::Vga6, 16> mixed_colours(const BeamMix& m) {
    constexpr std::array<int, 7> kRamp{7, 25, 35, 45, 55, 70, 89};
    constexpr std::array<std::array<int, 4>, 3> kCross{{{80, 60, 40, 20}, {90, 80, 60, 40}, {95, 85, 70, 50}}};
    constexpr std::array<std::array<int, 3>, 3> kBright{{{110, 125, 155}, {115, 140, 200}, {150, 200, 300}}};
    constexpr int kFull = 255;
    const auto strength = static_cast<std::size_t>(std::clamp(m.strength, 0, 2));
    const auto part = [&](std::size_t axis, std::size_t k) {
        const int a = m.body.at(axis);
        const int b = m.core.at(axis);
        int v = 0;
        if (k < kRamp.size()) {
            v = a * kRamp.at(k) / 100;
        } else if (k == 7) {
            v = a;
        } else if (k < 12) {
            const int cross = kCross.at(strength).at(k - 8);
            v = std::min(kFull, (a * cross * (115 + 15 * static_cast<int>(k - 8)) / 100 + b * (100 - cross)) / 100);
        } else if (k == 12) {
            v = b;
        } else {
            v = std::min(kFull, b * kBright.at(strength).at(k - 13) / 100);
        }
        return static_cast<std::uint8_t>(v / 4);
    };
    std::array<formats::Vga6, 16> out{};
    for (std::size_t k = 0; k < out.size(); ++k) {
        out.at(k) = {part(0, k), part(1, k), part(2, k)};
    }
    return out;
}

// A thin bolt: stars at the ends, a strand on each side and the core.
void add_bolt(BeamOps& ops, sim::Rng& rng, Point a, Point b, const Bolt& t) {
    if (t.dots) {
        int near = t.base + 1;
        int far = t.base;
        if (t.tip) {  // the original compares the count of the colours with the colours themselves
            near = std::min(t.colours, t.base + 4);
            far = std::min(t.colours, t.base + 1);
        }
        const auto star = [&](Point p) {
            add_dot(ops, p, t.base + t.core.to);
            for (const Point d : {Point{0, -1}, Point{0, 1}, Point{-1, 0}, Point{1, 0}}) {
                add_dot(ops, {p.x + d.x, p.y + d.y}, near);
            }
            for (const Point d : {Point{-1, -1}, Point{-1, 1}, Point{1, -1}, Point{1, 1}}) {
                add_dot(ops, {p.x + d.x, p.y + d.y}, far);
            }
        };
        star(b);
        if (!t.rising) {
            star(a);
        }
    }
    const Point aside = std::abs(b.x - a.x) > std::abs(b.y - a.y) ? Point{0, 1} : Point{1, 0};
    Strand beside = strand_of(t, t.beside, t.jitter / 2, false);
    beside.colours += t.tip ? 3 : 0;
    for (const int side : {-1, 1}) {
        const Point d{aside.x * side, aside.y * side};
        add_strand(ops, rng, {a.x + d.x, a.y + d.y}, {b.x + d.x, b.y + d.y}, beside);
    }
    add_strand(ops, rng, a, b, core_of(t));
}

// A wide bolt: four strands beside the core and two outside, offset by the direction.
void add_wide_bolt(BeamOps& ops, sim::Rng& rng, Point a, Point b, const Bolt& t) {
    const int angle = sim::TacticalBattle::angle(b.x - a.x, b.y - a.y);
    const auto way = static_cast<std::size_t>(std::clamp((360 - angle + 11) % 360 * 2 / 45, 0, 15));
    const auto add = [&](std::size_t k, const Strand& s) {
        const auto at = [&](const Offsets& o, Point p) {
            return Point{p.x + o.at(way).at(2 * k), p.y + o.at(way).at(2 * k + 1)};
        };
        add_strand(ops, rng, t.from_point ? a : at(kAtTail, a), at(kAtHead, b), s);
    };
    const Strand outside = strand_of(t, t.outside, t.jitter / 2, false);
    const Strand beside = strand_of(t, t.beside, t.jitter / 2, t.tip);
    add(4, outside);
    add(5, outside);
    for (std::size_t k = 0; k < 4; ++k) {
        add(k, beside);
    }
    add_strand(ops, rng, a, b, core_of(t));
}

// A beam with mixed colours in one of the four styles.
void add_mixed_beam(BeamOps& ops, sim::Rng& rng, const BeamWay& way, const BeamMix& mix, int frame, int base) {
    if (way.tail == way.head) {
        return;
    }
    Point a = way.tail;
    Point b = way.head;
    Bolt t;
    t.base = base;
    t.colours = 12;
    t.frame = frame;
    const int odd = frame % 2;
    switch (mix.style) {
        case 0:
            if (frame == 0) {
                std::swap(a, b);
            }
            t.chance = 30;
            t.jitter = 3;
            t.tip = true;
            t.core = {frame == 1 ? 6 : 3, frame < 2 ? 10 : 12};
            t.beside = {0, 4};
            add_bolt(ops, rng, a, b, t);
            break;
        case 1:
            t.chance = 50;
            t.jitter = 3;
            t.tip = mix.length > 9;
            t.core = {3, 12};
            t.beside = {1, 2 * mix.width + 7};
            t.outside = {0, 2};
            add_wide_bolt(ops, rng, a, b, t);
            break;
        case 2:
            t.chance = 100;
            t.jitter = 4;
            t.frame = frame * 4;
            t.rising = false;
            t.pulse = true;
            t.core = {8 / (odd + 1), 12 / (odd + 1)};
            t.beside = {0, 4 / (odd + 1)};
            // The end shakes; the original draws the random number of the row first.
            b.y = way.to.y + static_cast<int>(rng.rnd(5)) - 3;
            b.x = way.to.x + static_cast<int>(rng.rnd(5)) - 3;
            add_bolt(ops, rng, way.from, b, t);
            break;
        default:
            t.colours = 16;
            t.chance = 100;
            t.jitter = 3;
            t.frame = frame * 2;
            t.from_point = false;
            t.rising = false;
            t.pulse = true;
            t.core = {21 / (odd + 2), 21 / (odd + 2)};
            t.beside = {5 / (2 * odd + 1) + 1, 5 / (2 * odd + 1) + 1};
            t.outside = {2 / (odd + 1), 2 / (odd + 1)};
            add_wide_bolt(ops, rng, way.from, way.to, t);
            break;
    }
}

}  // namespace openmoo2::ui
