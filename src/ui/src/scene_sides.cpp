// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The painted rooms carried on beside the painting. Council and audience are round halls: camera and wall were measured
// in the painting, and a pixel outside shows the wall one bay further in. The studio's walls are carried on along their
// rails. The invaders' grown walls are laid from pieces of the painting, joined where they differ least.
// Every scene is described for its left side; the right side is the left one of the painting turned round.
#include "openmoo2/ui/scene_sides.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <random>
#include <span>
#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::ui {
namespace {

constexpr int kColumns = 640, kRows = 480;

struct Colour {
    double r = 0, g = 0, b = 0;
};
Colour operator+(Colour a, Colour b) noexcept {
    return {a.r + b.r, a.g + b.g, a.b + b.b};
}
Colour operator*(Colour a, double k) noexcept {
    return {a.r * k, a.g * k, a.b * k};
}
double grey(Colour c) noexcept {
    return .3 * c.r + .59 * c.g + .11 * c.b;
}
double distance(Colour a, Colour b) noexcept {
    return std::abs(a.r - b.r) + std::abs(a.g - b.g) + std::abs(a.b - b.b);
}

// 0 to 1 without a corner at either end.
double ease(double t) noexcept {
    t = std::clamp(t, 0., 1.);
    return t * t * (3 - 2 * t);
}

// The painting in colours, columns counted from its left or (turned) from its right edge.
class Painting {
public:
    Painting(const render::Framebuffer8& picture, const formats::Palette& palette, bool turned)
        : pixels_(static_cast<std::size_t>(kColumns) * kRows) {
        for (int y = 0; y < kRows; ++y) {
            for (int x = 0; x < kColumns; ++x) {
                const formats::Rgb c = palette.colors[picture.at({turned ? kColumns - 1 - x : x, y})];
                pixels_[index(x, y)] = {static_cast<double>(c.r), static_cast<double>(c.g), static_cast<double>(c.b)};
            }
        }
    }
    // The colour at a pixel, the nearest one outside.
    [[nodiscard]] Colour at(int x, int y) const {
        return pixels_[index(std::clamp(x, 0, kColumns - 1), std::clamp(y, 0, kRows - 1))];
    }
    // The colour between pixels: a cubic curve, which keeps enlarged pieces sharp.
    [[nodiscard]] Colour between(double x, double y) const {
        const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
        const auto weights = [](double t) {
            return std::array<double, 4>{((-t + 2) * t - 1) * t / 2, ((3 * t - 5) * t * t + 2) / 2,
                                         ((-3 * t + 4) * t + 1) * t / 2, (t - 1) * t * t / 2};
        };
        const auto wx = weights(x - ix), wy = weights(y - iy);
        Colour sum;
        for (std::size_t j = 0; j < 4; ++j) {
            for (std::size_t i = 0; i < 4; ++i) {
                sum = sum + at(ix - 1 + static_cast<int>(i), iy - 1 + static_cast<int>(j)) * (wx[i] * wy[j]);
            }
        }
        return {std::max(0., sum.r), std::max(0., sum.g), std::max(0., sum.b)};
    }

private:
    static std::size_t index(int x, int y) noexcept {
        return static_cast<std::size_t>(y) * kColumns + static_cast<std::size_t>(x);
    }
    std::vector<Colour> pixels_;
};

// The place a pixel's colour comes from.
struct Place {
    double x = 0, y = 0;
    double x2 = 0, y2 = 0, share = 0;  // a second place mixed in
    double shade = 1;
};
using Way = std::function<Place(double, double)>;  // from a pixel (x < 0: beside the painting) to its place

Colour colour_of(const Painting& p, const Place& t) {
    Colour c = p.between(std::clamp(t.x, 0., kColumns - 1.), std::clamp(t.y, 0., kRows - 1.));
    if (t.share > 0) {
        c = c * (1 - t.share) +
            p.between(std::clamp(t.x2, 0., kColumns - 1.), std::clamp(t.y2, 0., kRows - 1.)) * t.share;
    }
    return c * t.shade;
}

struct Corner {
    double x = 0, y = 0;
};
using Outline = std::vector<Corner>;

// Whether the point lies inside the outline.
bool inside(const Outline& o, double x, double y) {
    bool in = false;
    for (std::size_t i = 0, k = o.size() - 1; i < o.size(); k = i++) {
        if ((o[i].y > y) != (o[k].y > y) && x < (o[k].x - o[i].x) * (y - o[i].y) / (o[k].y - o[i].y) + o[i].x) {
            in = !in;
        }
    }
    return in;
}

// Goes to and fro between a and b while v runs on.
double to_and_fro(double v, double a, double b) {
    const double n = b - a, m = std::fmod(std::abs(v), 2 * n);
    return a + (m < n ? m : 2 * n - m);
}

// The value at x of a line through these points, carried on at both ends.
double along(double x, std::initializer_list<Corner> points) {
    const Corner* a = points.begin();
    const Corner* b = a + 1;
    while (x >= b->x && b + 1 != points.end()) {
        a = b++;
    }
    return a->y + (b->y - a->y) * (x - a->x) / (b->x - a->x);
}

// Soft random values 0..1, equal for equal arguments.
double noise(double x, double y, std::uint32_t seed) {
    const auto dot = [seed](int a, int b) {
        std::uint32_t v = static_cast<std::uint32_t>(a) * 374761393U + static_cast<std::uint32_t>(b) * 668265263U +
                          seed * 2147483647U;
        v = (v ^ (v >> 13U)) * 1274126177U;
        return static_cast<double>((v ^ (v >> 16U)) & 0xFFFFU) / 65535.;
    };
    const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
    const double u = ease(x - ix), v = ease(y - iy);
    return (dot(ix, iy) * (1 - u) + dot(ix + 1, iy) * u) * (1 - v) +
           (dot(ix, iy + 1) * (1 - u) + dot(ix + 1, iy + 1) * u) * v;
}

// ---- round halls ------------------------------------------------------------------------------------------------

// A round hall and the camera in it, measured in the painting. Lengths in radii of the wall at the camera's height.
struct Hall {
    double focal, middle_x, middle_y;  // pixels
    double pitch;                      // the camera looks up by this angle
    double back;                       // from the hall's middle to the camera
    double lean;                       // the wall comes in with the height
    double depth;                      // the hall is longer (above 1) or shorter than wide
    double floor;                      // height of the floor, far down = none is seen
};
struct Spot {
    double turn = 0, height = 0, radius = 0;  // angle round the middle, 0 = straight ahead
};

// What the camera sees at a pixel: a spot on the wall or on the floor.
Spot look(const Hall& h, double x, double y) {
    const double u = (x - h.middle_x) / h.focal, v = -(y - h.middle_y) / h.focal;
    const double c = std::cos(h.pitch), s = std::sin(h.pitch);
    const double dx = u, dy = v * c + s, dz = (c - v * s) / h.depth, start = -h.back / h.depth;
    const double a = dx * dx + dz * dz - h.lean * h.lean * dy * dy, b = 2 * (start * dz + h.lean * dy);
    const double q = b * b - 4 * a * (start * start - 1);
    double t = q >= 0 ? (-b + std::sqrt(q)) / (2 * a) : 1e6;
    if (t <= 0) {
        t = 1e6;
    }
    if (dy < 0) {
        t = std::min(t, h.floor / dy);
    }
    const double px = dx * t, pz = start + dz * t;
    return {std::atan2(px, pz), dy * t, std::hypot(px, pz)};
}

// The pixel that shows a spot; false when it lies behind the camera.
bool show(const Hall& h, const Spot& p, Place& out) {
    const double x = p.radius * std::sin(p.turn), z = h.depth * p.radius * std::cos(p.turn) + h.back;
    const double c = std::cos(h.pitch), s = std::sin(h.pitch), depth = p.height * s + z * c;
    if (depth < 1e-3) {
        return false;
    }
    out.x = h.middle_x + h.focal * x / depth;
    out.y = h.middle_y - h.focal * (p.height * c - z * s) / depth;
    return true;
}

// The council's hall: the next bay with its doorway. The panel above it stays plain stone (taken from the vault), so
// that no further round mirror hangs there.
Place council_way(double x, double y) {
    if (x >= 0) {
        return {x, y};
    }
    constexpr Hall kHall{308.6, 320.5, 183.5, .285, 1.079, -.2153, 1.1301, -.405};
    constexpr double kBay = .435, kPillar = .07;  // the last pillar is a little wider than the painting shows
    const Spot spot = look(kHall, x, y);
    Place t;
    for (int k = 1; k < 8; ++k) {  // bay by bay inwards until the painting shows the spot
        if (show(kHall, {spot.turn + k * kBay + kPillar, spot.height, spot.radius}, t) && t.x > 1 &&
            t.x < kColumns - 2 && t.y > -80 && t.y < kRows + 80) {
            break;
        }
    }
    const double mirror = std::hypot((t.x - 83) / 55, (t.y - 142) / 62),
                 mount = std::hypot((t.x - 14) / 40, (t.y - 138) / 44);
    const double plain = std::max(1 - ease((mirror - .88) / .22), 1 - ease((mount - .75) / .3));
    if (plain > 0 && t.y < 215 && t.x < 140) {
        t.share = plain;
        t.x2 = 163 + t.x * .76;
        t.y2 = 18 + (t.y - 85) * .9;
    }
    // Beside the painting pillar and wall go on first: a narrow mirror image, pushed along the lines of the wall.
    const double own = 1 - ease((-x - 5) / 14);
    if (own > 0) {
        const double slope = along(y, {{60, .7}, {192, .225}, {300, 0}, {418, -.27}});
        if (t.share < .5) {
            t.x2 = t.x;
            t.y2 = t.y;
        }
        t.x = -x - 1;
        t.y = std::clamp(y - 2 * x * slope, 0., kRows - 1.);
        t.share = 1 - own;
    }
    return t;
}

// The audience hall: pillar, hanging, pillar as between the first hangings.
Place audience_way(double x, double y) {
    constexpr Hall kHall{274.91, 320.5, 318.897, .5837, .7881, -.114, .9035, -1e6};
    constexpr double kBay = .707, kHigh = 1.2;
    // Height of the rail at the foot of the wall, as painted.
    const auto rail = [](double turn) { return .205 - .107 * std::abs(turn); };
    const Spot spot = look(kHall, x, y);
    Spot from{spot.turn + kBay, spot.height, 0};
    if (from.height < kHigh) {
        from.height =
            rail(from.turn) + (from.height - rail(spot.turn)) * (kHigh - rail(from.turn)) / (kHigh - rail(spot.turn));
    }
    from.radius = 1 - kHall.lean * from.height;
    Place t;
    (void)show(kHall, from, t);
    if (t.y > 470) {
        t.shade = 1 - .6 * ease((t.y - 470) / 14);
        t.y = std::min(t.y, 477.);
    }
    // The striped side of the hanging stands before the wall. Its end is laid where the painting's lines lead; the end
    // that the turned wall brings along is covered with plain wall.
    static const Outline kStrip{{160, 138}, {174, 141}, {119, 272}, {110, 288}, {108, 253}};
    static const Outline kCovered{{154, 133}, {182, 137}, {122, 278}, {113, 294}, {106, 292}, {105, 250}};
    constexpr double kAcrossX = 3, kAcrossY = -24, kAlongX = 1.328, kAlongY = -.8896;
    constexpr double kArea = kAcrossX * kAlongY - kAcrossY * kAlongX;
    const double rx = x + 50, ry = y - 80;
    const double across = (rx * kAlongY - ry * kAlongX) / kArea, length = (kAcrossX * ry - kAcrossY * rx) / kArea;
    const double sx = 113 - 3 * across + .413 * length, sy = 272 - 19 * across - .91 * length;
    if (x < 30 && inside(kStrip, sx, sy)) {
        t.x = sx;
        t.y = sy;
    } else if (inside(kCovered, t.x, t.y)) {
        t.x = 101 + (t.x - 130) * .06;
        t.y = 262 + (t.y - 210) * .1;
    }
    // Between hanging, pillar and rail the bare wall beside the painting keeps its colour and gives it up slowly.
    if (x < 0 && t.shade >= 1) {
        const double wall = along(y, {{60, 0},
                                      {68, 1},
                                      {78, 1},
                                      {114, 0},
                                      {222, 0},
                                      {232, 1},
                                      {276, 1},
                                      {288, 0},
                                      {384, 0},
                                      {396, 1},
                                      {442, 1},
                                      {450, 0},
                                      {480, 0}});
        t.share = std::clamp(wall, 0., 1.) * (1 - ease(-x / 36));
        t.x2 = to_and_fro(x, 0, 12);
        t.y2 = y;
    }
    return t;
}

// ---- the news studio --------------------------------------------------------------------------------------------

// Left: the rails go on, the next pillar, more wall without screens; ceiling above, floor with its cables below.
Place studio_left(double x, double y) {
    if (x >= 0) {
        return {x, y};
    }
    const double rim = 117 - .147 * x;  // the ceiling's rim outside
    const auto rim_at = [](double q) {
        return along(q, {{0, 117}, {50, 113}, {100, 113}, {115, 115}, {200, 130}, {320, 150}});
    };
    if (y < rim + 9) {
        const double q = std::min(-.7 * x, 320.);
        return {q, std::abs(rim_at(q) + y - rim)};
    }
    if (y > 342) {
        const double sag = .0007 * x * x * std::min(1., (y - 342) / 18);
        return {to_and_fro(x, 1, 7), std::max(342., y - sag)};
    }
    constexpr double kPillar = -68, kPeriod = 208, kTurn = -178;
    double q = x > kPillar ? -x : (x > kTurn ? x + kPeriod : to_and_fro(x - kTurn, 30, 90));
    Place t;
    t.y = along(y, {{rim + 9, rim_at(q) + 9},
                    {165 - .042 * x, along(q, {{0, 165}, {95, 163}, {140, 165}, {320, 183}})},
                    {262 + .042 * x, along(q, {{0, 262}, {95, 264}, {140, 262}, {295, 255}})},
                    {300, 300},
                    {342, 342}});
    if (t.y > 297) {
        q = to_and_fro(x, 0, 108);
    } else if (t.y > 210 && t.y < 257 && q < 104) {
        q = 52.5 + 1.5 * std::sin(x * .045);  // the ribs between two screens instead of the screens
    }
    t.x = q;
    return t;
}

// Right: a straight wall that comes nearer; all its lines run from one point. `tile` = width of the floor's pattern.
Place studio_right(double x, double y, double tile) {
    if (x >= 0) {
        return {x, y};
    }
    constexpr double kPointX = 438, kPointY = 233, kEdge = 438.5;
    const double r = kPointX - x, row = (y - kPointY) / r * kEdge;  // the line's height at the painting's edge
    if (row > 145) {
        return {tile + std::fmod(x, tile), y};
    }
    double from = kEdge * (row > 66 ? std::pow(kEdge / r, .4) : kEdge / r);
    if (from < 312) {
        from = 624 - from;
    }
    if (row > -25 && row < 26) {  // the cut-off screen gets its right end, then plain ribs
        const double q = -x;
        const bool screen = q < 5 && std::abs(row) < 23.5 - .28 * q * q;
        from = screen ? kPointX - .5 : kPointX - (60 + 2 * std::sin(x * .045));
    }
    return {kPointX - from, kPointY + (y - kPointY) / r * from};
}

// After how many columns the floor's stripes at the edge come back.
double floor_tile(const Painting& p) {
    double best = std::numeric_limits<double>::max(), tile = 26;
    for (int n = 24; n < 62; ++n) {
        double sum = 0;
        for (int y = 385; y < 475; ++y) {
            for (int x = 0; x < 10; ++x) {
                sum += std::abs(grey(p.at(x, y)) - grey(p.at(x + n, y)));
            }
        }
        if (sum < best) {
            best = sum;
            tile = n;
        }
    }
    return tile;
}

// ---- the invaders' grown walls ----------------------------------------------------------------------------------

constexpr int kPiece = 96, kLap = 34;  // side of a piece and how far it lies over the ones before

// One pixel of the laid wall.
struct Laid {
    double x = 0, y = 0, x2 = 0, y2 = 0, share = 0;
    bool done = false;
};

// A place in the painting a piece can be cut from: its corner and the steps for one column and one row.
struct Cut {
    double x = 0, y = 0, ax = 0, ay = 0;
    std::size_t zone = 0;
    [[nodiscard]] double column(double i, double j) const noexcept { return x + ax * i - ay * j; }
    [[nodiscard]] double row(double i, double j) const noexcept { return y + ay * i + ax * j; }
};

// What the wall of a scene is laid from.
struct WallPlan {
    std::vector<Outline> zones{};  // free of figures: [0] for the upper pieces, [1] for the lower ones
    std::vector<double> scales{};
    int straight = 0;       // columns in which the painting's own lines are carried straight on
    int border = 0;         // row between the zones
    bool all_rows = false;  // these lines go on in every row, not only where they come from a zone
    std::uint32_t seed = 0;
};

class Wall {
public:
    Wall(const Painting& p, const WallPlan& plan, int columns) : columns_(columns) {
        pixels_.resize(static_cast<std::size_t>(columns_) * kRows);
        carry_lines_on(p, plan);
        lay_pieces(p, plan);
    }
    // The wall `away` columns from the painting (1 = beside it).
    [[nodiscard]] const Laid& at(int away, int y) const {
        return pixels_[index(std::clamp(away, 1, columns_), std::clamp(y, 0, kRows - 1))];
    }

private:
    [[nodiscard]] std::size_t index(int away, int y) const noexcept {
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(columns_) + static_cast<std::size_t>(away - 1);
    }

