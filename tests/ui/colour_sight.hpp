// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// How far apart two colours are for a colour-blind eye (#297, #463), as original/tools/colour_sight.py: the simulation
// of Machado, Oliveira and Fernandes (2009) at full severity on linear light (total blindness: the luminance of
// BT.709), then a distance in CIELAB: `distance` = CIE76 (under about 10 easily confused, above 40 far apart),
// `distance_2000` = CIEDE2000 (under 10 easily confused, above 20 far apart).
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>

#include "openmoo2/formats/picture.hpp"

namespace openmoo2::test {

using Triple = std::array<double, 3>;

// A six-bit palette channel, or one from 0 to 1, in linear light.
inline double linear_part(double v) {
    return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
}
inline Triple linear(const formats::Vga6& c) {
    return {linear_part(c.r / 63.0), linear_part(c.g / 63.0), linear_part(c.b / 63.0)};
}

// The kinds of colour vision checked.
enum class Eye { normal, protan, deutan, tritan, mono };
inline constexpr std::array kColourEyes{Eye::normal, Eye::protan, Eye::deutan, Eye::tritan};

// Linear light as that eye sees it (simulated).
inline Triple seen(const Triple& in, Eye eye) {
    std::array<Triple, 3> m{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
    if (eye == Eye::protan) {
        m = {{{0.152286, 1.052583, -0.204868}, {0.114503, 0.786281, 0.099216}, {-0.003882, -0.048116, 1.051998}}};
    } else if (eye == Eye::deutan) {
        m = {{{0.367322, 0.860646, -0.227968}, {0.280085, 0.672501, 0.047413}, {-0.011820, 0.042940, 0.968881}}};
    } else if (eye == Eye::tritan) {
        m = {{{1.255528, -0.076749, -0.178779}, {-0.078411, 0.930809, 0.147602}, {0.004733, 0.691367, 0.303900}}};
    } else if (eye == Eye::mono) {
        m.fill({0.2126, 0.7152, 0.0722});
    }
    Triple out{};
    for (std::size_t i = 0; i < 3; ++i) {
        out[i] = std::clamp(m[i][0] * in[0] + m[i][1] * in[1] + m[i][2] * in[2], 0.0, 1.0);
    }
    return out;
}

// Linear RGB to CIE L*a*b*.
inline Triple lab(const Triple& rgb) {
    const double x = (0.4124 * rgb[0] + 0.3576 * rgb[1] + 0.1805 * rgb[2]) / 0.95047;
    const double y = 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2];
    const double z = (0.0193 * rgb[0] + 0.1192 * rgb[1] + 0.9505 * rgb[2]) / 1.08883;
    const auto f = [](double t) { return t > 0.008856 ? std::cbrt(t) : 7.787 * t + 16.0 / 116.0; };
    return {116.0 * f(y) - 16.0, 500.0 * (f(x) - f(y)), 200.0 * (f(y) - f(z))};
}

// How far apart two palette colours look to that eye (CIE76).
inline double distance(const formats::Vga6& a, const formats::Vga6& b, Eye eye) {
    const Triple p = lab(seen(linear(a), eye));
    const Triple q = lab(seen(linear(b), eye));
    return std::hypot(p[0] - q[0], p[1] - q[1], p[2] - q[2]);
}

// The same for linear light, by CIEDE2000 (CIE 142-2001).
inline double distance_2000(const Triple& a, const Triple& b, Eye eye) {
    constexpr double kTurn = 2 * std::numbers::pi;
    const Triple p = lab(seen(a, eye));
    const Triple q = lab(seen(b, eye));
    const auto power7 = [](double c) { return std::sqrt(std::pow(c, 7) / (std::pow(c, 7) + std::pow(25.0, 7))); };
    const double g = 0.5 * (1 - power7((std::hypot(p[1], p[2]) + std::hypot(q[1], q[2])) / 2));
    const double a1 = p[1] * (1 + g), a2 = q[1] * (1 + g);
    const double c1 = std::hypot(a1, p[2]), c2 = std::hypot(a2, q[2]);
    const auto hue = [](double y, double x) {
        const double h = x == 0 && y == 0 ? 0 : std::atan2(y, x);
        return h < 0 ? h + kTurn : h;
    };
    const double h1 = hue(p[2], a1), h2 = hue(q[2], a2);
    double dh = 0, middle_h = h1 + h2;
    if (c1 * c2 != 0) {
        dh = h2 - h1;
        if (std::abs(dh) > kTurn / 2) {
            dh += dh > 0 ? -kTurn : kTurn;
            middle_h += middle_h < kTurn ? kTurn : -kTurn;
        }
        middle_h /= 2;
    }
    const double dl = q[0] - p[0], dc = c2 - c1, dhue = 2 * std::sqrt(c1 * c2) * std::sin(dh / 2);
    const double l = (p[0] + q[0]) / 2, c = (c1 + c2) / 2;
    const auto degrees = [](double d) { return d * std::numbers::pi / 180; };
    const double t = 1 - 0.17 * std::cos(middle_h - degrees(30)) + 0.24 * std::cos(2 * middle_h) +
                     0.32 * std::cos(3 * middle_h + degrees(6)) - 0.20 * std::cos(4 * middle_h - degrees(63));
    const double sl = 1 + 0.015 * (l - 50) * (l - 50) / std::sqrt(20 + (l - 50) * (l - 50));
    const double sc = 1 + 0.045 * c, sh = 1 + 0.015 * c * t;
    const double bend = (middle_h - degrees(275)) / degrees(25);
    const double rt = -std::sin(degrees(60) * std::exp(-bend * bend)) * 2 * power7(c);
    return std::sqrt(dl / sl * dl / sl + dc / sc * dc / sc + dhue / sh * dhue / sh + rt * dc / sc * dhue / sh);
}

}  // namespace openmoo2::test