    // How the lines run at the painting's edge: rows per column, smooth from row to row.
    static std::vector<double> slopes(const Painting& p) {
        std::vector<double> a(kRows), b(kRows), out(kRows);
        for (int y = 1; y < kRows - 1; ++y) {
            for (int x = 1; x < 22; ++x) {
                const double gx = grey(p.at(x + 1, y)) - grey(p.at(x - 1, y));
                const double gy = grey(p.at(x, y + 1)) - grey(p.at(x, y - 1));
                a[static_cast<std::size_t>(y)] += gx * gx - gy * gy;
                b[static_cast<std::size_t>(y)] += 2 * gx * gy;
            }
        }
        for (int y = 0; y < kRows; ++y) {
            double sa = 0, sb = 0;
            for (int q = -30; q <= 30; ++q) {
                const auto k = static_cast<std::size_t>(std::clamp(y + q, 0, kRows - 1));
                const double w = std::exp(-q * q / 200.);
                sa += w * a[k];
                sb += w * b[k];
            }
            constexpr double kQuarter = 1.5707963;
            out[static_cast<std::size_t>(y)] = std::clamp(std::tan(.5 * std::atan2(sb, sa) + kQuarter), -1.6, 1.6);
        }
        return out;
    }

    // Beside the painting its lines go straight on: a mirror image pushed along them.
    void carry_lines_on(const Painting& p, const WallPlan& plan) {
        const std::vector<double> slope = slopes(p);
        const auto at_row = [&](double y) {
            return slope[static_cast<std::size_t>(std::clamp(static_cast<int>(y), 0, kRows - 1))];
        };
        for (int y = 0; y < kRows; ++y) {
            for (int d = 1; d <= std::min(plan.straight, columns_); ++d) {
                const double s = at_row(y + d * at_row(y)), to = std::abs(y + 2 * d * s);
                if (to >= kRows - 1) {
                    continue;
                }
                const bool free =
                    plan.all_rows || std::any_of(plan.zones.begin(), plan.zones.end(), [&](const Outline& o) {
                        return inside(o, d + .5, to) && inside(o, .5, y + d * s);
                    });
                if (free) {
                    pixels_[index(d, y)] = {d - 1., to, 0, 0, 0, true};
                }
            }
        }
    }

    // Every place a piece fits into a zone, in three turns and all sizes.
    static std::vector<Cut> places(const WallPlan& plan) {
        std::vector<Cut> out;
        for (const double scale : plan.scales) {
            for (int turn = -1; turn <= 1; ++turn) {
                const double c = std::cos(turn * .28) / scale, s = std::sin(turn * .28) / scale;
                for (int y = 0; y < kRows; y += 4) {
                    for (int x = 0; x < kColumns; x += 4) {
                        for (std::size_t zone = 0; zone < plan.zones.size(); ++zone) {
                            const Cut cut{static_cast<double>(x), static_cast<double>(y), c, s, zone};
                            if (fits(cut, plan.zones[zone])) {
                                out.push_back(cut);
                            }
                        }
                    }
                }
            }
        }
        return out;
    }
    static bool fits(const Cut& cut, const Outline& zone) {
        for (int j = 0; j <= 6; ++j) {
            for (int i = 0; i <= 6; ++i) {
                const double u = kPiece * i / 6., v = kPiece * j / 6.;
                if (!inside(zone, cut.column(u, v) + .5, cut.row(u, v) + .5)) {
                    return false;
                }
            }
        }
        return true;
    }

    // Lays piece beside piece outwards, each over the edge of the ones before.
    void lay_pieces(const Painting& p, const WallPlan& plan) {
        const std::vector<Cut> cuts = places(plan);
        if (cuts.empty()) {
            return;
        }
        std::mt19937 dice(plan.seed);  // the same numbers on every platform
        std::vector<Corner> used;
        for (int right = 4; right - kPiece > -columns_ - kPiece + kLap; right -= kPiece - kLap) {
            for (int top = 0; top < kRows; top += kPiece - kLap) {
                lay_piece(p, cuts, right - kPiece, top, top + kPiece / 2 > plan.border ? 1 : 0, dice, used);
            }
        }
    }

    // Finds the piece that fits best to what lies there already, and joins it where both differ least.
    void lay_piece(const Painting& p, const std::vector<Cut>& cuts, int left, int top, std::size_t zone,
                   std::mt19937& dice, std::vector<Corner>& used) {
        constexpr auto kSide = static_cast<std::size_t>(kPiece);
        const auto cell = [](int i, int j) {
            return static_cast<std::size_t>(j) * kSide + static_cast<std::size_t>(i);
        };
        std::vector<Colour> before(kSide * kSide);
        std::vector<char> has(kSide * kSide), keep(kSide * kSide);
        for (int j = 0; j < kPiece && top + j < kRows; ++j) {
            for (int i = 0; i < kPiece; ++i) {
                const int away = -(left + i);
                if (away < 1) {  // the painting itself
                    before[cell(i, j)] = p.at(-away, top + j);
                    has[cell(i, j)] = 1;
                } else if (away <= columns_ && at(away, top + j).done) {
                    const Laid& o = at(away, top + j);
                    before[cell(i, j)] = p.between(o.x, o.y) * (1 - o.share) + p.between(o.x2, o.y2) * o.share;
                    has[cell(i, j)] = 1;
                }
            }
        }
        // The difference where they lie over each other; a place used before nearby counts as worse.
        std::vector<std::pair<double, std::size_t>> order;
        for (std::size_t n = 0; n < cuts.size(); ++n) {
            const Cut& cut = cuts[n];
            if (cut.zone != zone) {
                continue;
            }
            double sum = 0;
            int count = 0;
            for (int j = 0; j < kPiece; j += 2) {
                for (int i = 0; i < kPiece; i += 2) {
                    if (has[cell(i, j)] != 0) {
                        sum += distance(p.at(static_cast<int>(cut.column(i, j)), static_cast<int>(cut.row(i, j))),
                                        before[cell(i, j)]);
                        ++count;
                    }
                }
            }
            double worse = count > 0 ? sum / count : 20;
            for (const Corner& u : used) {
                constexpr double kNear = 44;
                const double away =
                    std::hypot(u.x - cut.column(kPiece / 2., kPiece / 2.), u.y - cut.row(kPiece / 2., kPiece / 2.));
                worse += away < kNear ? 22 * (1 - away / kNear) : 0;
            }
            order.emplace_back(worse, n);
        }
        if (order.empty()) {
            return;
        }
        std::sort(order.begin(), order.end());
        std::size_t good = 1;
        while (good < order.size() && good < 6 && order[good].first < order[0].first * 1.08) {
            ++good;
        }
        const Cut cut = cuts[order[dice() % good].second];
        used.push_back({cut.column(kPiece / 2., kPiece / 2.), cut.row(kPiece / 2., kPiece / 2.)});

        std::vector<double> differ(kSide * kSide);
        for (int j = 0; j < kPiece; ++j) {
            for (int i = 0; i < kPiece; ++i) {
                if (has[cell(i, j)] != 0) {
                    differ[cell(i, j)] =
                        .5 + std::pow(distance(p.between(cut.column(i, j), cut.row(i, j)), before[cell(i, j)]), 1.5);
                }
            }
        }
        // `a` runs along the joint, `b` away from the edge that lies over older pieces.
        const auto join = [&](const auto& at_cell) {
            constexpr auto kDeep = static_cast<std::size_t>(kLap);
            std::vector<double> cost(kSide * kDeep);
            std::vector<std::size_t> from(kSide * kDeep);
            for (std::size_t a = 0; a < kSide; ++a) {
                for (std::size_t b = 0; b < kDeep; ++b) {
                    std::size_t best = b;
                    if (a > 0) {
                        for (std::size_t t = b > 0 ? b - 1 : 0; t <= std::min(kDeep - 1, b + 1); ++t) {
                            if (cost[(a - 1) * kDeep + t] < cost[(a - 1) * kDeep + best]) {
                                best = t;
                            }
                        }
                    }
                    const std::size_t here = at_cell(static_cast<int>(a), static_cast<int>(b));
                    cost[a * kDeep + b] = differ[here] + (a > 0 ? cost[(a - 1) * kDeep + best] : 0);
                    from[a * kDeep + b] = best;
                }
            }
            const auto last = cost.end() - static_cast<std::ptrdiff_t>(kDeep);
            auto b = static_cast<std::size_t>(std::min_element(last, cost.end()) - last);
            for (std::size_t a = kSide; a-- > 0;) {
                for (std::size_t t = 0; t < b; ++t) {
                    const std::size_t here = at_cell(static_cast<int>(a), static_cast<int>(t));
                    keep[here] = has[here] != 0 ? char{1} : keep[here];
                }
                b = from[a * kDeep + b];
            }
        };
        join([&](int a, int b) { return cell(kPiece - 1 - b, a); });
        if (top > 0) {
            join([&](int a, int b) { return cell(a, b); });
        }
        put_piece(cut, left, top, has, keep);
    }

    // Writes the piece; within five pixels of the joint the older one shines through.
    void put_piece(const Cut& cut, int left, int top, const std::vector<char>& has, const std::vector<char>& keep) {
        const auto cell = [](int i, int j) {
            return static_cast<std::size_t>(j) * static_cast<std::size_t>(kPiece) + static_cast<std::size_t>(i);
        };
        constexpr int kSoft = 5;
        for (int j = 0; j < kPiece && top + j < kRows; ++j) {
            for (int i = 0; i < kPiece; ++i) {
                const int away = -(left + i);
                if (away < 1 || away > columns_ || (keep[cell(i, j)] != 0 && has[cell(i, j)] != 0)) {
                    continue;
                }
                Laid now{cut.column(i, j), cut.row(i, j), 0, 0, 0, true};
                if (has[cell(i, j)] != 0) {
                    double near = kSoft + 1;
                    for (int b = std::max(0, j - kSoft); b <= std::min(kPiece - 1, j + kSoft); ++b) {
                        for (int a = std::max(0, i - kSoft); a <= std::min(kPiece - 1, i + kSoft); ++a) {
                            if (keep[cell(a, b)] != 0) {
                                near = std::min(near, std::hypot(a - i, b - j));
                            }
                        }
                    }
                    if (near < kSoft) {
                        const Laid& old = at(away, top + j);
                        now.x2 = old.x;
                        now.y2 = old.y;
                        now.share = .5 * (1 - ease((near - .5) / 4.5));
                    }
                }
                pixels_[index(away, top + j)] = now;
            }
        }
    }

    int columns_;
    std::vector<Laid> pixels_;
};

Place laid_place(const Wall& wall, double x, double y) {
    const Laid& o = wall.at(static_cast<int>(-x), static_cast<int>(y));
    return {o.x, o.y, o.x2, o.y2, o.share};
}

// The opening between the grown lids that ends outside: its rows at the edge, the row and distance of its corner.
struct Opening {
    double upper, lower, corner, length;
    bool rock;  // the ground in it is rock (left), not streaks of light (right)
    std::uint32_t seed;
};

// Behind the opening the land stays level; the lids of the laid wall cover it.
Place room_way(const Wall& wall, const Opening& o, double x, double y) {
    if (x >= 0) {
        return {x, y};
    }
    const double t = std::clamp(-x / o.length, 0., 1.), loose = 16 * std::min(1., -x / 40) * std::min(1., 3 * (1 - t));
    const double upper =
        o.corner - (o.corner - o.upper) * (1 - t) * (1 - t * .75) + loose * (noise(x * .022, 3, o.seed) - .5);
    const double lower =
        o.corner + (o.lower - o.corner) * std::pow(1 - t * t, 1.1) + loose * (noise(x * .022, 9, o.seed) - .5);
    if (-x >= o.length || y <= upper || y >= lower) {
        Place p = laid_place(wall, x, y);
        if (-x < o.length) {
            const double lip = y < upper + 1 ? upper - y : y - lower;
            p.shade = 1 - .35 * (1 - ease(lip / 10)) * std::min(1., -x / 12);
        }
        return p;
    }
    Place p;
    p.y = std::clamp(
        y + (y - o.corner) * .3 * t * t + 18 * std::min(1., -x / 40) * (noise(x * .02, y * .03, o.seed + 5) - .5),
        o.upper + 1, o.lower - 1);
    const double free = p.y < 255 ? 20 : (p.y < 342 ? 9 : 45);  // columns the speaker never reaches
    const double drift = std::min(1., -x / 20) * noise(x * .03, p.y * .05, o.seed + 9);
    p.x = to_and_fro(-x * (free < 10 ? .22 : .6) + (free < 10 ? 4 : 10) * drift, 0, free);
    if (o.rock && p.y > 292) {
        p.share = ease((-x - 2) / 16) * ease((p.y - 292) / 14);
        p.x2 = to_and_fro(-x * .7 + 6 * noise(x * .04, y * .05, 77), 2, 24);
        p.y2 = std::clamp(360 + (p.y - 292) * .34, 360., 394.);
    }
    p.shade = (1 - .7 * (1 - ease(std::min(y - upper, lower - y) / 22)) * std::min(1., -x / 12)) * (1 - .45 * ease(t));
    return p;
}

// ---- the joint with the painting ----------------------------------------------------------------------------------

struct Fall {
    double dark = .65, reach = 300;  // how much light is lost, and after how many columns
};

// The light of the painting's edge against that of the carried-on room, per row and colour.
std::vector<Colour> edge_light(const Painting& p, const Way& way) {
    constexpr int kStrip = 10;
    std::vector<Colour> own(kRows), carried(kRows), out(kRows);
    for (int y = 0; y < kRows; ++y) {
        for (int x = 0; x < kStrip; ++x) {
            own[static_cast<std::size_t>(y)] = own[static_cast<std::size_t>(y)] + p.at(x, y);
            carried[static_cast<std::size_t>(y)] = carried[static_cast<std::size_t>(y)] + colour_of(p, way(x, y));
        }
    }
    const auto ratio = [](double a, double b) { return std::clamp((a + 900) / (b + 900), .5, 1.25); };
    for (int y = 0; y < kRows; ++y) {
        Colour a, b;
        for (int q = -45; q <= 45; q += 3) {
            const auto k = static_cast<std::size_t>(std::clamp(y + q, 0, kRows - 1));
            const double w = std::exp(-q * q / 900.);
            a = a + own[k] * w;
            b = b + carried[k] * w;
        }
        const double all = ratio(grey(a), grey(b));  // the tint follows only a little
        const auto tint = [&](double u, double v) { return all * std::clamp(ratio(u, v) / all, .9, 1.1); };
        out[static_cast<std::size_t>(y)] = {tint(a.r, b.r), tint(a.g, b.g), tint(a.b, b.b)};
    }
    return out;
}

// One side as places and light.
std::vector<SidePixel> make_side(const Painting& p, const Way& way, std::int32_t columns, const Fall& fall) {
    constexpr double kReach = 90;  // so far the light of the edge counts
    const std::vector<Colour> edge = edge_light(p, way);
    std::vector<SidePixel> out;
    out.reserve(static_cast<std::size_t>(columns) * kRows);
    const auto place = [](double v, int size) {
        return static_cast<std::int16_t>(std::lround(std::clamp(v, 0., size - 1.) * 32));
    };
    for (int y = 0; y < kRows; ++y) {
        const Colour& e = edge[static_cast<std::size_t>(y)];
        for (int d = 1; d <= columns; ++d) {
            const Place t = way(-d, y);
            const double near = 1 - ease(d / kReach), light = t.shade * (1 - fall.dark * ease(d / fall.reach));
            const auto lit = [&](double v) {
                return static_cast<std::uint8_t>(std::clamp(std::lround(128 * light * (1 + (v - 1) * near)), 0L, 255L));
            };
            SidePixel s;
            s.at = {place(t.x, kColumns), place(t.y, kRows)};
            s.second = {place(t.x2, kColumns), place(t.y2, kRows)};
            s.share = static_cast<std::uint8_t>(std::lround(std::clamp(t.share, 0., 1.) * 255));
            s.light = {lit(e.r), lit(e.g), lit(e.b)};
            out.push_back(s);
        }
    }
    return out;
}

// What the invaders' walls are laid from: [0] left, [1] right (turned round).
WallPlan cave_plan(bool turned) {
    WallPlan plan{.scales = {1, 1.15, 1.35}, .straight = 64, .border = 262, .all_rows = true, .seed = turned ? 8U : 5U};
    if (turned) {
        plan.zones = {{{0, 0}, {215, 0}, {225, 90}, {190, 125}, {80, 146}, {0, 175}},
                      {{0, 395}, {60, 390}, {200, 320}, {330, 302}, {440, 312}, {440, 479}, {0, 479}}};
    } else {
        plan.zones = {{{0, 0}, {250, 0}, {250, 100}, {95, 112}, {72, 132}, {0, 150}},
                      {{215, 315}, {330, 302}, {440, 312}, {475, 479}, {165, 479}}};
    }
    return plan;
}
WallPlan room_plan(bool turned) {
    WallPlan plan{.scales = {1.15, 1.35, 1.7}, .straight = 34, .border = turned ? 300 : 310, .seed = turned ? 11U : 7U};
    if (turned) {
        plan.zones = {
            {{0, 0}, {132, 0}, {124, 35}, {132, 62}, {118, 82}, {62, 90}, {74, 110}, {55, 142}, {30, 160}, {0, 172}},
            {{0, 370}, {74, 372}, {90, 432}, {210, 410}, {222, 430}, {203, 479}, {0, 479}}};
    } else {
        plan.zones = {{{0, 0}, {112, 0}, {112, 55}, {95, 92}, {75, 105}, {40, 150}, {12, 190}, {0, 198}},
                      {{0, 400}, {70, 405}, {75, 434}, {190, 412}, {203, 428}, {220, 440}, {203, 479}, {0, 479}}};
    }
    return plan;
}

}  // namespace

// Computes both sides of a scene.
SceneSides make_scene_sides(PaintedScene scene, const render::Framebuffer8& bare, const formats::Palette& palette,
                            std::int32_t columns) {
    SceneSides out;
    if (bare.size() != render::Size{kColumns, kRows} || columns <= 0 || columns > kMaxSceneSide) {
        OPENMOO2_LOG_WARN("ui", "sides of a scene: not made for a painting of {}x{} and {} columns", bare.width(),
                          bare.height(), columns);
        return out;
    }
    for (const bool turned : {false, true}) {
        const Painting p(bare, palette, turned);
        Fall fall;
        Way way;
        switch (scene) {
            case PaintedScene::council:
                way = council_way;
                break;
            case PaintedScene::audience:
                way = audience_way;
                break;
            case PaintedScene::news:
                way = turned ? Way([tile = floor_tile(p)](double x, double y) { return studio_right(x, y, tile); })
                             : Way(studio_left);
                break;
            case PaintedScene::invaders_cave:
                fall = {.8, 230};
                way = [wall = Wall(p, cave_plan(turned), columns)](double x, double y) {
                    return x >= 0 ? Place{x, y} : laid_place(wall, x, y);
                };
                break;
            case PaintedScene::invaders_room:
                way = [wall = Wall(p, room_plan(turned), columns),
                       opening = turned ? Opening{180, 365, 312, 150, false, 2} : Opening{200, 395, 325, 165, true, 1}](
                          double x, double y) { return room_way(wall, opening, x, y); };
                break;
        }
        (turned ? out.right : out.left) = make_side(p, way, columns, fall);
    }
    out.columns = columns;
    return out;
}

// Colours the sides from the painting of the moment.
void draw_scene_sides(render::Rgba32Image& stage, render::Rect hole, const render::Framebuffer8& painting,
                      const formats::Palette& palette, const SceneSides& sides) {
    const std::size_t pixels = static_cast<std::size_t>(std::max(0, sides.columns)) * kRows;
    if (painting.size() != render::Size{kColumns, kRows} || hole.w != kColumns || hole.h != kRows || hole.y < 0 ||
        hole.y + kRows > stage.size.h || sides.left.size() != pixels || sides.right.size() != pixels) {
        return;
    }
    for (const bool turned : {false, true}) {
        const Painting p(painting, palette, turned);
        const std::vector<SidePixel>& from = turned ? sides.right : sides.left;
        for (std::int32_t y = 0; y < kRows; ++y) {
            for (std::int32_t d = 1; d <= sides.columns; ++d) {
                const std::int32_t x = turned ? hole.x + kColumns - 1 + d : hole.x - d;
                if (x < 0 || x >= stage.size.w) {
                    continue;
                }
                const SidePixel& s = from[static_cast<std::size_t>(y) * static_cast<std::size_t>(sides.columns) +
                                          static_cast<std::size_t>(d - 1)];
                Colour c = p.between(s.at[0] / 32., s.at[1] / 32.);
                if (s.share > 0) {
                    const double share = s.share / 255.;
                    c = c * (1 - share) + p.between(s.second[0] / 32., s.second[1] / 32.) * share;
                }
                const auto byte = [](double v, std::uint8_t light) {
                    return static_cast<std::uint8_t>(std::clamp(std::lround(v * light / 128.), 0L, 255L));
                };
                const std::size_t at =
                    static_cast<std::size_t>(hole.y + y) * stage.pitch() + static_cast<std::size_t>(x) * 4;
                stage.bytes[at] = byte(c.r, s.light[0]);
                stage.bytes[at + 1] = byte(c.g, s.light[1]);
                stage.bytes[at + 2] = byte(c.b, s.light[2]);
            }
        }
    }
}

}  // namespace openmoo2::ui
