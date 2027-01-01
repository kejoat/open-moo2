// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Port of the galaxy generator model (original/tools/galaxygen.py, verified against the original in #70). The tables
// are kept as byte records with the save layout because the original reads some fields outside their records; those
// quirks are part of the parity and are kept (and named where they matter).
#include "openmoo2/sim/galaxy_generator.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <format>
#include <functional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "log_support.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/loop_guard.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/rng.hpp"
namespace openmoo2::sim {

// The rule option ids switched on for this game, as generator options; the steps of a setting count from the original's
// (0) down and up.
GalaxyOptions galaxy_options_from(const std::vector<std::string>& enabled) {
    const auto on = [&](std::string_view id) { return std::find(enabled.begin(), enabled.end(), id) != enabled.end(); };
    GalaxyOptions o;
    o.no_wormholes = on("opt.galaxy.no_wormholes");
    o.no_black_holes = on("opt.galaxy.no_black_holes");
    o.no_nebulae = on("opt.galaxy.no_nebulae");
    o.no_orion = on("opt.galaxy.no_orion");
    o.no_splinter_worlds = on("opt.galaxy.no_splinter_worlds");
    o.no_space_monsters = on("opt.galaxy.no_space_monsters");
    o.rich_neighbour_planet = on("opt.galaxy.rich_neighbour_planet");
    o.richer_home_systems = on("opt.galaxy.richer_home_systems");
    o.star_cluster = on("opt.galaxy.star_cluster");
    // How far the chosen step of a setting is from the original's; `id` = one of its options.
    const auto from_original = [&](std::string_view id) {
        const GalaxySetting& setting = *galaxy_setting_of(id);
        return static_cast<std::int8_t>(static_cast<int>(galaxy_setting_step(setting, enabled)) -
                                        static_cast<int>(setting.original()));
    };
    o.stars_percent = kStarPercents.at(galaxy_setting_step(*galaxy_setting_of("opt.galaxy.double_stars"), enabled));
    // Of several, which no window allows, the widest.
    for (const GalaxyShape shape : {GalaxyShape::wide_16_9, GalaxyShape::wide_21_9, GalaxyShape::wide_32_9}) {
        const std::string_view id = shape_option(shape);
        const std::string_view earlier = galaxy_setting_of(id)->steps.at(static_cast<std::size_t>(shape)).earlier;
        if (on(id) || on(earlier)) {
            o.shape = shape;
            o.shape_same_stars = !on(id);
        }
    }
    const auto step = [&](std::string_view less, std::string_view more) {
        return static_cast<std::int8_t>(on(more) ? 1 : (on(less) ? -1 : 0));
    };
    o.planets = from_original("opt.galaxy.more_planets");
    o.planet_size = step("opt.galaxy.smaller_planets", "opt.galaxy.larger_planets");
    o.minerals = step("opt.galaxy.poorer_minerals", "opt.galaxy.richer_minerals");
    o.climate = step("opt.galaxy.harsher_climates", "opt.galaxy.friendlier_climates");
    o.specials = from_original("opt.galaxy.more_specials");
    o.home_distance = step("opt.galaxy.closer_homes", "opt.galaxy.farther_homes");
    // Without monsters the step only waits (galaxy_setting_idle).
    o.space_monsters = o.no_space_monsters ? std::int8_t{0} : from_original("opt.galaxy.more_space_monsters");
    o.five_planet_homes = on("opt.galaxy.five_planet_homes");
    o.home_planet_minimum = on("fix.galaxy.home_planet_minimum");
    o.distinct_nebula_kinds = on("fix.galaxy.nebula_kind_repeat");
    o.fix_generator_quirks = on("fix.galaxy.generator_quirks");
    o.fix_advanced_start_lists = on("fix.newgame.advanced_start_lists");
    o.fix_lone_wormhole = on("fix.galaxy.lone_wormhole");
    o.fix_nebula_mark = on("fix.galaxy.nebula_mark");
    o.fix_neighbour_promise = on("fix.galaxy.neighbour_promise");
    return o;
}

namespace {
// What a step of the star count makes of a galaxy, in the order of kStarPercents: both sides of the map and its scale
// (in tenths) and the columns of the placement grid (thousandths of the root of the stars). With more stars the area
// grows about as much as they do (1.21 to 3.24 times); fewer stars stand on the map of the original (#1693).
struct StarStep {
    int sides;
    int columns;
};
constexpr std::array<StarStep, kStarPercents.size()> kStarStepFactors{
    {{10, 707}, {10, 866}, {10, 1000}, {11, 1118}, {12, 1225}, {13, 1323}, {14, 1414}, {18, 1732}}};

// The step of a number of stars in percent: the largest one that is not above it.
constexpr std::size_t star_step(int percent) noexcept {
    std::size_t step = 0;
    while (step + 1 < kStarPercents.size() && kStarPercents.at(step + 1) <= percent) {
        ++step;
    }
    return step;
}

// What the steps of three settings do, from three below the original's step (index 0) to three above it. Chosen by
// counting many galaxies (docs/design/map-generator-options.md).
constexpr std::size_t kMiddle = 3;
using Steps = std::array<int, 2 * kMiddle + 1>;
constexpr int at_step(const Steps& steps, int step) noexcept {
    return steps.at(static_cast<std::size_t>(std::clamp(step, -3, 3) + static_cast<int>(kMiddle)));
}
// Rows the roll for the bodies of a star moves in its table, and how many bodies come on top.
constexpr Steps kPlanetRows{-8, -5, -3, 0, 3, 6, 9};
constexpr Steps kMoreBodies{0, 0, 0, 0, 0, 0, 1};
// Of 100 systems, how many more (or fewer) than usual hold nothing special.
constexpr Steps kNothingSpecial{33, 25, 18, 0, -24, -38, -54};
// Space monsters in percent of the number the original gives a galaxy of that size and difficulty (#1696, #1760).
constexpr Steps kMonsterPercent{15, 35, 60, 100, 175, 250, 400};

// How much wider a shape is than the original's map of the same area, and as much lower, in the order of GalaxyShape:
// 1.27, 1.82, 2.48 and 3.87 : 1. Its square is how many more stars the shape has. `columns`: the pixels the map has in
// a window of that shape (kShapeColumns).
struct ShapeFactor {
    int num;
    int den;
    int columns;
};
constexpr std::array<ShapeFactor, 4> kShapeFactors{
    {{1, 1, kShapeColumns[0]}, {6, 5, kShapeColumns[1]}, {7, 5, kShapeColumns[2]}, {7, 4, kShapeColumns[3]}}};

std::int64_t isqrt(std::int64_t v);

// The map of `d` as wide as the shape says and as high as before (fit_window gives it its form): the area, the stars,
// the columns of the grid and the planet limit grow alike, so everything stands as far apart (#1430). `even` becomes
// the original's shape of that area, so that the homes spread over the whole map.
void widen(GalaxyDimensions& d, const ShapeFactor& f) {
    const int num = f.num * f.num, den = f.den * f.den;
    const int before = d.stars;
    d.stars_wanted = (d.stars * num + den / 2) / den;
    d.stars = std::min(d.stars_wanted, kMostStars);
    d.cols = (d.cols * num + den / 2) / den;
    d.extent_x = d.extent_x * num / den;
    d.even_x = d.even_x * f.num / f.den;
    d.even_y = d.even_y * f.num / f.den;
    if (d.stars < d.stars_wanted) {
        // Both sides shrink with the root of the stars that are missing, in thousandths.
        const auto root = [](int v) {
            int r = 0;
            while ((r + 1) * (r + 1) <= v) {
                ++r;
            }
            return r;
        };
        const int part = root(1'000'000 / d.stars_wanted * d.stars);
        for (int* side : {&d.extent_x, &d.extent_y, &d.even_x, &d.even_y, &d.cols}) {
            *side = *side * part / 1000;
        }
    }
    d.rows = (d.stars + d.cols - 1) / d.cols;
    d.planet_limit = d.planet_limit * d.stars / before;
}

// Gives the widened map `d` the form of the window it is made for (#1683): it fills that window exactly at a whole
// scale. The stars keep the room they have in the original's shape, where the map reaches about 25 pixels beyond the
// outermost ones, at the scale of the placement. Here the scale of the window says how far it reaches (`edge`, the same
// on all four sides): the closest one is taken that leaves at least 20 pixels, so that no star comes near the frame.
void fit_window(GalaxyDimensions& d, int columns) {
    constexpr std::int64_t kLines = kShapeLines;
    constexpr std::int64_t kUsual = 25, kLeastShown = 20, kLeastEdge = 22;
    const std::int64_t area = std::int64_t{d.extent_x} * d.extent_y;
    const int before = std::max(d.extent_x, 1);
    for (std::int64_t scale = 1;; ++scale) {
        const std::int64_t wide = columns * scale / 10, high = kLines * scale / 10;
        const std::int64_t longer = wide - high;
        // A height that gives the area together with one that is longer by as much as the window is.
        const std::int64_t usual_high = (isqrt(longer * longer + 4 * area) - longer) / 2;
        const std::int64_t stars_high = usual_high - 2 * kUsual * d.scale / 10;
        const std::int64_t edge = (high - stars_high) / 2;
        if (edge * 10 >= kLeastShown * scale && edge * 10 >= kLeastEdge * d.scale) {
            d.extent_x = static_cast<int>(wide);
            d.extent_y = static_cast<int>(high);
            d.edge = static_cast<int>(edge);
            break;
        }
    }
    d.cols = std::max((d.cols * d.extent_x + before / 2) / before, 1);
    d.rows = (d.stars + d.cols - 1) / d.cols;
}
}  // namespace

namespace {
// Empires a galaxy holds, by size and step of the star count; then the same with the stars on the next smaller map.
// Measured (tests/content/empires_held_test.cpp): every one of 1000 seeds gave a map within 50 tries, not so with one
// more. Only the smallest galaxy would hold 9; it stays at eight (S59). With fewer stars there are at least 2.5 of them
// for an empire, as in the smallest galaxy of the original with eight, and every home has its neighbour.
using HeldBySize = std::array<std::array<std::uint8_t, kStarPercents.size()>, kGalaxySizes>;
constexpr HeldBySize kHeld{{{3, 6, 8, 10, 13, 13, 13, 13},
                            {7, 10, 13, 13, 13, 13, 13, 13},
                            {10, 13, 13, 13, 13, 13, 13, 13},
                            {13, 13, 13, 13, 13, 13, 13, 13}}};
constexpr HeldBySize kHeldCluster{{{3, 6, 8, 10, 13, 13, 13, 13},
                                   {7, 10, 11, 13, 13, 13, 13, 13},
                                   {10, 13, 13, 13, 13, 13, 13, 13},
                                   {13, 13, 13, 13, 13, 13, 13, 13}}};
}  // namespace

// The most empires a galaxy of this size holds. A wide one has 1.44 to 3.06 times the room and stars and holds as many
// as one with that many stars (measured in the same way); the wide shapes of before have no more room. Homes closer
// together (GalaxyOptions::home_distance) do not raise the number.
int most_empires(std::uint8_t size, const GalaxyOptions& options) noexcept {
    const HeldBySize& held = options.star_cluster ? kHeldCluster : kHeld;
    int percent = options.stars_percent;
    if (options.wide() && !options.shape_same_stars) {
        const ShapeFactor& f = kShapeFactors.at(static_cast<std::size_t>(options.shape));
        // 1.44 times counts as one and a half.
        percent = percent * f.num * f.num * (percent < 100 ? 100 : 105) / (f.den * f.den * 100);
    }
    return held[std::min<std::size_t>(size, kGalaxySizes - 1)][star_step(percent)];
}

// The galaxy of a new game of size 0..3: star count, placement grid, map extent and table sizes.
GalaxyDimensions galaxy_dimensions(const GalaxyRules& rules, std::uint8_t size, const GalaxyOptions& options,
                                   bool shape_as_high) {
    const auto& row = rules.size.at(size < kGalaxySizes ? size : kGalaxySizes - 1);
    GalaxyDimensions d;
    d.stars = row[0];
    d.cols = row[1];
    d.rows = row[2];
    d.extent_x = row[3];
    d.extent_y = row[4];
    d.scale = row[5];
    d.whole_scale = d.scale;
    d.planet_limit = rules.planet_limit;
    const bool cluster = options.star_cluster && size > 0;  // the smallest size has no smaller map
    if (cluster) {
        const auto& smaller = rules.size.at((size < kGalaxySizes ? size : kGalaxySizes - 1) - 1U);
        d.extent_x = smaller[3];
        d.extent_y = smaller[4];
        d.whole_scale = smaller[5];
        d.scale = std::max(smaller[5] * 3 / 4, 1);  // the scale is divided by
    }
    const std::size_t step_number = star_step(options.stars_percent);
    const int percent = kStarPercents.at(step_number);
    const bool more_stars = percent > 100;
    if (percent != 100) {
        // Placement keeps the row's scale, so the stars keep the original's spacing in map pixels.
        const StarStep& step = kStarStepFactors.at(step_number);
        d.stars = std::max(d.stars * percent / 100, 1);  // a mod may have a size with one star
        d.extent_x = d.extent_x * step.sides / 10;
        d.extent_y = d.extent_y * step.sides / 10;
        d.whole_scale = (d.whole_scale * step.sides + 9) / 10;
        d.cols = (d.cols * step.columns + 999) / 1000;
        d.rows = (d.stars + d.cols - 1) / d.cols;
        // Fewer stars leave the limit: it is what the table of the colonies holds.
        d.planet_limit = d.planet_limit * std::max(percent, 100) / 100;
    }
    d.even_x = d.extent_x;
    d.even_y = d.extent_y;
    d.stars_wanted = d.stars;
    if (options.wide()) {
        const ShapeFactor& f = kShapeFactors.at(static_cast<std::size_t>(options.shape));
        if (options.shape_same_stars) {
            d.extent_x = d.extent_x * f.num / f.den;
            d.extent_y = d.extent_y * f.den / f.num;
        } else {
            widen(d, f);
            if (!shape_as_high) {
                fit_window(d, f.columns);
            }
        }
        // The whole map must fit into 506 x 400 pixels; a wider window shows it larger (ui::whole_scale_for).
        d.whole_scale = std::max((d.extent_x * 10 + 505) / 506, (d.extent_y * 10 + 399) / 400);
    }
    // The original's map is 506 x 400 pixels whatever the size row says (the rows are made to fill it); the larger
    // map is its extent at the placement scale.
    d.map_width = 506;
    d.map_height = 400;
    if ((more_stars || cluster || options.wide()) && d.scale > 0) {
        d.map_width = d.extent_x * 10 / d.scale;
        d.map_height = d.extent_y * 10 / d.scale;
    }
    // A wide map always has a slot more than the original's table, so that no save of it can pass for an original one;
    // so has one whose size only the numbers of a mod give.
    const bool more_slots = options.wide() || !fits_original_tables(d.extent_x, d.extent_y, d.whole_scale);
    d.star_slots = std::max(kOriginalStarSlots + (more_slots ? 1 : 0), d.stars + 1);
    d.planet_slots = d.star_slots * kOrbitsPerStar;
    OPENMOO2_LOG_TRACE(
        "sim", "galaxy dimensions: size {}, {} stars, grid {}x{}, extent {}x{}, scale {}, planet limit {}",
        static_cast<int>(size), d.stars, d.cols, d.rows, d.extent_x, d.extent_y, d.scale, d.planet_limit);
    return d;
}
namespace {

constexpr int kStarRec = 0x71;
constexpr int kPlanetRec = 0x11;
constexpr std::uint64_t kDrawLimit = 50'000'000;  // an endless retry loop (odd rule values) ends as an error

// star record fields (offsets as in the save, docs/re/formats/save.md)
constexpr int S_X = 0x0F, S_Y = 0x11, S_SIZE = 0x13, S_OWNER = 0x14, S_PICTURE = 0x15, S_CLASS = 0x16;
constexpr int S_ARTIFACT_FLAG = 0x70;  // set when an empire has a colony at a star with the artifacts special
constexpr int S_BLOCKED = 0x1F, S_SPECIAL = 0x28, S_WORMHOLE = 0x29, S_VISITED = 0x33, S_FLAGS8 = 0x42, S_ORBITS = 0x4A,
              S_WORDS8 = 0x54, S_SAVED_SPECIAL = 0x64, S_IN_NEBULA = 0x6F;
// planet record fields
constexpr int P_COLONY = 0, P_STAR = 2, P_ORBIT = 3, P_KIND = 4, P_SIZE = 5, P_GRAVITY = 6, P_ZONE = 7, P_CLIMATE = 8,
              P_PICTURE = 9, P_MINERALS = 10, P_FOOD = 11, P_FARMS = 13, P_SPECIAL = 15;

constexpr int BLACK_HOLE = 6;
constexpr int KIND_ASTEROIDS = 1, KIND_GAS_GIANT = 2, KIND_PLANET = 3;
constexpr int SPECIAL_WORMHOLE = 1, SPECIAL_HERO = 8, SPECIAL_MONSTER = 9, SPECIAL_ARTIFACTS = 10, SPECIAL_ORION = 11,
              SPECIAL_SPLINTER = 7;
constexpr int LEADER_OFFERED = 4;  // leader state
constexpr int CLIMATE_TERRAN = 8, CLIMATE_OCEAN = 5, CLIMATE_GAIA = 9;

struct GenError : std::runtime_error {
    using std::runtime_error::runtime_error;
};
// Every map a game with more than 8 empires may try had too little room.
struct NoPlaceError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// A loop whose end depends on the rule tables did not end.
struct EndlessError : std::runtime_error {
    using std::runtime_error::runtime_error;
};
// Counts the rounds of such a loop (#937). With the shipped tables each ends after a few rounds; the limits are far
// above the most ever counted (docs/re/galaxy-generator.md "Loops and their limits"), so they change no galaxy. A
// player's own tables that reach one are named in the error, where the program would have stood still.
class TableLoop {
public:
    TableLoop(std::string_view site, std::uint64_t limit, std::string_view tables)
        : guard_(site, limit), site_(site), limit_(limit), tables_(tables) {}
    void step() {
        if (!guard_.step()) {
            throw EndlessError(std::format("no end after {} tries, look at the rule tables {}", limit_, tables_));
        }
        if (guard_.steps() == limit_ / 100) {  // never seen with the shipped tables
            OPENMOO2_LOG_DEBUG("sim", "{}: {} tries, a hundredth of the limit (tables {})", site_, guard_.steps(),
                               tables_);
        }
    }
    [[nodiscard]] std::uint64_t steps() const noexcept { return guard_.steps(); }

private:
    core::LoopGuard guard_;
    std::string_view site_;
    std::uint64_t limit_;
    std::string_view tables_;
};
// For the loops that draw one number a round; the loops that make stars or maps anew have limits of their own.
constexpr std::uint64_t kDraws = 1'000'000;

// int to size_t index.
std::size_t uz(int v) {
    return static_cast<std::size_t>(v);
}
// C++ truncates toward zero like the original. By 0, which only changed rule tables could lead to: 0.
std::int64_t c_div(std::int64_t a, std::int64_t b) {
    return b == 0 ? 0 : a / b;
}
// The low 16 bits as a signed number (the original's word arithmetic).
int s16(std::int64_t v) {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(v & 0xFFFF));
}

// Integer square root, rounded down; 0 for v <= 0.
std::int64_t isqrt(std::int64_t v) {
    if (v <= 0) {
        return 0;
    }
    std::int64_t r = 0;
    for (std::int64_t bit = std::int64_t{1} << 31; bit != 0; bit >>= 1) {
        if ((r + bit) * (r + bit) <= v) {
            r += bit;
        }
    }
    return r;
}
// The original's square root: results stop at 16 bits.
std::int64_t isqrt_capped(std::int64_t v) {
    return v >= 0xFFFE0001LL ? 0xFFFF : isqrt(v);
}

// The C library's qsort (shell sort below 16 elements, else a 3-way partition with a median-of-3 / ninther pivot), so
// that equal keys end in the same order as in the original.
using Pair = std::pair<int, int>;
void watcom_qsort(std::vector<Pair>& items, const std::function<int(const Pair&, const Pair&)>& cmp,
                  bool pivot_in_place) {
    const auto at = [&items](int i) -> Pair& { return items[uz(i)]; };
    const auto med3 = [&](int a, int b, int c) {
        if (cmp(at(a), at(b)) > 0) {
            if (cmp(at(a), at(c)) <= 0) {
                return a;
            }
            return cmp(at(b), at(c)) > 0 ? b : c;
        }
        if (cmp(at(a), at(c)) >= 0) {
            return a;
        }
        return cmp(at(b), at(c)) > 0 ? c : b;
    };
    const auto vecswap = [&](int a, int b, int k) {
        for (int i = 0; i < k; ++i) {
            std::swap(at(a + i), at(b + i));
        }
    };
    std::function<void(int, int)> sort = [&](int lo, int n) {
        while (n > 1) {
            if (n < 16) {
                for (const int gap : {3, 1}) {
                    for (int p1 = lo + gap; p1 < lo + n; p1 += gap) {
                        int p2 = p1;
                        while (p2 > lo && cmp(at(p2 - gap), at(p2)) > 0) {
                            std::swap(at(p2), at(p2 - gap));
                            p2 -= gap;
                        }
                    }
                }
                return;
            }
            int mid = lo + (n >> 1);
            if (n > 29) {
                int p1 = lo;
                int p2 = lo + n - 1;
                if (n > 42) {
                    const int s = n >> 3;
                    p1 = med3(p1, p1 + s, p1 + 2 * s);
                    mid = med3(mid - s, mid, mid + s);
                    p2 = med3(p2 - 2 * s, p2 - s, p2);
                }
                mid = med3(p1, mid, p2);
            }
            Pair held{};
            if (pivot_in_place) {
                std::swap(at(lo), at(mid));
            } else {
                held = at(mid);
            }
            const auto pv = [&]() -> const Pair& { return pivot_in_place ? at(lo) : held; };
            int pa = lo;
            int pb = lo;
            int pc = lo + n - 1;
            int pd = lo + n - 1;
            for (;;) {
                while (pb <= pc) {
                    const int c = cmp(at(pb), pv());
                    if (c > 0) {
                        break;
                    }
                    if (c == 0) {
                        std::swap(at(pa), at(pb));
                        ++pa;
                    }
                    ++pb;
                }
                while (pb <= pc) {
                    const int c = cmp(at(pc), pv());
                    if (c < 0) {
                        break;
                    }
                    if (c == 0) {
                        std::swap(at(pc), at(pd));
                        --pd;
                    }
                    --pc;
                }
                if (pb > pc) {
                    break;
                }
                std::swap(at(pb), at(pc));
                ++pb;
                --pc;
            }
            const int pn = lo + n;
            int s = std::min(pa - lo, pb - pa);
            vecswap(lo, pb - s, s);
            s = std::min(pd - pc, pn - pd - 1);
            vecswap(pb, pn - s, s);
            const int r = pb - pa;
            s = pd - pc;
            if (r > 1) {
                sort(lo, r);
            }
            lo = pn - s;
            n = s;
        }
    };
    sort(0, static_cast<int>(items.size()));
}

// > 0 when P and Q lie on the same side of the line (x1,y1)-(x2,y2), < 0 on opposite sides, 0 if P is on it.
std::int64_t side(std::int64_t px, std::int64_t py, std::int64_t qx, std::int64_t qy, std::int64_t x1, std::int64_t y1,
                  std::int64_t x2, std::int64_t y2) {
    const std::int64_t d = (x2 - x1) * (py - y1) - (y2 - y1) * (px - x1);
    if (d == 0) {
        return 0;
    }
    const std::int64_t e = (x2 - x1) * (qy - y1) - (y2 - y1) * (qx - x1);
    return d > 0 ? e : -e;
}

// Does the segment (x1,y1)-(x2,y2) pass within r of (cx, cy)? Integer test of the original, including its halving of
// all values when the products would overflow 32 bits.
bool lane_near(std::int64_t cx, std::int64_t cy, std::int64_t r, std::int64_t x1, std::int64_t y1, std::int64_t x2,
               std::int64_t y2) {
    std::int64_t a = 0;
    std::int64_t b = 0;
    std::int64_t val = 0;
    std::int64_t r2 = 0;
    bool near = false;
    for (;;) {
        a = y1 - y2;
        b = x2 - x1;
        const std::int64_t c = -(x2 * a + y2 * b);
        val = a * cx + b * cy + c;
        const std::int64_t absval = std::llabs(val);
        const std::int64_t l2 = a * a + b * b;
        r2 = r * r;
        if (r2 == 0 || 0xFFFFFFFFLL / r2 >= l2) {
            near = absval <= 0xFFFF && absval * absval <= r2 * l2;
            break;
        }
        if (absval <= 0xFFFF) {
            near = true;
            break;
        }
        const std::int64_t q = isqrt_capped(l2);
        if (absval <= r * q) {
            near = true;
            break;
        }
        if ((q + 1) * r < absval) {
            break;
        }
        cx /= 2;
        cy /= 2;
        r /= 2;
        x1 /= 2;
        y1 /= 2;
        x2 /= 2;
        y2 /= 2;
    }
    if (!near) {
        return false;
    }
    if (val == 0) {
        if (x1 < x2) {
            return x1 <= cx && cx <= x2;
        }
        if (x2 < x1) {
            return x2 <= cx && cx <= x1;
        }
        if (y1 <= y2) {
            return y1 <= cy && cy <= y2;
        }
        return y2 <= cy && cy <= y1;
    }
    std::int64_t pa = a;
    std::int64_t pb = b;
    core::LoopGuard guard{"galaxy.lane_test", 100000};
    while (pa * pa + pb * pb <= r2) {
        pa += a;
        pb += b;
        if (!guard.step()) {
            throw GenError("lane test does not end (two stars at the same place)");
        }
    }
    std::int64_t px = cx + pa;
    std::int64_t py = cy + pb;
    if (side(px, py, cx, cy, x1, y1, x2, y2) > 0) {
        px = cx - pa;
        py = cy - pb;
    }
    return side(x1, y1, x2, y2, px, py, cx, cy) <= 0;
}

// A step of `step` units along the longer axis from (x1, y1) toward (x2, y2), the other axis in proportion.
std::pair<int, int> step_toward(int x1, int y1, int x2, int y2, int step) {
    const int dy_t = s16(y2 - y1);
    const int dx_t = s16(x2 - x1);
    if (std::abs(dx_t) < std::abs(dy_t)) {
        const int dy = (dy_t < 0 ? -1 : 1) * step;
        return {s16(c_div(static_cast<std::int64_t>(dy) * dx_t, dy_t)), dy};
    }
    const int dx = (dx_t < 0 ? -1 : 1) * step;
    return {dx, s16(c_div(static_cast<std::int64_t>(dx) * dy_t, dx_t))};
}

// The seed as the log names it.
std::string seed_told(const GalaxySettings& settings) {
    return settings.draws != nullptr ? "none" : std::to_string(settings.seed);
}

// One generator run. Stars and planets are kept as byte records in the save's layout.
class Generator {
public:
    Generator(const GalaxyRules& rules, const GalaxyInputs& in, const GalaxySettings& cfg)
        : R(rules), in_(in), cfg_(cfg), lay_(layout_for_slots(cfg.players)), rng_(cfg.seed) {
        rng_.set_draws(cfg.draws);
        dims_ = galaxy_dimensions(rules, cfg.size, cfg.options, cfg.shape_as_high);
        star_total_ = dims_.stars;
        cols_ = dims_.cols;
        rows_ = dims_.rows;
        ext_x_ = dims_.extent_x;
        ext_y_ = dims_.extent_y;
        scale_ = dims_.scale;
        star_slots_ = dims_.star_slots;
        planet_slots_ = dims_.planet_slots;
        stars_.assign(uz(star_slots_ * kStarRec), 0);
        planets_.assign(uz(planet_slots_ * kPlanetRec), 0);
        if (star_slots_ > kOriginalStarSlots) {
            lane_ext_.assign(uz(star_slots_ * star_slots_), 0);
        }
        races_ = cfg.races;
        if (races_.empty()) {
            races_.assign(cfg.players, RaceTraits{});
        }
        home_planets_.assign(cfg.players, -1);
        food_worlds_.assign(uz(lay_.slots), -1);
        leader_state_.assign(67, -1);
        if (!cfg.leaders.empty()) {
            leader_state_.assign(cfg.leaders.begin(), cfg.leaders.end());
        }
        name_index_.assign(uz(star_slots_), -1);
    }

    // All steps in the original's order; the order decides which number each random draw gets.
    GeneratedGalaxy run() {
        rng_.set_seed(cfg_.seed);
        bool first = true;
        // Stars and home worlds are made again until a home star group is found: without a limit in the original, with
        // more than 8 empires kMostTries times.
        for (int tries = 1;; ++tries) {
            homes_loop_.step();
            universe(first);
            first = false;
            if (wide() ? home_worlds_or_none() : home_worlds()) {
                tries_ = tries;
                break;
            }
            if (wide() && tries >= kMostTries) {
                throw NoPlaceError(std::string{kNoPlaceForHomes});
            }
            OPENMOO2_LOG_TRACE("sim",
                               "galaxy: no home star group for {} players, the universe is made again (draws {})",
                               static_cast<int>(cfg_.players), rng_.calls());
        }
        limit_planets(dims_.planet_limit);
        if (open_promise()) {
            keep_neighbour_promises();
        }
        if (scarce()) {
            feed_homes();
        }
        // Black holes count as visited.
        for (int s = 0; s < star_total_; ++s) {
            if (cls(s) == BLACK_HOLE) {
                sset(s, S_VISITED, 0xFF);
            }
        }
        if (cfg_.tech == 2) {
            advanced_colonies();
        }
        place_monsters();
        monsters_into_ships();
        wormholes();
        if (cfg_.options.fix_lone_wormhole) {
            clear_lone_wormholes();
        }
        // The leaders offered at an advanced start are drawn here.
        if (cfg_.leader_offers) {
            offers_ = cfg_.leader_offers(rng_);
            for (const auto& [leader, empire] : offers_) {
                leader_state_.at(uz(leader)) = LEADER_OFFERED;
            }
        }
        maroon_heroes();
        block_lanes(R.lane_block_radius);
        // Which stars lie in a nebula.
        for (int s = star_total_ - 1; s >= 0; --s) {
            const bool inside = cfg_.options.fix_nebula_mark ? looks_inside(x(s), y(s)) : in_nebula(x(s), y(s));
            sset(s, S_IN_NEBULA, inside ? 1 : 0);
        }
        settle_colony_stars();
        // Home star owner marks.
        for (int s = 0; s < star_total_;
             ++s) {  // at the home star name prompt only the first player's home keeps its mark
            sset(s, S_OWNER, 0xFF);
        }
        if (home_planets_[0] > -1) {
            sset(pget(home_planets_[0], P_STAR), S_OWNER, 0);
        }
        rng_after_ = rng_.seed();
        rng_.set_seed(cfg_.seed);
        OPENMOO2_LOG_TRACE("sim", "galaxy built: seed {}, {} stars, {} bodies, {} colonies, {} wormholes, {} draws",
                           seed_told(cfg_), star_total_, bodies_used_, colonies_.size(), wormhole_count_, rng_.calls());
        return result();
    }

private:
    const GalaxyRules& R;
    const GalaxyInputs& in_;
    const GalaxySettings& cfg_;
    const EmpireLayout& lay_;  // the codes of this game: for 8 empires or for 13
    Rng rng_;
    GalaxyDimensions dims_{};
    int star_total_ = 0, cols_ = 0, rows_ = 0, ext_x_ = 0, ext_y_ = 0, scale_ = 0;
    int star_slots_ = kOriginalStarSlots, planet_slots_ = kOriginalStarSlots * kOrbitsPerStar;
    std::vector<std::uint8_t> stars_, planets_;
    // Lane marks of the stars from kOriginalStarSlots on ([i * star_slots_ + j]); empty for the original's sizes.
    std::vector<std::uint8_t> lane_ext_;
    int bodies_used_ = 0;
    std::vector<Nebula> nebulae_;
    std::array<Nebula, 4> nebula_slots_{};  // not cleared between the passes
    std::vector<int> name_order_, name_index_;
    std::vector<std::pair<int, int>> colonies_;
    std::vector<int> home_list_, home_planets_, food_worlds_;
    std::vector<RaceTraits> races_;
    int passes_ = 0;
    int tries_ = 0;  // universes made until every empire had a home
    // Maps without room for the homes; and the most maps for the stars and rounds of reach one of them needed.
    TableLoop homes_loop_{"galaxy.homes", kMostMaps, "galaxy.home_min_distance_sq, galaxy.size"};
    std::uint64_t star_maps_ = 0, reach_rounds_ = 0;
    int companion_ = 0;
    bool make_food_ = false;
    int wormhole_count_ = 0, hero_count_ = 0, monster_count_ = 0;
    int monster_ships_ = 0;  // ship records the monsters and the Orion guardian take in the ship table
    std::vector<std::pair<int, int>> monster_list_;  // (star, owner code), in ship table order
    std::vector<int> leader_state_;
    std::vector<std::pair<int, int>> stranded_;
    std::vector<std::pair<std::int32_t, std::int32_t>> offers_;
    std::uint32_t rng_after_ = 0;

    // Working data of the advanced start's colony step, per empire (docs/re/advanced-start.md).
    struct AdvRec {  // one listed planet (the original's 10-byte record)
        std::int32_t flag = 0, extra = 0, worth = 0, planet = -1, mark = 0;
    };
    struct AdvEmpire {
        int count = 0, selected = 0, far = 0;
        std::vector<std::uint8_t> listed;
        std::vector<int> star_id;
        std::vector<int> star_dist;
        std::vector<AdvRec> recs;
        AdvEmpire(int star_slots, int planet_slots)
            : listed(uz(planet_slots), 0),
              star_id(uz(star_slots), -1),
              star_dist(uz(star_slots), 9999),
              recs(uz(planet_slots)) {}
    };
    std::vector<AdvEmpire> adv_;
    std::vector<std::vector<int>> adv_dist_;
    std::vector<int> adv_flag_, adv_owner_;

    // ---- random numbers ----------------------------------------------------------------------------------------
    // A random number 1..n; throws when n <= 0 or the draw limit is passed.
    int rnd(int n) {
        if (n <= 0) {
            throw GenError("random draw with range " + std::to_string(n));
        }
        if (rng_.calls() > kDrawLimit) {
            throw GenError("the generator does not end (more than 50 million draws): check the rule tables");
        }
        return static_cast<int>(rng_.rnd(static_cast<std::uint32_t>(n)));
    }
    // rnd(sum of weights), first index whose weight is >= the remaining value; -1 if the sum is 0
    template <class C>
    int weighted(const C& weights) {
        std::int64_t total = 0;
        for (const auto w : weights) {
            total += w;
        }
        if (total == 0) {
            return -1;
        }
        std::int64_t r = rnd(static_cast<int>(total));
        std::size_t i = 0;
        while (weights.at(i) < r) {
            r -= weights[i];
            ++i;
        }
        return static_cast<int>(i);
    }

    // Byte and word fields of the star and planet records (S_* and P_* offsets).
    // ---- record access -----------------------------------------------------------------------------------------
    int sget(int s, int off) const { return stars_.at(uz(s * kStarRec + off)); }
    int sget_signed(int s, int off) const { return static_cast<std::int8_t>(sget(s, off)); }
    // The wormhole partner byte, 0xFF = none (-1); unsigned, so a larger galaxy's stars from 128 on stay stars (the
    // same as the signed read for the original's 72 slots).
    int wormhole_of(int s) const { return sget(s, S_WORMHOLE) == 0xFF ? -1 : sget(s, S_WORMHOLE); }
    void sset(int s, int off, int v) { stars_.at(uz(s * kStarRec + off)) = static_cast<std::uint8_t>(v & 0xFF); }
    int sw(int s, int off) const {
        const std::size_t i = uz(s * kStarRec + off);
        return static_cast<std::int16_t>(static_cast<std::uint16_t>(stars_.at(i) | (stars_.at(i + 1) << 8)));
    }
    void sws(int s, int off, int v) {
        const std::size_t i = uz(s * kStarRec + off);
        stars_.at(i) = static_cast<std::uint8_t>(v & 0xFF);
        stars_.at(i + 1) = static_cast<std::uint8_t>((v >> 8) & 0xFF);
    }
    int orbit(int s, int o) const { return sw(s, S_ORBITS + 2 * o); }
    void set_orbit(int s, int o, int p) { sws(s, S_ORBITS + 2 * o, p); }
    int pget(int p, int off) const { return planets_.at(uz(p * kPlanetRec + off)); }
    void pset(int p, int off, int v) { planets_.at(uz(p * kPlanetRec + off)) = static_cast<std::uint8_t>(v & 0xFF); }
    void pset_word(int p, int off, int v) {
        pset(p, off, v);
        pset(p, off + 1, v >> 8);
    }
    int pget_word(int p, int off) const {
        return static_cast<std::int16_t>(static_cast<std::uint16_t>(pget(p, off) | (pget(p, off + 1) << 8)));
    }
    // Star class and position (galaxy units).
    int cls(int s) const { return sget(s, S_CLASS); }
    int x(int s) const { return sw(s, S_X); }
    int y(int s) const { return sw(s, S_Y); }
    int px(int v) const {
        return static_cast<int>(c_div(static_cast<std::int64_t>(v) * 10, scale_));
    }  // units -> map pixels
    int gx(int v) const {
        return static_cast<int>(c_div(static_cast<std::int64_t>(s16(v)) * scale_, 10));
    }  // pixels -> units
    // Distance in parsecs (30 units each), rounded up.
    int parsecs(int a, int b) const { return parsecs_xy(x(a), y(a), x(b), y(b)); }
    static int parsecs_xy(int x1, int y1, int x2, int y2) {
        const std::int64_t d2 =
            static_cast<std::int64_t>(x1 - x2) * (x1 - x2) + static_cast<std::int64_t>(y1 - y2) * (y1 - y2);
        std::int64_t q = isqrt_capped(d2 / 900);
        while (q * q * 900 < d2) {
            ++q;
        }
        return static_cast<int>(q);
    }
    std::int64_t dist2(int a, int b) const {
        return static_cast<std::int64_t>(x(a) - x(b)) * (x(a) - x(b)) +
               static_cast<std::int64_t>(y(a) - y(b)) * (y(a) - y(b));
    }
    // Star size 0..2 from a roll 0..9.
    static int star_size_from(int r) { return r < 3 ? 0 : (r < 7 ? 1 : 2); }

    // ---- universe ----------------------------------------------------------------------------------------------
    // Names, nebulae and stars until every star can be reached; repeats the placement when it fails.
    void universe(bool first) {
        passes_ = 0;
        TableLoop stars{"galaxy.stars", kMostMaps, "galaxy.size, galaxy.placement, galaxy.star_box"};
        TableLoop reach{"galaxy.reach", kMostMaps,
                        "galaxy.lane_join_parsecs, galaxy.lane_block_radius, galaxy.star_class_weights"};
        for (;;) {
            ++passes_;
            stars.step();
            shuffle_names();
            if (first) {
                rng_.set_seed(cfg_.seed);
                first = false;
            }
            nebula_count();
            if (!nebulae_.empty()) {
                place_nebulae();
                std::copy_n(nebulae_.begin(), std::min(nebulae_.size(), nebula_slots_.size()), nebula_slots_.begin());
            }
            reset_tables();
            if (place_stars(true, true)) {
                OPENMOO2_LOG_TRACE("sim", "galaxy: star placement failed, pass {} starts over", passes_);
                continue;  // placement failed: start over (names are shuffled again)
            }
            for (int i = 0; i < star_total_; ++i) {
                star_contents(i);
            }
            for (;;) {
                reach.step();
                if (!nebulae_.empty()) {
                    fix_black_holes();
                }
                block_lanes(R.lane_block_radius);
                // Fewer stars on a large map (#1693): after every hundred maps in vain a way may be a parsec longer.
                const int longer = cfg_.options.stars_percent < 100 ? static_cast<int>((reach.steps() - 1) / 100) : 0;
                if (connected(R.lane_join_parsecs + longer)) {
                    break;
                }
                place_stars(false, false);
            }
            star_maps_ = std::max(star_maps_, stars.steps());
            reach_rounds_ = std::max(reach_rounds_, reach.steps());
            OPENMOO2_LOG_TRACE("sim", "galaxy universe: {} passes, {} nebulae, {} bodies", passes_, nebulae_.size(),
                               bodies_used_);
            return;
        }
    }

    // Empties the star and planet tables and their counters.
    void reset_tables() {
        bodies_used_ = 0;
        std::fill(planets_.begin(), planets_.end(), std::uint8_t{0});
        std::fill(stars_.begin(), stars_.end(), std::uint8_t{0});
        wormhole_count_ = hero_count_ = 0;
        monster_count_ = 0;
    }

    // Shuffles the order in which the stars take names (n draws of two places).
    void shuffle_names() {
        const int n = static_cast<int>(in_.star_names.size());
        name_order_.resize(uz(n));
        for (int i = 0; i < n; ++i) {
            name_order_[uz(i)] = i;
        }
        for (int k = 0; k < n; ++k) {
            const int a = rnd(n) - 1;
            const int b = rnd(n) - 1;
            if (a != b) {
                std::swap(name_order_[uz(a)], name_order_[uz(b)]);
            }
        }
    }

    // How many nebulae, by galaxy size.
    void nebula_count() {
        const auto& nc = R.nebula_count.at(cfg_.size);
        const int n = cfg_.options.no_nebulae ? 0 : rnd(nc[0]) + nc[1];
        nebulae_.assign(uz(std::max(n, 0)), Nebula{});
    }

    // Kind and place of each nebula; after 100 attempts only one is kept.
    void place_nebulae() {
        const int count = static_cast<int>(nebulae_.size());
        std::vector<int> kinds;
        for (int i = 0; i < count; ++i) {
            int kind = rnd(12) - 1;
            while (cfg_.options.distinct_nebula_kinds && i < 12 &&
                   std::find(kinds.begin(), kinds.end(), kind) != kinds.end()) {
                kind = rnd(12) - 1;  // the original's own check reads an array nothing has filled and never rejects
            }
            kinds.push_back(kind);
        }
        int margin = 20;
        const int dx_min = margin + px(165);
        const int dy_min = margin + px(130);
        const int y_end = dims_.map_height - px(130);
        const int x_end = dims_.map_width - px(165);
        int attempt = 0;
        for (;;) {
            ++attempt;
            if (attempt > 100) {
                OPENMOO2_LOG_TRACE("sim", "galaxy: the nebulae do not fit after 100 attempts, one is kept (of {})",
                                   count);
                nebulae_.resize(1);
                return;
            }
            const int nx = rnd(dims_.map_width - in_.nebula_width);
            const int ny = rnd(dims_.map_height - in_.nebula_height);
            nebulae_[0] = Nebula{static_cast<std::uint16_t>(gx(nx)), static_cast<std::uint16_t>(gx(ny)),
                                 static_cast<std::uint8_t>(kinds[0])};
            if (count <= 1) {
                return;
            }
            const std::int64_t min_d2 = static_cast<std::int64_t>(dx_min + margin) * (dx_min + margin) +
                                        static_cast<std::int64_t>(dy_min + margin) * (dy_min + margin);
            const auto points = far_points(nx, ny, 10, 10, x_end, y_end, min_d2, 30000);
            if (count > static_cast<int>(points.size())) {
                margin -= 10;
                continue;
            }
            std::vector<Pair> chosen{{nx, ny}};
            for (const auto& p : points) {
                if (chosen.size() >= 10000) {
                    break;
                }
                bool ok = true;
                for (const auto& q : chosen) {
                    const std::int64_t ddx = p.first - q.first;
                    const std::int64_t ddy = p.second - q.second;
                    if (!(p == q || ddx * ddx + ddy * ddy >= min_d2)) {
                        ok = false;
                        break;
                    }
                }
                if (ok) {
                    chosen.push_back(p);
                }
            }
            if (count > static_cast<int>(chosen.size())) {
                if (attempt % 20 == 0) {
                    margin -= 10;
                }
                continue;
            }
            std::vector<int> weights(chosen.size(), 1);
            for (int s = 0; s < count; ++s) {
                const int k = weighted(weights);
                nebulae_[uz(s)] = Nebula{static_cast<std::uint16_t>(gx(chosen[uz(k)].first)),
                                         static_cast<std::uint16_t>(gx(chosen[uz(k)].second)),
                                         static_cast<std::uint8_t>(kinds[uz(s)])};
                weights[uz(k)] = 0;
            }
            return;
        }
    }

    // Swaps n * 3 / 2 random pairs.
    void shuffle_list(std::vector<int>& values) {
        const int n = static_cast<int>(values.size());
        for (int k = 0; k < n * 3 / 2; ++k) {
            const int a = rnd(n) - 1;
            const int b = rnd(n) - 1;
            if (a != b) {
                std::swap(values[uz(a)], values[uz(b)]);
            }
        }
    }

    // Points of the area at least sqrt(min_d2) pixels from (pxv, pyv), in shuffled order, at most `cap`.
    std::vector<Pair> far_points(int pxv, int pyv, int x0, int y0, int x1, int y1, std::int64_t min_d2,
                                 std::size_t cap) {
        // The original shuffles the 640 x 480 screen; a larger Remake map shuffles its own width and height.
        const int wide = std::max(640, dims_.map_width);
        const int high = std::max(480, dims_.map_height);
        std::vector<int> xs(uz(wide), -1);
        std::vector<int> ys(uz(high), -1);
        for (int v = x0; v < std::min(x1, wide); ++v) {
            xs[uz(v)] = v;
        }
        for (int v = y0; v < std::min(y1, high); ++v) {
            ys[uz(v)] = v;
        }
        shuffle_list(xs);
        shuffle_list(ys);
        std::vector<Pair> out;
        for (const int xv : xs) {
            if (xv < 0) {
                continue;
            }
            for (const int yv : ys) {
                const std::int64_t ddx = pxv - xv;
                const std::int64_t ddy = pyv - yv;
                if (yv >= 0 && ddx * ddx + ddy * ddy >= min_d2) {
                    out.emplace_back(xv, yv);
                    if (out.size() >= cap) {
                        return out;
                    }
                }
            }
        }
        return out;
    }

    // A star class 0..6 drawn by the weights of the galaxy's age.
    int star_class() {
        std::array<std::int32_t, kStarClassCount> w{};
        for (std::size_t k = 0; k < kStarClassCount; ++k) {
            w[k] = R.star_class_weights[k][cfg_.age];
        }
        if (cfg_.options.no_black_holes) {
            w[BLACK_HOLE] = 0;
        }
        return weighted(w);
    }

    // Width of a label in the map font: decides how close two stars may be.
    int text_width(int font, const std::string& text) const {
        const auto& f = in_.fonts.at(uz(font));
        int total = 0;
        for (const char ch : text) {
            const auto c = static_cast<std::uint8_t>(ch);
            if (c == 0 || c == 0x15) {
                break;
            }
            if (c >= 32) {
                total += f.advance[c] + f.spacing;
            }
        }
        return total;
    }

    // Positions (and on the first pass classes and names) of all stars; true = failed, start over.
    bool place_stars(bool color, bool names) {
        const int cell_w = ext_x_ / cols_;
        const int cell_h = ext_y_ / rows_;
        const int max_px = px(ext_x_);
        const int max_py = px(ext_y_);
        const auto& place = R.placement.at(cfg_.size);
        const int min_dist = place[0];
        const int margin = place[1];
        const int font = place[2];
        const int half_box = R.star_box / 2;
        const PlaceArea area = place_area(max_px - half_box, max_py - (margin + half_box));
        for (int i = 0; i < star_total_; ++i) {
            const int xbase = (i % cols_) * cell_w;
            // First position of the grid cell this star belongs to.
            const int ybase = (cell_h * i) / cols_;
            if (color) {
                sset(i, S_CLASS, star_class());
            }
            int width = 0;
            if (names) {
                const int idx = name_order_.at(uz(i));
                name_index_[uz(i)] = idx;
                const std::string& name = in_.star_names[uz(idx)];
                std::string label = "(" + name + ")";
                if (name.size() < 7) {
                    label += 'w';
                }
                width = text_width(font, label);
                if (passes_ >= 3) {
                    width = 32 + rnd(8) + rnd(8) + rnd(8);
                }
            } else {
                width = 32 + rnd(8) + rnd(8) + rnd(8);
            }
            width = s16(width);
            // Random positions until one is free; after 150 failures anywhere on the map, after 150 more give up.
            int tries = 0;
            TableLoop column{"galaxy.star_x", kDraws, "galaxy.size, galaxy.star_box"};
            TableLoop row{"galaxy.star_y", kDraws, "galaxy.size, galaxy.placement, galaxy.star_box"};
            for (;;) {
                int xv = 0;
                int pxi = 0;
                for (;;) {
                    column.step();
                    xv = s16(xbase + rnd(cell_w * 2)) % ext_x_;
                    pxi = px(xv);
                    if (area.left <= pxi && pxi <= area.right) {
                        break;
                    }
                }
                sws(i, S_X, xv);
                for (;;) {
                    row.step();
                    const int yv = s16(ybase + rnd(cell_h * 2)) % ext_y_;
                    const int pyi = px(yv);
                    if (area.top <= pyi && pyi <= area.bottom) {
                        sws(i, S_Y, yv);
                        break;
                    }
                }
                if (!position_bad(i, width, min_dist, pxi)) {
                    break;
                }
                ++tries;
                if (tries > 150) {
                    tries = 0;
                    for (;;) {
                        // 393 and 341 on the original's map; a map with an edge of its own keeps to that.
                        const int fx = dims_.edge > 0 ? area.left - 1 + rnd(area.right - area.left + 1)
                                                      : rnd(dims_.map_width - 113) + 20;
                        const int fy = dims_.edge > 0 ? area.top - 1 + rnd(area.bottom - area.top + 1)
                                                      : rnd(dims_.map_height - 59) + 20;
                        sws(i, S_X, gx(fx));
                        sws(i, S_Y, gx(fy));
                        if (!position_bad(i, width, min_dist, fx)) {
                            break;
                        }
                        ++tries;
                        if (tries > 150) {
                            OPENMOO2_LOG_TRACE("sim", "galaxy: no free place for star {} of {}", i, star_total_);
                            return true;
                        }
                    }
                    break;
                }
            }
        }
        if (dims_.edge > 0) {
            fill_map();
        }
        return false;
    }

    // Where stars are placed, in pixels of the placement, both ends included.
    struct PlaceArea {
        int left = 24;
        int top = 22;
        int right = 0;
        int bottom = 0;
    };

    // The original's area, whose right and lower ends are given, or the one inside the edge the map brings along.
    PlaceArea place_area(int right, int bottom) const {
        if (dims_.edge <= 0) {
            return {.right = right, .bottom = bottom};
        }
        const int edge = (dims_.edge * 10 + scale_ - 1) / scale_;
        return {.left = edge, .top = edge, .right = px(ext_x_) - edge, .bottom = px(ext_y_) - edge};
    }

    // Moves all stars a little apart, so that the outermost ones stand at the edge of the map on all four sides
    // (#1683).
    void fill_map() {
        for (const auto& [field, extent] : {Pair{S_X, ext_x_}, Pair{S_Y, ext_y_}}) {
            int low = extent;
            int high = 0;
            for (int s = 0; s < star_total_; ++s) {
                low = std::min(low, sw(s, field));
                high = std::max(high, sw(s, field));
            }
            const int room = extent - 2 * dims_.edge;
            if (high <= low || room <= 0) {
                continue;  // one star, or a map of a mod without room
            }
            for (int s = 0; s < star_total_; ++s) {
                sws(s, field, dims_.edge + (sw(s, field) - low) * room / (high - low));
            }
        }
    }

    // Too close to an earlier star (black holes: 5 parsecs; others: points, labels, map edge).
    bool position_bad(int i, int width, int min_dist, int px_i) const {
        const int xi = px(x(i));
        const int yi = px(y(i));
        const int max_px = px(ext_x_);
        for (int j = 0; j < i; ++j) {
            const int dx = px(x(j)) - xi;
            const int dy = px(y(j)) - yi;
            if (cls(j) == BLACK_HOLE || cls(i) == BLACK_HOLE) {
                if (parsecs(i, j) < 5) {
                    return true;
                }
                continue;
            }
            const bool near = std::int64_t{dx} * dx + std::int64_t{dy} * dy <= 800;
            const bool label = std::abs(dy) < min_dist && std::abs(dx) < width;
            const bool row = std::abs(dy) < 15 && std::abs(dx) < px(60);
            // With an edge of its own the map keeps no room for the names: they move in from the window's border.
            const bool edge = dims_.edge <= 0 && static_cast<int>(c_div(width * 2, 3)) + px_i > max_px;
            if (near || label || row || edge) {
                return true;
            }
        }
        return false;
    }

    // Size, picture, bodies, special and monster count of one star.
    void star_contents(int i) {
        for (int k = 0; k < 8; ++k) {
            sws(i, S_WORDS8 + 2 * k, 0xFFFF);
        }
        for (int k = 0; k < 8; ++k) {
            sset(i, S_FLAGS8 + k, 0xFF);
        }
        sset(i, S_WORMHOLE, 0xFF);
        sset(i, S_OWNER, 0xFF);
        sset(i, S_SIZE, star_size_from(rnd(10) - 1));
        sset(i, S_PICTURE, rnd(3) - 1);
        for (int o = 0; o < 5; ++o) {
            set_orbit(i, o, -1);
        }
        companion_ = 0;
        int bodies = 0;
        if (cls(i) < BLACK_HOLE) {
            const int r = std::clamp(rnd(10) - 1 + at_step(kPlanetRows, cfg_.options.planets), 0, 9);
            bodies = cls(i) < 6 ? R.body_count.at(uz(r)).at(uz(cls(i))) : 0;
            bodies = std::min(bodies + at_step(kMoreBodies, cfg_.options.planets), kOrbitsPerStar);
            for (int k = 0; k < bodies; ++k) {
                add_body(i);
            }
        }
        if (cls(i) != BLACK_HOLE && bodies > 0 && i > 0) {
            star_special(i);
        }
        sset(i, S_WORMHOLE, 0xFF);
    }

    // An orbit without a body, drawn by the weights of the galaxy's age.
    int free_orbit(int s) {
        std::array<std::int32_t, kOrbitCount> weights{};
        for (std::size_t o = 0; o < kOrbitCount; ++o) {
            weights[o] = R.orbit_weights[o][cfg_.age];
        }
        TableLoop loop{"galaxy.free_orbit", kDraws, "galaxy.orbit_weights, galaxy.body_count"};
        for (;;) {
            loop.step();
            const int o = weighted(weights);
            if (orbit(s, o) == -1) {
                return o;
            }
        }
    }

    // Kind of the body in an orbit; a rare roll in orbit 0 makes a companion star instead.
    int body_kind(int s, int o) {
        TableLoop loop{"galaxy.body_kind", kDraws, "galaxy.body_kind"};
        for (;;) {
            loop.step();
            const int r = rnd(10) - 1;
            int kind = R.body_kind.at(uz(r)).at(uz(o));
            if (kind == 4) {
                const int a = rnd(100);
                if (r == 1 && a < 11 && o == 0) {
                    companion_ = 1;
                    kind = cls(s) == 0 ? 5 : cls(s) + 4;
                } else {
                    kind = KIND_ASTEROIDS;
                }
            }
            if (kind == KIND_GAS_GIANT && o == 0) {
                continue;
            }
            return kind;
        }
    }

    // Puts a new body into a free orbit of the star.
    void add_body(int s) {
        const int o = free_orbit(s);
        const int kind = body_kind(s, o);
        if (kind >= 1 && kind <= 3) {
            const int p = bodies_used_;
            set_orbit(s, o, p);
            pset(p, P_ORBIT, o);
            pset(p, P_KIND, kind);
            fill_planet(s, p);
            ++bodies_used_;
        }
    }

    // Size, minerals, gravity, zone, climate, picture, farms, food of body p (the original's per-body step).
    void fill_planet(int s, int p) {
        pset(p, P_STAR, s);
        int r = std::clamp(rnd(10) + 2 * cfg_.options.planet_size, 1, 10);
        int size = 0xFF;
        for (std::size_t k = 0; k < 5; ++k) {
            if (r <= R.size_limits[k]) {
                size = static_cast<int>(k);
                break;
            }
        }
        pset(p, P_SIZE, size);
        r = std::clamp(rnd(10) - 1 + 3 * cfg_.options.minerals, 0, 9);
        const int minerals = (cls(s) >= 0 && cls(s) < 6) ? R.minerals.at(uz(r)).at(uz(cls(s))) : 0xFF;
        pset(p, P_MINERALS, minerals);
        pset(p, P_GRAVITY, minerals < 5 ? R.gravity.at(uz(minerals)).at(uz(size)) : 0);
        const int zn = zone(p);
        pset(p, P_ZONE, zn);
        pset(p, P_CLIMATE, climate(zn));
        pset(p, P_PICTURE, rnd(3) - 1);
        secondary(s, p);
    }

    // Climate zone of a planet from its orbit and the star class; a companion star moves it two orbits in.
    int zone(int p) const {
        int o = pget(p, P_ORBIT);
        const int c = cls(pget(p, P_STAR));
        if (companion_ == 1) {
            o -= 2;
            if (o < 0) {
                return 0;
            }
        }
        return c < 6 ? R.zone.at(uz(c)).at(uz(o)) : 0;
    }

    // Climate by zone and age weights; a food world draws only climates with food.
    int climate(int zn) {
        const auto& table = cfg_.age == 2 ? R.climate_weights_organic : R.climate_weights;
        std::array<std::int32_t, kClimateCount> weights{};
        for (std::size_t k = 0; k < kClimateCount; ++k) {
            weights[k] = table[k].at(uz(zn));
            if (cfg_.options.climate != 0 && (R.food[k] > 0) == (cfg_.options.climate > 0)) {
                weights[k] *= 2;
            }
        }
        if (make_food_) {
            std::vector<int> food;
            for (std::size_t k = 0; k < kClimateCount; ++k) {
                if (weights[k] != 0 && R.food[k] > 0) {
                    food.push_back(static_cast<int>(k));
                }
            }
            if (food.size() == 1) {
                return food[0];
            }
            TableLoop loop{"galaxy.food_climate", kDraws, "galaxy.climate_weights, galaxy.food"};
            for (;;) {
                loop.step();
                const int c = weighted(weights);
                if (c >= 0 && R.food[uz(c)] != 0) {
                    return c;
                }
            }
        }
        return weighted(weights);
    }

    // Farms and food of the planet; none around a black hole.
    void secondary(int s, int p) {
        const bool livable = cls(s) < 6 || sget(s, S_SPECIAL) == SPECIAL_ORION;
        pset(p, P_FARMS, livable ? R.farms.at(uz(pget(p, P_SIZE))) : 0);
        pset(p, P_FOOD, livable ? R.food.at(uz(pget(p, P_CLIMATE))) : 0);
        pset_word(p, P_COLONY, 0xFFFF);
    }

    // Rolls whether the system gets a special and whether a monster is counted.
    void star_special(int s) {
        const int none_limit = R.special_none_limit + at_step(kNothingSpecial, cfg_.options.specials);
        if (rnd(100) > none_limit) {
            pick_special(s, true, 0);
        }
        // "More" as it was until 2026-12-27: three times the chance.
        const int chance = R.monster_chance.at(cfg_.difficulty) *
                           (cfg_.options.space_monsters == 1 && cfg_.monsters_as_before ? 3 : 1);
        if (rnd(100) - 1 < chance && !cfg_.options.no_space_monsters) {
            ++monster_count_;
        }
    }

    // Draws a special that fits the star's planets (`excluded` = bit mask) and with `apply` puts it there; 0 = none.
    int pick_special(int s, bool apply, unsigned excluded) {
        std::array<std::int32_t, 5> free{};
        std::array<std::int32_t, 5> big{};
        std::array<std::int32_t, 5> livable{};
        for (int o = 0; o < 5; ++o) {
            const int p = orbit(s, o);
            if (p > -1 && pget(p, P_KIND) == KIND_PLANET && pget(p, P_SPECIAL) == 0) {
                free[uz(o)] = 1;
                const int c = pget(p, P_CLIMATE);
                if (c == 3 || c == 7 || c == 4 || c == 5 || c == 6 || c == 8 || c == 9) {
                    livable[uz(o)] = 1;
                    if (pget(p, P_SIZE) >= 2) {
                        big[uz(o)] = 1;
                    }
                }
            }
        }
        const auto any = [](const std::array<std::int32_t, 5>& a) {
            return std::any_of(a.begin(), a.end(), [](std::int32_t v) { return v != 0; });
        };
        std::array<std::int32_t, kSpecialKinds> weights{};
        if (cfg_.options.no_wormholes) {
            excluded |= 1U << SPECIAL_WORMHOLE;
        }
        if (cfg_.options.no_splinter_worlds) {
            excluded |= 1U << SPECIAL_SPLINTER;
        }
        for (int k = 1; k < 12; ++k) {
            if (((excluded >> k) & 1U) != 0U) {
                continue;
            }
            if (k == SPECIAL_HERO && hero_count_ > cfg_.size + 2) {  // the original compares with the map zoom step
                continue;                                            // (= size class at this time)
            }
            if ((k == 6 || k == 7) && !any(big)) {
                continue;
            }
            if (k == SPECIAL_ARTIFACTS && !any(livable)) {
                continue;
            }
            if (k == SPECIAL_MONSTER) {
                continue;  // weight 0 anyway
            }
            weights[uz(k)] = R.special_weights[uz(k)];
        }
        int tries = 0;
        for (;;) {
            const int k = weighted(weights);
            bool done = false;
            if (k == SPECIAL_WORMHOLE) {
                if (apply && wormhole_count_ < cfg_.size * 4 + 4) {
                    ++wormhole_count_;
                    done = true;
                }
            } else if (k == SPECIAL_HERO) {
                ++hero_count_;
                if (apply) {
                    sset(s, S_SPECIAL, k);
                }
                done = true;
            } else if (k == 2 || k == 3 || k == 9) {
                if (apply) {
                    sset(s, S_SPECIAL, k);
                }
                done = true;
            } else if (k == 4 || k == 5 || k == 6 || k == 7 || k == 10) {
                const auto& pool = (k == 4 || k == 5) ? free : ((k == 6 || k == 7) ? big : livable);
                const int o = weighted(pool);
                if (o > -1) {
                    if (apply) {
                        pset(orbit(s, o), P_SPECIAL, k);
                        sset(s, S_SPECIAL, k);
                    }
                    done = true;
                }
            }
            ++tries;
            if (!done && tries > 100) {
                OPENMOO2_LOG_TRACE("sim", "galaxy: star {} gets no special after {} tries", s, tries);
                return 0;
            }
            if (done) {
                OPENMOO2_LOG_TRACE("sim", "galaxy: star {}, special {} drawn (applied={})", s, k, apply);
                return k;
            }
        }
    }

    // ---- nebulae, black holes, lanes -------------------------------------------------------------------------------
    // Inside a nebula picture, sampled at a third of the units.
    bool in_nebula(int xv, int yv) const {
        for (const auto& n : nebulae_) {
            const int u = static_cast<int>(c_div(xv - n.x, 3));
            const int v = static_cast<int>(c_div(yv - n.y, 3));
            if (u < 0 || v < 0) {
                continue;
            }
            const auto& pic = in_.nebula_masks.at(n.kind);
            if (pic.size() < 4) {
                continue;
            }
            const int w = pic[0] | (pic[1] << 8);
            const int h = pic[2] | (pic[3] << 8);
            if (u < w && v < h) {
                const std::size_t k = 0x10 + uz(v) * uz(w) + uz(u);
                if (k < pic.size() && pic[k] > 5) {
                    return true;
                }
            }
        }
        return false;
    }

    // fix.galaxy.nebula_mark: does a star at this place look as if it lay in a nebula? The star's picture hides the
    // point itself, the player sees what is around it: at least half of the cells within 7 cells (21 units) must be
    // cloud (above 5) in the picture of a nebula. Measured against the pictures of all kinds:
    // docs/design/rule-options.md. Unlike in_nebula(), the cells are read from where the picture really starts.
    bool looks_inside(int xv, int yv) const {
        constexpr int kRadius = 7;
        constexpr std::size_t kPictureStart = 0x14;
        int cells = 0;
        int coloured = 0;
        for (int dv = -kRadius; dv <= kRadius; ++dv) {
            for (int du = -kRadius; du <= kRadius; ++du) {
                if (du * du + dv * dv > kRadius * kRadius) {
                    continue;
                }
                ++cells;
                const bool cloud = std::ranges::any_of(nebulae_, [&](const Nebula& n) {
                    const auto& pic = in_.nebula_masks.at(n.kind);
                    if (pic.size() < 4) {
                        return false;
                    }
                    const int u = floor_div(xv - n.x, 3) + du;
                    const int v = floor_div(yv - n.y, 3) + dv;
                    const int w = pic[0] | (pic[1] << 8);
                    const int h = pic[2] | (pic[3] << 8);
                    if (u < 0 || v < 0 || u >= w || v >= h) {
                        return false;
                    }
                    const std::size_t k = kPictureStart + uz(v) * uz(w) + uz(u);
                    return k < pic.size() && pic[k] > 5;
                });
                coloured += cloud ? 1 : 0;
            }
        }
        return coloured * 2 >= cells;
    }
    static int floor_div(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

    // A black hole that touches a nebula becomes an ordinary star with one body.
    void fix_black_holes() {
        const int a = R.black_hole_square;
        const int h = a / 2;
        for (int s = 0; s < star_total_; ++s) {
            if (cls(s) != BLACK_HOLE) {
                continue;
            }
            const int xv = x(s);
            const int yv = y(s);
            const Pair pts[8] = {{xv, yv},     {xv + a, yv},     {xv, yv + a},     {xv + a, yv + a},
                                 {xv + h, yv}, {xv + a, yv + h}, {xv + h, yv + a}, {xv, yv + h}};
            bool hit = false;
            for (const auto& p : pts) {
                if (in_nebula(s16(p.first), s16(p.second))) {
                    hit = true;
                    break;
                }
            }
            if (hit) {
                int tries = 0;
                for (;;) {
                    sset(s, S_CLASS, star_class());
                    if (tries > 200) {
                        sset(s, S_CLASS, 4);
                    }
                    ++tries;
                    if (cls(s) < 6) {
                        break;
                    }
                }
                add_body(s);
                OPENMOO2_LOG_TRACE("sim",
                                   "galaxy: the black hole at star {} touches a nebula and becomes a star of class {}",
                                   s, cls(s));
                sset(s, S_VISITED, 0);
            }
        }
    }

    // Marks every star pair whose straight path passes a black hole.
    void block_lanes(int radius) {
        std::vector<int> holes;
        for (int s = 0; s < star_total_; ++s) {
            if (cls(s) == BLACK_HOLE) {
                holes.push_back(s);
            }
        }
        for (int s = 0; s < star_total_; ++s) {
            for (int k = 0; k < 9; ++k) {
                sset(s, S_BLOCKED + k, 0);
            }
        }
        std::fill(lane_ext_.begin(), lane_ext_.end(), std::uint8_t{0});
        for (int i = 0; i < star_total_; ++i) {
            if (cls(i) == BLACK_HOLE) {
                continue;
            }
            for (int j = 0; j < i; ++j) {
                if (cls(j) == BLACK_HOLE) {
                    continue;
                }
                for (const int b : holes) {
                    if (lane_near(x(b), y(b), radius, x(i), y(i), x(j), y(j))) {
                        mark_lane(i, j);
                        mark_lane(j, i);
                        break;
                    }
                }
            }
        }
    }

    // Star i's mark for the lane to star j: a bit of the record for the original's slots, else lane_ext_.
    void mark_lane(int i, int j) {
        if (j < kOriginalStarSlots) {
            sset(i, S_BLOCKED + (j >> 3), sget(i, S_BLOCKED + (j >> 3)) | (1 << (j & 7)));
        } else {
            lane_ext_.at(uz(i * star_slots_ + j)) = 1;
        }
    }
    bool blocked(int i, int j) const {
        if (j < kOriginalStarSlots) {
            return ((sget(i, S_BLOCKED + (j >> 3)) >> (j & 7)) & 1) != 0;
        }
        return lane_ext_.at(uz(i * star_slots_ + j)) != 0;
    }

    // Every star reaches every other in jumps of at most `join` parsecs over unblocked lanes (random union-find).
    bool connected(int join) {
        std::vector<int> parent(uz(star_total_), -1);
        const auto root = [&](int a) {
            while (parent[uz(a)] >= 0) {
                a = parent[uz(a)];
            }
            return a;
        };
        const auto unite = [&](int a, int b) {
            const int ra = root(a);
            const int rb = root(b);
            while (parent[uz(a)] >= 0) {  // path compression
                const int next = parent[uz(a)];
                parent[uz(a)] = ra;
                a = next;
            }
            while (parent[uz(b)] >= 0) {
                const int next = parent[uz(b)];
                parent[uz(b)] = rb;
                b = next;
            }
            if (ra != rb) {
                if (rnd(2) == 1) {
                    parent[uz(ra)] = rb;
                } else {
                    parent[uz(rb)] = ra;
                }
            }
        };
        for (int i = 0; i < star_total_; ++i) {
            if (cls(i) == BLACK_HOLE) {
                continue;
            }
            for (int j = i + 1; j < star_total_; ++j) {
                if (cls(j) == BLACK_HOLE || blocked(i, j)) {
                    continue;
                }
                if (parsecs(i, j) <= join) {
                    unite(i, j);
                }
            }
        }
        int roots = 0;
        for (int s = 0; s < star_total_; ++s) {
            if (cls(s) != BLACK_HOLE && parent[uz(s)] == -1) {
                ++roots;
            }
        }
        OPENMOO2_LOG_TRACE("sim", "galaxy: {} connected groups of stars", roots);
        return roots == 1;
    }

    // ---- home worlds -------------------------------------------------------------------------------------------
    // More than 8 empires: only the Remake has such games.
    [[nodiscard]] bool wide() const { return lay_.slots > kLayout8.slots; }  // not an empire

    // home_worlds() with more than 8 empires: a map on which a home gets no neighbour or no food world counts as one
    // without room for the homes, and everything the attempt left is taken back.
    bool home_worlds_or_none() {
        try {
            return home_worlds();
        } catch (const GenError& e) {
            OPENMOO2_LOG_TRACE("sim", "galaxy: the homes of {} players do not fit: {}", static_cast<int>(cfg_.players),
                               e.what());
            colonies_.clear();
            home_list_.clear();
            make_food_ = false;
            std::ranges::fill(home_planets_, -1);
            return false;
        }
    }

    // Picks one home star per player far enough apart, then makes the home worlds; false = no group found.
    bool home_worlds() {
        const int players = cfg_.players;
        int spacing = players + (players > 6 ? cfg_.size : 0);
        const int last = spacing + 4;
        std::fill(food_worlds_.begin(), food_worlds_.end(), -1);
        std::vector<int> group;
        for (;;) {
            // The required distance shrinks as `spacing` grows.
            for (int s = 0; s < star_total_; ++s) {
                sset(s, S_OWNER, 0xFF);
            }
            const std::int64_t dx = c_div(static_cast<std::int64_t>(dims_.even_x) * scale_, spacing * 10);
            const std::int64_t dy = c_div(static_cast<std::int64_t>(dims_.even_y) * scale_, spacing * 10);
            const std::int64_t min_d2 = std::max<std::int64_t>(dx * dx + dy * dy, R.home_min_distance_sq);
            // Home distance: closer halves the squared distance; farther asks for more at this spacing first and
            // falls back to the original's, so it never needs more retries than the original.
            bool found = false;
            if (cfg_.options.home_distance > 0) {
                found = home_group(min_d2 * 2, group) || home_group(min_d2 * 3 / 2, group);
            }
            if (found || home_group(cfg_.options.home_distance < 0 ? min_d2 / 2 : min_d2, group)) {
                break;
            }
            ++spacing;
            if (spacing > last) {
                OPENMOO2_LOG_TRACE("sim", "galaxy: no home group up to spacing {}", last);
                return false;
            }
        }
        // Which player gets which of the stars.
        for (int k = 0; k < 100; ++k) {
            const int a = rnd(players) - 1;
            const int b = rnd(players) - 1;
            if (a != b) {
                std::swap(group[uz(a)], group[uz(b)]);
            }
        }
        home_list_ = group;
        for (int k = 0; k < players; ++k) {
            sset(group[uz(k)], S_OWNER, k);
        }
        OPENMOO2_LOG_TRACE("sim", "galaxy: home stars [{}], spacing {}", joined(group), spacing);
        modify_homes();
        if (!cfg_.options.no_orion) {
            orion();
        }
        return true;
    }

    // For each start star a group of stars far from each other; one group of enough stars is drawn.
    bool home_group(std::int64_t min_d2, std::vector<int>& out) {
        const int n = star_total_;
        std::vector<std::vector<int>> groups(uz(star_slots_));
        const auto far = [&](int a, int b) { return dist2(a, b) >= min_d2; };
        for (int s = 1; s < n; ++s) {
            std::vector<int> g{s};
            for (int t = 1; t < n; ++t) {
                if (s == t || !far(s, t)) {
                    continue;
                }
                bool ok = true;
                for (const int m : g) {
                    if (!(t == m || far(m, t))) {
                        ok = false;
                        break;
                    }
                }
                if (ok) {
                    if (g.size() < 20) {
                        g.push_back(t);
                    } else {  // quirk: the 21st member is written over the member count
                        g.resize(std::min<std::size_t>(g.size(), uz(std::min(t + 1, 20))));
                    }
                }
            }
            groups[uz(s)] = g;
        }
        int chosen = -1;
        int k = 1;
        for (int gi = 0; gi < star_slots_; ++gi) {
            if (static_cast<int>(groups[uz(gi)].size()) >= cfg_.players && rnd(k) == 1) {
                chosen = gi;  // the divisor only grows when a group was taken (not a uniform pick)
                ++k;
            }
        }
        if (chosen < 0) {
            return false;
        }
        auto g = groups[uz(chosen)];
        for (int i = 0; i < 4; ++i) {
            const int a = rnd(static_cast<int>(g.size())) - 1;
            const int b = rnd(static_cast<int>(g.size())) - 1;
            std::swap(g[uz(a)], g[uz(b)]);
        }
        g.resize(cfg_.players);
        out = std::move(g);
        return true;
    }

    // Bodies of kind "planet" (3) at the star.
    int planets_of_kind3(int s) const {
        int n = 0;
        for (int o = 0; o < 5; ++o) {
            if (orbit(s, o) != -1 && pget(orbit(s, o), P_KIND) == 3) {
                ++n;
            }
        }
        return n;
    }

    // An orbit that is free or holds no planet.
    int usable_orbit(int s) {
        int tries = 0;
        while (tries <= 100) {
            const int c = rnd(5) - 1;
            const int p = orbit(s, c);
            if (p == -1) {
                return c;
            }
            if (-1 < p && p < bodies_used_ && pget(bodies_used_, P_KIND) != KIND_PLANET) {
                return c;  // quirk: tests the unused record after the last body
            }
            ++tries;
        }
        for (int c = 0; c < 5; ++c) {
            const int p = orbit(s, c);
            if (p == -1 || pget(p, P_KIND) != KIND_PLANET) {
                return c;
            }
        }
        return rnd(5) - 1;
    }

    // A new planet in the orbit (with `food`: a climate with food); replaces a body already there.
    void make_planet(int s, int idx, int o, bool food) {
        if (food && cls(s) >= 5) {
            sset(s, S_CLASS, rnd(5) - 1);
        }
        make_food_ = food;
        for (int k = 0; k < kPlanetRec; ++k) {
            pset(idx, k, 0);
        }
        pset(idx, P_KIND, KIND_PLANET);
        pset(idx, P_ORBIT, o);
        fill_planet(s, idx);
        make_food_ = false;
        if (idx == bodies_used_ && orbit(s, o) >= 0) {
            const int q = orbit(s, o);
            --bodies_used_;
            for (int k = 0; k < kPlanetRec; ++k) {
                pset(q, k, pget(idx, k));
            }
        } else {
            set_orbit(s, o, idx);
        }
    }

    // Gives a home system the planets it must have (3 attempts; options ask for more).
    void three_planets(int s) {
        const int count = planets_of_kind3(s);
        // Richer homes: keep going until 4 or 5 planets exist (the attempt loop below is the original's 3 - count)
        const int richer = cfg_.options.five_planet_homes ? 5 : (cfg_.options.richer_home_systems ? 4 : 0);
        const int target = richer > 0 ? richer : 3;
        if (count >= target) {
            return;
        }
        // After the attempts of the original, go on (bounded) until `minimum` planets exist; 0 = never (the 1.31 rule).
        const int minimum =
            richer > 0 ? richer : (cfg_.options.home_planet_minimum || cfg_.options.planets < -1 ? 2 : 0);
        const bool keep_trying = minimum > 0;
        TableLoop loop{"galaxy.home_star", kDraws, "galaxy.star_class_weights"};
        while (cls(s) >= 6) {
            loop.step();
            sset(s, S_CLASS, star_class());
        }
        int attempts = target - count;
        for (int k = 0; k < attempts; ++k) {
            if (richer > 0 && planets_of_kind3(s) >= target) {
                break;
            }
            const int o = usable_orbit(s);
            if (orbit(s, o) == -1) {
                make_planet(s, bodies_used_, o, false);
                ++bodies_used_;
            } else {
                const int p = orbit(s, o);
                const int saved = bodies_used_;
                bodies_used_ = p;
                pset(p, P_KIND, KIND_PLANET);
                pset(p, P_ORBIT, o);
                fill_planet(s, p);
                bodies_used_ = saved;
            }
            if (keep_trying && k + 1 == attempts && attempts < 60 && planets_of_kind3(s) < minimum) {
                ++attempts;  // an attempt that only re-rolled an existing planet does not count: go on (bounded)
            }
        }
    }

    // Food of the planet's climate; 0 around a black hole.
    int food_value(int s, int p) const {
        const bool livable = cls(s) < 6 || sget(s, S_SPECIAL) == SPECIAL_ORION;
        return livable ? R.food.at(uz(pget(p, P_CLIMATE))) : 0;
    }

    // The home planet: a body with the wanted climate, else one is changed to it (its star too if no zone fits).
    int home_climate(int s, int climate_wanted) {
        std::vector<int> bodies;
        for (int o = 0; o < 5; ++o) {
            const int p = orbit(s, o);
            if (p > -1) {
                bodies.push_back(p);
                if (pget(p, P_CLIMATE) == climate_wanted) {
                    pset(p, P_FOOD, food_value(s, p));
                    return p;
                }
            }
        }
        std::vector<int> zones;
        TableLoop loop{"galaxy.home_climate", kDraws,
                       "galaxy.climate_weights_home, galaxy.zone, galaxy.star_class_weights"};
        for (;;) {
            loop.step();
            zones.clear();
            for (std::size_t g = 0; g < kZoneCount; ++g) {
                if (R.climate_weights_home.at(uz(climate_wanted)).at(g) > 0) {
                    zones.push_back(static_cast<int>(g));
                }
            }
            bool any = false;
            if (cls(s) < 6) {  // a black hole has no zones (the model would fail here)
                for (std::size_t o = 0; o < kOrbitCount; ++o) {
                    const int z = R.zone.at(uz(cls(s))).at(o);
                    if (std::find(zones.begin(), zones.end(), z) != zones.end()) {
                        any = true;
                    }
                }
            }
            if (any) {
                break;
            }
            sset(s, S_CLASS, star_class());
        }
        if (bodies.empty()) {
            throw GenError("home star " + std::to_string(s) + " has no body for the home world");
        }
        const int p = bodies[uz(rnd(static_cast<int>(bodies.size())) - 1)];
        pset(p, P_CLIMATE, climate_wanted);
        pset(p, P_ZONE, zones[uz(rnd(static_cast<int>(zones.size())) - 1)]);
        pset(p, P_FOOD, food_value(s, p));
        return p;
    }

    // Sets the mineral class of a home planet and changes the star class until it allows it.
    void mineral_richness(int p, int m) {
        pset(p, P_MINERALS, m);
        const int s = pget(p, P_STAR);
        TableLoop loop{"galaxy.home_minerals", kDraws, "galaxy.minerals, galaxy.star_class_weights"};
        for (;;) {
            loop.step();
            bool ok = false;
            if (cls(s) < 5) {
                for (std::size_t r = 0; r < 10; ++r) {
                    if (R.minerals[r][uz(cls(s))] == m) {
                        ok = true;
                    }
                }
            }
            if (ok) {
                break;
            }
            sset(s, S_CLASS, star_class());
        }
        pset(p, P_GRAVITY, R.gravity.at(uz(m)).at(uz(pget(p, P_SIZE))));
    }

    // Home worlds by the race traits, one colony each, then neighbour planets and food worlds.
    void modify_homes() {
        for (int s = 0; s < star_total_; ++s) {
            const int owner = sget_signed(s, S_OWNER);
            if (!lay_.empire(owner)) {
                continue;
            }
            const RaceTraits race = races_.at(uz(owner));
            three_planets(s);
            const int p = home_climate(s, race.water_dweller ? CLIMATE_OCEAN : CLIMATE_TERRAN);
            sset(s, S_SPECIAL, 0);
            sset(s, S_WORMHOLE, 0xFF);
            for (int o = 0; o < 5; ++o) {
                if (orbit(s, o) > -1) {
                    pset(orbit(s, o), P_SPECIAL, 0);
                }
            }
            home_planets_.at(uz(owner)) = p;
            if (race.large_home) {
                pset(p, P_SIZE, 3);
            } else if (pget(p, P_SIZE) != 2) {
                pset(p, P_SIZE, 2);
                pset(p, P_FARMS, R.farms[2]);
            }
            pset(p, P_KIND, KIND_PLANET);
            pset(p, P_MINERALS, 2);
            if (race.minerals > 0) {
                mineral_richness(p, 3);
            } else if (race.minerals < 0) {
                mineral_richness(p, 1);
            }
            if (race.artifacts) {
                pset(p, P_SPECIAL, SPECIAL_ARTIFACTS);
                sset(s, S_SPECIAL, SPECIAL_ARTIFACTS);
            }
            pset(p, P_GRAVITY, race.light_gravity ? 0 : (race.heavy_gravity ? 2 : 1));
            if (pget(p, P_MINERALS) == 4 && !race.heavy_gravity) {
                const int r = rnd(10) - 1;
                pset(p, P_MINERALS, cls(s) < 6 ? R.minerals.at(uz(r)).at(uz(cls(s))) : 0xFF);
            }
            colonies_.emplace_back(owner, p);
            pset_word(p, P_COLONY, static_cast<int>(colonies_.size()) - 1);
            near_planet(s, R.home_near_planet_parsecs);
            if (sget(s, S_SPECIAL) == SPECIAL_MONSTER) {
                sset(s, S_SPECIAL, 0);
            }
            OPENMOO2_LOG_TRACE(
                "sim",
                "galaxy: empire {} has its home at star {}, planet {} (size {}, climate {}, minerals {}, gravity {})",
                owner, s, p, pget(p, P_SIZE), pget(p, P_CLIMATE), pget(p, P_MINERALS), pget(p, P_GRAVITY));
        }
        food_planets();
    }

    bool has_planet(int s) const { return cls(s) != BLACK_HOLE && planets_of_kind3(s) > 0; }

    // Makes sure a star with a planet lies within max_pc parsecs of the home star.
    void near_planet(int home, int max_pc) {
        const int n = star_total_;
        std::vector<Pair> lst(uz(n), Pair{999, 999});
        for (int b = 1; b < n; ++b) {
            if (b == home) {
                continue;
            }
            const int d = parsecs(home, b);
            lst[uz(b)] = {d, b};
            if (has_planet(b) && d <= max_pc) {
                if (cfg_.options.rich_neighbour_planet) {
                    strengthen_neighbour(home, max_pc);
                }
                OPENMOO2_LOG_TRACE("sim", "galaxy: home star {} has a planet within {} parsecs", home, max_pc);
                return;
            }
            // Else the nearest star that is no home gets planets and is moved into range.
        }
        watcom_qsort(
            lst, [](const Pair& a, const Pair& b) { return a.first == b.first ? 0 : (b.first > a.first ? -1 : 1); },
            false);
        // With fewer stars than the original's a star may be all another home has around it: that one stays (#1693).
        if (cfg_.options.stars_percent < 100) {
            std::ranges::stable_partition(lst, [&](const Pair& e) {
                return e.second < n &&
                       std::ranges::none_of(
                           home_list_,
                           [&](int other) { return other != home && parsecs(other, e.second) <= R.home_food_parsecs; });
            });
        }
        int k = 0;
        int s = 0;
        for (;;) {
            s = lst[uz(k)].second;
            if (std::find(home_list_.begin(), home_list_.end(), s) == home_list_.end()) {
                break;
            }
            ++k;
            if (k >= n) {
                break;  // the original keeps the last examined star when the list ends
            }
        }
        s = s16(s);
        if (s < 0 || s >= n) {
            throw GenError("no star can be moved next to the home star " + std::to_string(home));
        }
        if (!has_planet(s)) {
            sset(s, S_CLASS, 4);
            sset(s, S_SIZE, star_size_from(rnd(10) - 1));
            sset(s, S_PICTURE, rnd(3) - 1);
            for (int o = 0; o < 5; ++o) {
                set_orbit(s, o, -1);
            }
            for (int i = 0; i < 2; ++i) {
                const int o = free_orbit(s);
                set_orbit(s, o, bodies_used_);
                pset(bodies_used_, P_KIND, KIND_PLANET);
                pset(bodies_used_, P_ORBIT, o);
                fill_planet(s, bodies_used_);
                ++bodies_used_;
            }
        }
        if (k < n) {
            core::LoopGuard guard{"galaxy.home_reach", 10001};
            for (;;) {
                const auto [dx, dy] = step_toward(x(s), y(s), x(home), y(home), 10);
                sws(s, S_X, x(s) + dx);
                sws(s, S_Y, y(s) + dy);
                if (parsecs(home, s) <= max_pc) {
                    break;
                }
                if (!guard.step()) {
                    throw GenError("a star does not reach the home star");
                }
            }
        }
        OPENMOO2_LOG_TRACE("sim", "galaxy: star {} is the planet neighbour of home star {} at {} parsecs", s, home,
                           parsecs(home, s));
        if (cfg_.options.rich_neighbour_planet) {
            strengthen_neighbour(home, max_pc);
        }
    }

    // Fewer stars, few planets or more monsters (#1693, #1695, #1696): what the original leaves to luck would go wrong
    // too often then. So these steps keep what every home is promised themselves, whatever repairs are on: a neighbour
    // it can settle at once and a world with food. No other galaxy changes.
    [[nodiscard]] bool scarce() const {
        return cfg_.options.stars_percent < 100 || cfg_.options.planets < -1 || more_monsters();
    }
    [[nodiscard]] bool open_promise() const { return cfg_.options.fix_neighbour_promise || scarce(); }

    // ---- fix.galaxy.neighbour_promise
    // --------------------------------------------------------------------------------
    bool is_home_star(int s) const { return std::find(home_list_.begin(), home_list_.end(), s) != home_list_.end(); }
    // Orion and stars marked for a monster: nobody can settle there at first.
    bool guarded(int s) const {
        const int special = sget(s, S_SPECIAL);
        return special == SPECIAL_ORION || special == SPECIAL_MONSTER;
    }

    // Stars near the home with a planet that can be settled at once, not counting star `without`.
    int open_neighbours(int home, int without) const {
        int n = 0;
        for (int b = 0; b < star_total_; ++b) {
            if (b != home && b != without && parsecs(home, b) <= R.home_near_planet_parsecs && has_planet(b) &&
                !guarded(b) && !is_home_star(b) && !blocked(home, b)) {
                ++n;
            }
        }
        return n;
    }

    // Some home would lose its last open neighbour with this star.
    bool last_neighbour(int s) const {
        return std::ranges::any_of(home_list_, [&](int home) {
            return parsecs(home, s) <= R.home_near_planet_parsecs && open_neighbours(home, -1) > 0 &&
                   open_neighbours(home, s) == 0;
        });
    }

    // After the homes and the guarded star are placed: every home without an open neighbour gets one. Galaxies in which
    // the promise holds are not touched and draw nothing here.
    void keep_neighbour_promises() {
        block_lanes(R.lane_block_radius);
        for (const int home : home_list_) {
            if (open_neighbours(home, -1) > 0) {
                continue;
            }
            const bool kept = settle_near_star(home) || bring_star(home);
            if (kept && cfg_.options.rich_neighbour_planet && cfg_.rich_neighbour_any) {
                strengthen_neighbour(home, R.home_near_planet_parsecs);
            }
            OPENMOO2_LOG_DEBUG("sim", "galaxy: home star {} had no planet nearby to settle, repaired: {}", home, kept);
        }
        // Only now: a star brought next to a later home may be the neighbour of an earlier one.
        for (const int home : home_list_) {
            if (rich_and_open()) {
                strengthen_open_neighbour(home);
            }
        }
    }

    // A star with a planet that gives food, in reach of the home and free to settle.
    bool feeds(int home, int b) const {
        if (b == home || is_home_star(b) || guarded(b) || blocked(home, b) || parsecs(home, b) > R.home_food_parsecs) {
            return false;
        }
        return std::ranges::any_of(std::array{0, 1, 2, 3, 4}, [&](int o) {
            const int p = orbit(b, o);
            return p > -1 && pget(p, P_KIND) == KIND_PLANET && pget(p, P_FOOD) > 0;
        });
    }

    // The nearest star that fits, -1 none.
    template <class Fits>
    int nearest_star(int home, const Fits& fits) const {
        int best = -1;
        for (int b = 0; b < star_total_; ++b) {
            if (fits(b) && (best < 0 || dist2(home, b) < dist2(home, best))) {
                best = b;
            }
        }
        return best;
    }

    // scarce(): a home whose world with food is missing now gets one. The nearest that is there counts, else the first
    // planet of the nearest star it can settle at once becomes one.
    void feed_homes() {
        for (const auto& [owner, home_p] : colonies_) {
            if (races_.at(uz(owner)).no_food) {
                continue;
            }
            const int home = pget(home_p, P_STAR);
            int& world = food_worlds_.at(uz(owner));
            if (world >= 0 && feeds(home, world)) {
                continue;
            }
            world = nearest_star(home, [&](int b) { return feeds(home, b); });
            if (world >= 0) {
                continue;
            }
            world = nearest_star(home, [&](int b) {
                return b != home && !is_home_star(b) && !guarded(b) && has_planet(b) && !blocked(home, b) &&
                       parsecs(home, b) <= R.home_food_parsecs;
            });
            if (world < 0) {
                continue;
            }
            const int p = first_planet(world);
            const int special = pget(p, P_SPECIAL);
            const int count = std::exchange(bodies_used_, p);
            make_planet(world, p, pget(p, P_ORBIT), true);
            pset(p, P_SPECIAL, special);
            bodies_used_ = count;
            OPENMOO2_LOG_TRACE("sim", "galaxy: food world of empire {} is star {} after all", owner, world);
        }
        // That planet may have been the strong one near a home.
        for (const int home : home_list_) {
            if (rich_and_open()) {
                strengthen_open_neighbour(home);
            } else if (cfg_.options.rich_neighbour_planet) {
                strengthen_neighbour(home, R.home_near_planet_parsecs);
            }
        }
    }

    // Both switches are on: the improved planet near a home has to be one that can be settled at once.
    bool rich_and_open() const {
        return cfg_.options.rich_neighbour_planet && open_promise() && !cfg_.rich_neighbour_any;
    }

    // Star b is an open neighbour of the home (see open_neighbours) and its first planet is at least large and rich.
    bool strong_neighbour(int home, int b) const {
        if (b == home || parsecs(home, b) > R.home_near_planet_parsecs || !has_planet(b) || guarded(b) ||
            is_home_star(b) || blocked(home, b)) {
            return false;
        }
        const int p = first_planet(b);
        return p > -1 && pget(p, P_SIZE) >= 3 && pget(p, P_MINERALS) >= 3;
    }

    // Some home would lose its last strong neighbour with this star.
    bool last_strong_neighbour(int s) const {
        return std::ranges::any_of(home_list_, [&](int home) {
            if (!strong_neighbour(home, s)) {
                return false;
            }
            for (int b = 0; b < star_total_; ++b) {
                if (b != s && strong_neighbour(home, b)) {
                    return false;
                }
            }
            return true;
        });
    }

    // Unless an open neighbour of the home is strong already, the nearest one becomes it (no random draws).
    void strengthen_open_neighbour(int home) {
        int best = -1;
        for (int b = 0; b < star_total_; ++b) {
            if (strong_neighbour(home, b)) {
                return;
            }
            if (b == home || is_home_star(b) || guarded(b) || !has_planet(b) || blocked(home, b) ||
                parsecs(home, b) > R.home_near_planet_parsecs) {
                continue;
            }
            if (best < 0 || dist2(home, b) < dist2(home, best)) {
                best = b;
            }
        }
        if (best >= 0) {
            improve_first_planet(best);
        }
    }

    // One more planet still fits into the table and under the limit of the colony table.
    bool room_for_planet() const { return bodies_used_ + 2 < planet_slots_ && bodies_used_ + 2 < dims_.planet_limit; }

    // A planet at star s: in an orbit without a body, else one of its other bodies becomes a planet.
    bool give_planet(int s) {
        const bool free = std::ranges::any_of(std::array{0, 1, 2, 3, 4}, [&](int o) { return orbit(s, o) == -1; });
        if (free && room_for_planet()) {
            const int o = free_orbit(s);
            set_orbit(s, o, bodies_used_);
            pset(bodies_used_, P_KIND, KIND_PLANET);
            pset(bodies_used_, P_ORBIT, o);
            fill_planet(s, bodies_used_);
            ++bodies_used_;
            return true;
        }
        for (int o = 0; o < 5; ++o) {
            if (orbit(s, o) != -1) {
                pset(orbit(s, o), P_KIND, KIND_PLANET);
                fill_planet(s, orbit(s, o));
                return true;
            }
        }
        return false;
    }

    // The nearest open star in reach that only lacks a planet gets one.
    bool settle_near_star(int home) {
        int best = -1;
        for (int b = 0; b < star_total_; ++b) {
            if (b == home || is_home_star(b) || guarded(b) || cls(b) == BLACK_HOLE || blocked(home, b) ||
                parsecs(home, b) > R.home_near_planet_parsecs) {
                continue;
            }
            if (best < 0 || dist2(home, b) < dist2(home, best)) {
                best = b;
            }
        }
        return best >= 0 && give_planet(best);
    }

    // Else the nearest star that nobody needs where it is moves next to the home, as the original's own step does. When
    // there is none, the scarce steps take the world with food of another home, which gets a new one (feed_homes).
    bool bring_star(int home) { return bring_star(home, false) || (scarce() && bring_star(home, true)); }
    bool bring_star(int home, bool food_world) {
        std::vector<std::pair<std::int64_t, int>> stars;
        for (int b = 0; b < star_total_; ++b) {
            if (b != home && !is_home_star(b) && !guarded(b) && cls(b) != BLACK_HOLE &&
                (food_world || !is_food_world(b)) && !last_neighbour(b)) {
                stars.emplace_back(dist2(home, b), b);
            }
        }
        std::ranges::sort(stars);
        for (const auto& [d, b] : stars) {
            const int old_x = x(b);
            const int old_y = y(b);
            if (!find_place(b, home)) {
                continue;
            }
            block_lanes(R.lane_block_radius);
            if (has_planet(b) || give_planet(b)) {
                OPENMOO2_LOG_TRACE("sim", "galaxy: star {} moves from ({}, {}) next to home star {}", b, old_x, old_y,
                                   home);
                return true;
            }
        }
        return false;
    }

    // The free place in reach of the home that is nearest to star s: not over another star, on the map and with no
    // black hole in between. Moves the star there.
    bool find_place(int s, int home) {
        constexpr std::array<Pair, 16> kAround{{{16, 0},
                                                {15, 6},
                                                {11, 11},
                                                {6, 15},
                                                {0, 16},
                                                {-6, 15},
                                                {-11, 11},
                                                {-15, 6},
                                                {-16, 0},
                                                {-15, -6},
                                                {-11, -11},
                                                {-6, -15},
                                                {0, -16},
                                                {6, -15},
                                                {11, -11},
                                                {15, -6}}};
        const int reach = R.home_near_planet_parsecs * 30 - 6;
        const PlaceArea area = place_area(px(ext_x_) - 18, px(ext_y_) - 26);
        std::int64_t best = -1;
        Pair place{};
        const auto look_at = [&](int nx, int ny, int gap) {
            if (px(nx) < area.left || px(ny) < area.top || px(nx) > area.right || px(ny) > area.bottom ||
                parsecs_xy(nx, ny, x(home), y(home)) > R.home_near_planet_parsecs ||
                !place_open(s, home, nx, ny, gap)) {
                return;
            }
            const std::int64_t d =
                static_cast<std::int64_t>(nx - x(s)) * (nx - x(s)) + static_cast<std::int64_t>(ny - y(s)) * (ny - y(s));
            if (best < 0 || d < best) {
                best = d;
                place = {nx, ny};
            }
        };
        for (const int radius : {reach, reach * 3 / 4, reach / 2}) {
            for (const auto& [ax, ay] : kAround) {
                look_at(x(home) + ax * radius / 16, y(home) + ay * radius / 16, kStarGap);
            }
        }
        // In a corner none of these may be free: then every place in reach is looked at, at last a little closer to the
        // other stars.
        constexpr int kFine = 6;
        for (const int gap : {kStarGap, kStarGap / 2}) {
            for (int ay = -reach; best < 0 && scarce() && ay <= reach; ay += kFine) {
                for (int ax = -reach; ax <= reach; ax += kFine) {
                    look_at(x(home) + ax, y(home) + ay, gap);
                }
            }
        }
        if (best < 0) {
            return false;
        }
        sws(s, S_X, place.first);
        sws(s, S_Y, place.second);
        return true;
    }

    // No other star too close on the map (`gap` = squared pixels, kStarGap = the original's own smallest distance) and
    // no black hole on the way.
    static constexpr int kStarGap = 800;
    bool place_open(int s, int home, int nx, int ny, int gap) const {
        for (int t = 0; t < star_total_; ++t) {
            if (t == s) {
                continue;
            }
            const std::int64_t dx = px(nx) - px(x(t));
            const std::int64_t dy = px(ny) - px(y(t));
            if (dx * dx + dy * dy <= gap) {
                return false;
            }
            if (cls(t) == BLACK_HOLE && lane_near(x(t), y(t), R.lane_block_radius, nx, ny, x(home), y(home))) {
                return false;
            }
        }
        return true;
    }

    // Option rich_neighbour_planet: the nearest non-home star with a planet within max_pc parsecs of the home gets its
    // first planet made at least large and mineral rich (no random draws).
    void strengthen_neighbour(int home, int max_pc) {
        int best = -1;
        int best_d = 0;
        for (int b = 1; b < star_total_; ++b) {
            if (b == home || !has_planet(b) || std::find(home_list_.begin(), home_list_.end(), b) != home_list_.end()) {
                continue;
            }
            const int d = parsecs(home, b);
            if (d <= max_pc && (best < 0 || d < best_d)) {
                best = b;
                best_d = d;
            }
        }
        if (best >= 0) {
            improve_first_planet(best);
        }
    }

    // The first body of the star that is a planet, -1 none.
    int first_planet(int s) const {
        for (int o = 0; o < 5; ++o) {
            if (orbit(s, o) > -1 && pget(orbit(s, o), P_KIND) == KIND_PLANET) {
                return orbit(s, o);
            }
        }
        return -1;
    }

    // Makes the first planet of the star at least large and rich in minerals.
    void improve_first_planet(int s) {
        const int p = first_planet(s);
        if (p < 0) {
            return;
        }
        if (pget(p, P_SIZE) < 3) {
            pset(p, P_SIZE, 3);
            pset(p, P_FARMS, R.farms.at(3));
        }
        if (pget(p, P_MINERALS) < 3) {
            pset(p, P_MINERALS, 3);
        }
        pset(p, P_GRAVITY, R.gravity.at(uz(pget(p, P_MINERALS))).at(uz(pget(p, P_SIZE))));
        OPENMOO2_LOG_TRACE("sim", "galaxy: the neighbour planet {} at star {} is improved", p, s);
    }

    // A star with food within reach of every home that needs food.
    void food_planets() {
        std::vector<int> non_food;  // quirk: one list for all players, never cleared between them
        for (const auto& [owner, home_p] : colonies_) {
            if (home_p <= -1 || races_.at(uz(owner)).no_food) {
                continue;
            }
            const int home = pget(home_p, P_STAR);
            if (cfg_.options.fix_generator_quirks || scarce()) {
                non_food.clear();
            }
            bool found = false;
            int nearest = 999;
            int empty_star = -1;
            int near_star = -1;
            int result = -1;
            for (int s = 1; s < star_total_; ++s) {
                if (found) {
                    break;
                }
                if (s == home) {
                    continue;
                }
                const int d = parsecs(home, s);
                if (d < nearest) {
                    nearest = d;
                    if (d <= R.home_food_parsecs) {
                        near_star = s;
                    }
                }
                if (d > R.home_food_parsecs) {
                    continue;
                }
                if (planets_of_kind3(s) == 0) {
                    if (cls(s) != BLACK_HOLE) {
                        empty_star = s;
                    }
                    continue;
                }
                found = false;
                for (int o = 0; o < 5; ++o) {
                    if (orbit(s, o) > -1 && pget(orbit(s, o), P_FOOD) > 0) {
                        found = true;
                    }
                }
                if (!found) {
                    for (int o = 0; o < 5; ++o) {
                        if (orbit(s, o) > -1) {
                            non_food.push_back(orbit(s, o));
                        }
                    }
                } else if (result == -1) {
                    result = s;
                }
            }
            if (!found) {
                if (empty_star > -1) {
                    const int o = usable_orbit(empty_star);
                    make_planet(empty_star, bodies_used_, o, true);
                    ++bodies_used_;
                    result = empty_star;
                } else if (near_star > -1) {
                    const int saved_count = bodies_used_;
                    if (non_food.empty() && (cfg_.options.fix_generator_quirks || scarce())) {
                        OPENMOO2_LOG_TRACE("sim", "galaxy: empire {} gets no food world", owner);
                        continue;  // no body near this home can be changed (the original takes one of another home)
                    }
                    if (non_food.empty()) {
                        throw GenError("no body can become a food planet near star " + std::to_string(home));
                    }
                    const int p = non_food[uz(rnd(static_cast<int>(non_food.size())) - 1)];
                    const int special = pget(p, P_SPECIAL);
                    const int s = pget(p, P_STAR);
                    bodies_used_ = p;
                    int o = -1;
                    for (int k = 0; k < 5; ++k) {
                        if (orbit(s, k) == p) {
                            o = k;
                            break;
                        }
                    }
                    if (o < 0) {
                        throw GenError("body " + std::to_string(p) + " is in no orbit of its star");
                    }
                    make_planet(s, p, o, true);
                    pset(p, P_SPECIAL, special);
                    bodies_used_ = saved_count;
                    result = s;
                }
            } else if (!non_food.empty() && result == -1) {
                result = pget(non_food[0], P_STAR);
            }
            food_worlds_.at(uz(owner)) = result;
            OPENMOO2_LOG_TRACE("sim", "galaxy: food world of empire {} is star {}", owner, result);
        }
    }

    // ---- Orion ---------------------------------------------------------------------------------------------------
    // A home planet is at this star.
    bool is_home(int s) const {
        for (int o = 0; o < 5; ++o) {
            const int p = orbit(s, o);
            if (p > -1 && std::find(home_planets_.begin(), home_planets_.end(), p) != home_planets_.end()) {
                return true;
            }
        }
        return false;
    }

    // The star is some player's food world.
    bool is_food_world(int s) const {
        const auto end = food_worlds_.begin() +
                         static_cast<std::ptrdiff_t>(std::min<std::size_t>(cfg_.players, food_worlds_.size()));
        return std::find(food_worlds_.begin(), end, s) != end;
    }

    // The star whose place Orion takes: one near the map's middle, else any that is no home or food world.
    int orion_star() {
        int cx = static_cast<int>(c_div(static_cast<std::int64_t>(dims_.whole_scale) * 253, 10)) + 21;
        int cy = static_cast<int>(c_div(static_cast<std::int64_t>(dims_.whole_scale) * 200, 10)) + 21;
        if (cfg_.options.wide()) {  // its middle is not that of the 506 x 400 pixels
            cx = ext_x_ / 2 + 21;
            cy = ext_y_ / 2 + 21;
        }
        std::vector<bool> taken(uz(star_slots_), false);
        std::vector<Pair> lst(uz(star_total_), Pair{-1, -1});
        int count = 0;
        int radius = 4;
        while (count < 4 && radius < 8) {
            for (int s = 0; s < star_total_; ++s) {
                if (taken[uz(s)] || is_home(s) || is_food_world(s)) {
                    continue;
                }
                const int d = parsecs_xy(x(s), y(s), cx, cy);
                if (d < radius) {
                    taken[uz(s)] = true;
                    if (count < static_cast<int>(lst.size())) {
                        lst[uz(count)] = {d, s};
                    }
                    ++count;
                }
            }
            ++radius;
        }
        watcom_qsort(lst, [](const Pair& a, const Pair& b) { return a.first - b.first; }, true);
        std::vector<Pair> kept;
        for (const auto& e : lst) {
            if (e.first > 0) {
                kept.push_back(e);
            }
        }
        if (kept.size() > 1) {
            return kept[uz(rnd(static_cast<int>(kept.size())) - 1)].second;
        }
        TableLoop loop{"galaxy.guarded_star", kDraws, "galaxy.size"};
        for (;;) {
            loop.step();
            const int s = rnd(star_total_) - 1;
            if (!is_home(s) && !is_food_world(s)) {
                return s;
            }
        }
    }

    // Makes star 0 the Orion system and swaps its position with the chosen star.
    void orion() {
        const int target = orion_star();
        int chosen = -1;
        for (int o = 0; o < 5; ++o) {
            if (orbit(0, o) > -1 && o > 2 && rnd(o - 1) == 1) {
                chosen = o;
            }
        }
        if (chosen < 2) {
            chosen = rnd(3) + 1;
        }
        int p = orbit(0, chosen);
        if (p == -1) {
            p = bodies_used_;
            set_orbit(0, chosen, p);
            ++bodies_used_;
        }
        for (int o = 0; o < 5; ++o) {
            if (o != chosen && orbit(0, o) != -1) {
                pset(orbit(0, o), P_KIND, KIND_ASTEROIDS);
            }
        }
        sset(0, S_SPECIAL, SPECIAL_ORION);
        if (cls(0) == BLACK_HOLE) {
            sset(0, S_CLASS, rnd(6) - 1);
        }
        const int tx = x(target);
        const int ty = y(target);
        sws(target, S_X, x(0));
        sws(target, S_Y, y(0));
        sws(0, S_X, tx);
        sws(0, S_Y, ty);
        for (int k = 0; k < kPlanetRec; ++k) {
            pset(p, k, 0);
        }
        pset_word(p, P_COLONY, 0xFFFF);
        pset(p, P_KIND, 3);
        pset(p, P_SIZE, 4);
        pset(p, P_GRAVITY, 1);
        pset(p, P_ZONE, 2);
        pset(p, P_CLIMATE, CLIMATE_GAIA);
        pset(p, P_MINERALS, 4);
        pset(p, P_SPECIAL, SPECIAL_ORION);
        pset(p, P_ORBIT, chosen);
        pset(p, P_FOOD, food_value(0, p));
        pset(p, P_FARMS, R.farms[4]);
        OPENMOO2_LOG_TRACE("sim", "galaxy: Orion (star 0) takes the place of star {}, planet {} in orbit {}", target, p,
                           chosen);
    }

    // ---- after the home worlds ---------------------------------------------------------------------------------
    // Removes random bodies until the planet table is small enough, then renumbers.
    void limit_planets(int maximum) {
        int gas = 0;
        for (int s = 0; s < star_total_; ++s) {
            for (int o = 0; o < 5; ++o) {
                if (orbit(s, o) > -1 && pget(orbit(s, o), P_KIND) == KIND_GAS_GIANT) {
                    ++gas;
                }
            }
        }
        if (bodies_used_ - gas < maximum) {
            return;
        }
        std::set<int> homes;
        for (const int p : home_planets_) {
            if (p > -1) {
                homes.insert(pget(p, P_STAR));
            }
        }
        auto copy = planets_;
        const std::size_t table = stars_.size();
        const int old = bodies_used_;
        const auto cword = [&](int rec) {
            return static_cast<std::int16_t>(
                static_cast<std::uint16_t>(copy.at(uz(rec)) | (copy.at(uz(rec + 1)) << 8)));
        };
        // Whether the lot may take a body. `spare`: Orion's planet and one with a find of its own stay, because their
        // star goes on telling of them (#2634, #2635).
        const auto may_go = [&](int idx, bool spare) {
            const int rec = idx * kPlanetRec;
            const int star = copy.at(uz(rec + P_STAR));
            if (homes.count(star) != 0 || (spare && copy.at(uz(rec + P_SPECIAL)) != 0)) {
                return false;
            }
            // quirk: the body index is used as an orbit slot of its star; beyond the star table the original reads
            // whatever follows it in memory (taken as empty here, hypothesis). Fix: the body itself.
            const std::size_t off = uz(star * kStarRec + S_ORBITS + 2 * idx);
            int o = cfg_.options.fix_generator_quirks ? idx : -1;
            if (!cfg_.options.fix_generator_quirks && off + 2 <= table) {
                o = static_cast<std::int16_t>(static_cast<std::uint16_t>(stars_[off] | (stars_[off + 1] << 8)));
            }
            // A number that is no body: again whatever lies there, which is no gas giant.
            return o > -1 && (o >= planet_slots_ || copy.at(uz(o * kPlanetRec + P_KIND)) != KIND_GAS_GIANT);
        };
        // The original never has so many bodies, only the steps of the Remake do; without both it chooses as it did.
        bool keep_finds = !cfg_.limit_as_before && (cfg_.options.fix_generator_quirks || cfg_.options.planets != 0);
        // The lot draws from the first bodies only, fewer after each one that went: is there still one it may take?
        const auto some_left = [&] {
            for (int b = 0; b < bodies_used_; ++b) {
                if (cword(b * kPlanetRec) != -2 && may_go(b, true)) {
                    return true;
                }
            }
            return false;
        };
        // Else one from behind them: an ordinary body, then a find, Orion's planet last; -1 = only homes are left.
        const auto last_way = [&] {
            int best = -1, best_rank = 3;
            for (int b = 0; b < old; ++b) {
                const int rec = b * kPlanetRec;
                if (cword(rec) == -2 || homes.count(copy.at(uz(rec + P_STAR))) != 0 ||
                    copy.at(uz(rec + P_KIND)) == KIND_GAS_GIANT) {
                    continue;
                }
                const int find = copy.at(uz(rec + P_SPECIAL));
                const int rank = find == 0 ? 0 : (find == SPECIAL_ORION ? 2 : 1);
                if (rank < best_rank) {
                    best = b;
                    best_rank = rank;
                }
            }
            return best;
        };
        TableLoop loop{"galaxy.planet_limit", 5 * kDraws, "galaxy.planet_limit"};
        while (bodies_used_ - gas >= maximum) {
            loop.step();
            int idx = rnd(bodies_used_) - 1;
            if (keep_finds && !some_left()) {  // only under a very small limit of the player's own tables
                idx = last_way();
                if (idx < 0) {
                    keep_finds = false;
                    continue;
                }
                const int star = copy.at(uz(idx * kPlanetRec + P_STAR));
                const int find = copy.at(uz(idx * kPlanetRec + P_SPECIAL));
                if (find != 0 && find != SPECIAL_ORION && sget(star, S_SPECIAL) == find) {
                    sset(star, S_SPECIAL, 0);  // the star tells of it no more
                }
            } else if (cword(idx * kPlanetRec) == -2 || !may_go(idx, keep_finds)) {
                continue;
            }
            const int rec = idx * kPlanetRec;
            --bodies_used_;
            copy.at(uz(rec)) = 0xFE;
            copy.at(uz(rec + 1)) = 0xFF;
        }
        for (int s = 0; s < star_total_; ++s) {
            for (int k = 0; k < 5; ++k) {
                set_orbit(s, k, -1);
            }
        }
        int fresh = 0;
        for (int b = 0; b < old; ++b) {
            const int rec = b * kPlanetRec;
            if (cword(rec) == -2) {
                continue;
            }
            const auto it = std::find(home_planets_.begin(), home_planets_.end(), b);
            if (it != home_planets_.end()) {
                *it = fresh;
            }
            // The home colonies are listed already (own rule tables: the shipped ones never get here).
            for (auto& colony : colonies_) {
                if (colony.second == b) {
                    colony.second = fresh;
                    break;  // a number given anew is never above the old one: do not look at it again
                }
            }
            for (int k = 0; k < kPlanetRec; ++k) {
                planets_.at(uz(fresh * kPlanetRec + k)) = copy.at(uz(rec + k));
            }
            set_orbit(copy.at(uz(rec + P_STAR)), copy.at(uz(rec + P_ORBIT)), fresh);
            ++fresh;
        }
        OPENMOO2_LOG_TRACE("sim", "galaxy: planet limit {}: {} bodies reduced to {}", maximum, old, fresh);
    }

    // A colony sits on a planet of the star.
    bool colonized(int s) const {
        for (int o = 0; o < 5; ++o) {
            if (orbit(s, o) > -1 && pget_word(orbit(s, o), P_COLONY) != -1) {
                return true;
            }
        }
        return false;
    }

    // No body at all.
    bool empty(int s) const {
        for (int o = 0; o < 5; ++o) {
            if (orbit(s, o) != -1) {
                return false;
            }
        }
        return true;
    }

    // ---- advanced start: extra colonies for every empire (docs/re/advanced-start.md) --------------------------------
    // Worth of a free planet to an empire (the AI's free planet worth); the low 16 bits are what the step stores.
    int planet_worth(int pl, int player) const {
        const auto& A = R.advanced;
        const RaceTraits& r = races_.at(uz(player));
        if (pget(pl, P_KIND) != KIND_PLANET) {
            return 0;
        }
        const int size = pget(pl, P_SIZE);
        const int ptype = pget(pl, P_CLIMATE);
        int pt = ptype;
        if (r.water_dweller) {
            pt = (ptype == 4 || ptype == 6) ? 8 : ((ptype == 5 || ptype == 8) ? 9 : ptype);
        }
        const int pct = std::min(A.climate_percent.at(uz(pt)) + A.pollution_proof_bonus * (r.pollution_proof ? 1 : 0),
                                 A.percent_cap);
        int room =
            static_cast<int>(c_div(static_cast<std::int64_t>(pct) * A.size_room.at(uz(size)) + A.room_round, 100));
        const int sub = r.underground ? (size + 1) * A.sub_room : 0;
        room += sub;
        const int tech_room = r.tech_pop5 ? A.pop_tech_room : 0;
        room = s16(room) + tech_room;
        const int pops = s16(sub + tech_room + s16(room));
        int food = pget(pl, P_FOOD);
        if (food == 0 && r.tech_food) {
            food = 1;
        }
        const std::int64_t mine = A.mine_yield.at(uz(pget(pl, P_MINERALS)));
        const std::int64_t third = s16(c_div((mine + A.third_add) * pops, A.third_div));
        std::int64_t w = 0;
        for (const auto& t : A.trait) {
            if (t[0] == r.growth) {
                w = mine * t[1] + third * t[2];
                break;
            }
        }
        if (!r.no_food) {
            w += static_cast<std::int64_t>(food) * (r.poor_food ? A.food_poor : A.food_normal);
        }
        w += A.special_worth.at(uz(pget(pl, P_SPECIAL)));
        w = static_cast<std::int32_t>(static_cast<std::uint32_t>((mine + A.mine_add) * w * pops));
        w = c_div(w, A.mine_div);
        const bool wet = ptype == 5 || ptype == 6;
        if (!wet || !r.water_dweller) {
            w = c_div((100 - (A.climate_upkeep.at(uz(ptype)) >> 2)) * w, 100);
            if (wet) {
                w = c_div(w * A.wet_num, A.wet_den);
            }
        }
        const int g = pget(pl, P_GRAVITY);
        int row = -1;
        if (g == 0) {
            row = r.light_gravity ? -1 : 0;
        } else if (g < 2) {
            row = r.light_gravity ? 0 : -1;
        } else if (g == 2 && !r.heavy_gravity) {
            row = 1;
        }
        if (row >= 0) {
            w = c_div((A.gravity_factor[uz(row)][0] + (r.tech_grav ? 1 : 0)) * w, A.gravity_factor[uz(row)][1]);
        }
        w = c_div(w, A.worth_div);
        return w > 0xFFFE ? 0xFFFF : static_cast<int>(w);
    }

    // Colonies one empire may get at an advanced start.
    int adv_limit() const {
        return static_cast<int>((c_div(static_cast<std::int64_t>(star_total_ / 2) * 10, cfg_.players) + 9) / 10 - 1);
    }

    // Bonus for a planet near the empire's own stars.
    int adv_proximity(int p, int pl) const {
        const AdvEmpire& a = adv_.at(uz(p));
        const int star = pget(pl, P_STAR);
        int total = 0;
        for (int k = 0; k < star_total_; ++k) {
            const int s = a.star_id[uz(k)];
            if (s > -1 && adv_owner_[uz(s)] == p) {
                const int d = adv_dist_[uz(s)][uz(star)];
                if (d >= 0 && d < static_cast<int>(R.advanced.proximity.size())) {
                    total += R.advanced.proximity[uz(d)];
                }
            }
        }
        return total;
    }

    // (worth, own-star flag, neighbourhood part) of a planet to an empire
    std::array<std::int32_t, 3> adv_worthiness(int p, int pl) const {
        if (pl < 0) {
            return {-1, 0, 0};
        }
        const int star = pget(pl, P_STAR);
        std::int64_t w = planet_worth(pl, p) & 0xFFFF;
        const int ex = s16(c_div(static_cast<std::int64_t>(s16(adv_proximity(p, pl))) * w, 100));
        std::int32_t flag = 0;
        if (adv_owner_[uz(star)] == p) {
            w = c_div(w * R.advanced.own_star_percent, 100);
            flag = 1;
        }
        return {static_cast<std::int32_t>(w + ex), flag, ex};
    }

    // Average worth (times 10) of the empire's chosen planets.
    int adv_average(int p) const {
        std::int64_t total = 0;
        for (int pl = 0; pl < bodies_used_; ++pl) {
            if (adv_flag_[uz(pl)] == p) {
                total += adv_worthiness(p, pl)[0];
            }
        }
        const int sel = s16(adv_[uz(p)].selected);
        if (sel == 0 && (cfg_.options.fix_advanced_start_lists || wide() || scarce())) {
            return 0;  // the original divides by zero here
        }
        if (sel == 0) {
            throw GenError("advanced start: an empire without a chosen planet is averaged");
        }
        return static_cast<int>(c_div(total * 10, sel));
    }

    // Per empire: the stars near its colonies, the free planets there, their worth, sorted best first.
    void adv_build() {
        const int n_pl = cfg_.players;
        const int near = R.advanced.near_parsecs;
        int far = 0;
        for (int p = 0; p < n_pl; ++p) {
            AdvEmpire& a = adv_[uz(p)];
            const int home = pget(home_planets_[uz(p)], P_STAR);
            if (cfg_.options.fix_advanced_start_lists) {
                far = 0;  // the original keeps the largest value of the empires before
            }
            for (int k = 1; k < star_slots_; ++k) {
                far = std::max(far, adv_dist_[uz(home)][uz(k)]);
            }
            a.far = far;
            for (int c = 1; c < star_slots_; ++c) {
                if (c >= star_total_ || sget(c, S_SPECIAL) == SPECIAL_MONSTER || adv_owner_[uz(c)] != p) {
                    continue;
                }
                for (int s = 1; s < star_total_; ++s) {
                    const int d = adv_dist_[uz(c)][uz(s)];
                    if (d > near || sget(s, S_SPECIAL) == SPECIAL_MONSTER) {
                        continue;
                    }
                    a.star_dist[uz(s)] = std::min(a.star_dist[uz(s)], d);
                    a.star_id[uz(s)] = s;
                }
            }
        }
        for (int p = 0; p < n_pl; ++p) {
            AdvEmpire& a = adv_[uz(p)];
            for (int k = 0; k < star_slots_; ++k) {
                const int st = a.star_id[uz(k)];
                if (a.star_dist[uz(k)] > near || st <= 0) {
                    continue;
                }
                for (int o = 0; o < 5; ++o) {
                    const int pl = orbit(st, o);
                    if (pl > -1 && pget(pl, P_KIND) == KIND_PLANET && a.listed[uz(pl)] == 0 &&
                        pget_word(pl, P_COLONY) == -1 && uz(a.count) < a.recs.size()) {
                        a.recs.at(uz(a.count)) = AdvRec{0, 0, 0, pl, 0};
                        ++a.count;
                        a.listed[uz(pl)] = 1;
                    }
                }
            }
        }
        for (int p = 0; p < n_pl; ++p) {
            AdvEmpire& a = adv_[uz(p)];
            for (int k = 0; k < a.count; ++k) {
                AdvRec& r = a.recs[uz(k)];
                std::array<std::int32_t, 3> v{0, 0, 0};
                // a record of planet -1: the original reads the byte before the flag table, which is not 0xFF
                if (r.planet > -1 && adv_flag_[uz(r.planet)] == -1) {
                    v = adv_worthiness(p, r.planet);
                }
                r.worth = v[0];
                r.flag = v[1];
                r.extra = v[2];
            }
            // sort the whole table by worth, best first, with the original's sort (element size 10: pivot in place);
            // the unused and stale records take part and can push listed ones out. Fix: the listed records only.
            const std::size_t listed = cfg_.options.fix_advanced_start_lists ? uz(a.count) : a.recs.size();
            std::vector<Pair> keys;
            keys.reserve(listed);
            for (std::size_t i = 0; i < listed; ++i) {
                keys.emplace_back(a.recs[i].worth, static_cast<int>(i));
            }
            watcom_qsort(
                keys,
                [](const Pair& x, const Pair& y) {
                    return static_cast<int>(static_cast<std::int32_t>(y.first) - static_cast<std::int32_t>(x.first));
                },
                true);
            std::vector<AdvRec> sorted;
            sorted.reserve(a.recs.size());
            for (const auto& [w, i] : keys) {
                sorted.push_back(a.recs[uz(i)]);
            }
            sorted.insert(sorted.end(), a.recs.begin() + static_cast<std::ptrdiff_t>(listed), a.recs.end());
            a.recs = std::move(sorted);
        }
    }

    // Index of the best listed planet the empire may still take, -1 none.
    int adv_next(int p) const {
        const AdvEmpire& a = adv_[uz(p)];
        if (a.selected >= adv_limit()) {
            return -1;
        }
        const int home = pget(home_planets_[uz(p)], P_STAR);
        const int reach =
            std::max(static_cast<int>(c_div(static_cast<std::int64_t>(s16(a.far)) * R.advanced.reach_percent, 100)),
                     cfg_.size + R.advanced.near_parsecs);
        for (int i = 0; i < a.count; ++i) {
            const int pl = a.recs[uz(i)].planet;
            if (pl <= -1 || adv_flag_[uz(pl)] != -1) {
                continue;
            }
            const int star = pget(pl, P_STAR);
            if (adv_owner_[uz(star)] > -1 && adv_owner_[uz(star)] != p) {
                continue;
            }
            if (s16(adv_dist_[uz(home)][uz(star)]) <= reach) {
                return i;
            }
        }
        return -1;
    }

    // Rounds in which every empire picks one planet, in shuffled order, until none can pick.
    void adv_choose() {
        const int n_pl = cfg_.players;
        const int limit = adv_limit();
        const int slots = lay_.slots;
        std::vector<int> order(uz(slots), -1);
        for (int p = 0; p < n_pl; ++p) {
            order[uz(p)] = p;
        }
        int left = n_pl;
        for (;;) {
            std::vector<int> chosen(uz(slots), -1);
            const std::vector<int> owners = adv_owner_;
            adv_build();
            for (int k = 0; k < R.advanced.order_swaps; ++k) {  // shuffle of the order slots, used or not
                const int u = rnd(slots) - 1;
                const int v = rnd(slots) - 1;
                if (u != v) {
                    std::swap(order[uz(u)], order[uz(v)]);
                }
            }
            for (int i = 0; i < slots; ++i) {
                const int p = order[uz(i)];
                if (p == -1) {
                    continue;
                }
                const int idx = adv_next(p);
                if (idx == -1) {
                    --left;
                    order[uz(p)] = -1;  // quirk: the slot of the empire's number, not of its turn
                } else {
                    const int pl = adv_[uz(p)].recs[uz(idx)].planet;
                    chosen[uz(p)] = idx;
                    adv_flag_[uz(pl)] = p;
                    adv_owner_[uz(pget(pl, P_STAR))] = p;
                }
            }
            int got = 0;
            for (int p = 0; p < n_pl; ++p) {
                got += chosen[uz(p)] != -1 ? 1 : 0;
            }
            if (got == n_pl) {
                for (int p = 0; p < n_pl; ++p) {
                    AdvEmpire& a = adv_[uz(p)];
                    const int idx = chosen[uz(p)];
                    const int cnt = a.count;
                    ++a.selected;
                    a.recs[uz(idx)].mark = 1;
                    a.recs[uz(idx)].worth = -32766;
                    if (cnt > 1) {
                        a.recs[uz(idx)] = a.recs[uz(cnt - 1)];
                    }
                    --a.count;
                    if (a.selected >= limit) {
                        --left;
                        order[uz(p)] = -1;
                    }
                }
            } else {
                for (int p = 0; p < n_pl; ++p) {  // quirk: the list index is used as a planet number
                    if (cfg_.options.fix_advanced_start_lists) {
                        if (chosen[uz(p)] > -1) {
                            adv_flag_[uz(adv_[uz(p)].recs[uz(chosen[uz(p)])].planet)] = -1;
                            adv_owner_ = owners;
                        }
                    } else if (chosen[uz(p)] > -1 && chosen[uz(p)] < planet_slots_) {
                        adv_flag_[uz(chosen[uz(p)])] = -1;
                    }
                }
                OPENMOO2_LOG_TRACE("sim", "advanced start: {} of {} empires found a planet, the round is taken back",
                                   got, n_pl);
                left = 0;
            }
            if (left <= 0) {
                break;
            }
        }
        OPENMOO2_LOG_TRACE("sim", "advanced start: {} chosen planets per empire at most", limit);
    }

    // Improves the chosen planets of the empires whose average worth is below the goal of the best empire's.
    void adv_improve() {
        const int n_pl = cfg_.players;
        int best = 0;
        int best_p = 0;
        for (int p = 0; p < n_pl; ++p) {
            const int v = adv_average(p);
            if (s16(best) < v) {
                best = v;
                best_p = p;
            }
        }
        PerEmpire<int> cnt{};
        for (int p = 0; p < n_pl; ++p) {
            for (int pl = 0; pl < bodies_used_; ++pl) {
                const int sp = pget(pl, P_SPECIAL);
                if (adv_flag_[uz(pl)] == p && (sp == 4 || sp == 5 || sp == 10)) {
                    ++cnt[uz(p)];
                }
            }
        }
        const int goal = static_cast<int>(c_div(static_cast<std::int64_t>(s16(best)) * R.advanced.goal_percent, 100));
        for (int p = 0; p < n_pl; ++p) {
            if (p == best_p) {
                continue;
            }
            bool done = false;
            for (int pl = 0; pl < bodies_used_ && !done; ++pl) {
                if (adv_flag_[uz(pl)] != p) {
                    continue;
                }
                const int star = pget(pl, P_STAR);
                std::array<int, 3> w{(4 - pget(pl, P_SIZE)) & 0xFF, std::max(8 - pget(pl, P_CLIMATE), 0),
                                     (4 - pget(pl, P_MINERALS)) & 0xFF};
                bool stuck = false;
                if (cnt[uz(p)] < cnt[uz(best_p)] && pget(pl, P_SPECIAL) == 0 && sget(star, S_SPECIAL) == 0) {
                    int sp = 0;
                    if (!(pl == home_planets_[uz(p)] && races_[uz(p)].artifacts)) {
                        int t = 0;
                        for (;;) {
                            sp = pick_special(star, false, 0);
                            if (sp == 4 || sp == 5 || sp == 10) {
                                t = R.advanced.special_tries;
                            } else {
                                sp = 0;
                            }
                            ++t;
                            if (t >= R.advanced.special_tries) {
                                break;
                            }
                        }
                    }
                    if (sp > 0) {
                        pset(pl, P_SPECIAL, sp);
                        ++cnt[uz(p)];
                        sset(star, S_SPECIAL, sp);
                    }
                    if (s16(adv_average(p)) >= goal) {
                        done = true;
                        OPENMOO2_LOG_TRACE("sim", "advanced start: planet {} of empire {} gets special {}", pl, p, sp);
                    }
                }
                for (int tries = 0; tries < R.advanced.improve_tries && !done && !stuck; ++tries) {
                    const int k = weighted(w);
                    if (k == -1) {
                        stuck = true;
                    } else {
                        if (k == 0) {
                            pset(pl, P_SIZE, std::min(pget(pl, P_SIZE) + 1, 4));
                        } else if (k == 1) {
                            pset(pl, P_CLIMATE, std::min(pget(pl, P_CLIMATE) + 1, 9));
                        } else {
                            pset(pl, P_MINERALS, std::min(pget(pl, P_MINERALS) + 1, 4));
                        }
                        w[uz(k)] = (w[uz(k)] - 1) & 0xFF;
                    }
                    secondary(star, pl);
                    if (s16(adv_average(p)) >= goal) {
                        done = true;
                    }
                }
            }
        }
    }

    // The extra colonies of an advanced start.
    void advanced_colonies() {
        const int n_pl = cfg_.players;
        rng_.set_seed(cfg_.seed);
        adv_dist_.assign(uz(star_slots_), std::vector<int>(uz(star_slots_), 0));
        for (int i = 0; i < star_total_; ++i) {
            for (int j = 0; j < star_total_; ++j) {
                if (i != j) {
                    adv_dist_[uz(i)][uz(j)] = parsecs(i, j);
                }
            }
        }
        adv_flag_.assign(uz(planet_slots_), -1);
        adv_owner_.assign(uz(star_slots_), -1);
        adv_.assign(uz(n_pl), AdvEmpire(star_slots_, planet_slots_));
        for (int p = 0; p < n_pl; ++p) {
            const int home_p = home_planets_.at(uz(p));
            const int star = pget(home_p, P_STAR);
            adv_[uz(p)].star_id[uz(star)] = star;
            adv_owner_[uz(star)] = p;
            adv_[uz(p)].recs[uz(home_p)] = AdvRec{1, 0, -32766, home_p, 1};
        }
        adv_choose();
        adv_improve();
        for (int pl = 0; pl < bodies_used_; ++pl) {
            if (adv_flag_[uz(pl)] != -1) {
                colonies_.emplace_back(adv_flag_[uz(pl)], pl);
                pset_word(pl, P_COLONY, static_cast<int>(colonies_.size()) - 1);
            }
        }
        OPENMOO2_LOG_TRACE("sim", "advanced start: {} colonies in all", colonies_.size());
    }

    // What the original does for every colony after the galaxy: star specials 2 and 3 vanish, natives and splinter
    // colonies (6, 7) vanish with all planet specials of the star, a stranded leader is released, artifacts set a flag.
    void settle_colony_stars() {
        for (const auto& [owner, pl] : colonies_) {
            const int s = pget(pl, P_STAR);
            const int sp = sget(s, S_SPECIAL);
            if (sp == 2 || sp == 3) {
                sset(s, S_SPECIAL, 0);
            } else if (sp == 6 || sp == 7) {
                sset(s, S_SPECIAL, 0);
                for (int o = 0; o < 5; ++o) {
                    if (orbit(s, o) != -1) {
                        pset(orbit(s, o), P_SPECIAL, 0);
                    }
                }
            } else if (sp == SPECIAL_HERO) {
                std::erase_if(stranded_, [s](const std::pair<int, int>& e) { return e.second == s; });
                sset(s, S_SPECIAL, 0);
            } else if (sp == SPECIAL_ARTIFACTS) {
                sset(s, S_ARTIFACT_FLAG, 1);
            }
        }
    }

    // The number of the monsters is worked out first and then each gets a place (#1760): with the repair of the
    // generator's faults and with every step but the usual one. Else they are placed as the original does it.
    [[nodiscard]] bool number_first() const {
        const int step = cfg_.options.space_monsters;
        return step == 0 ? cfg_.options.fix_generator_quirks && !cfg_.monsters_as_before
                         : step != 1 || !cfg_.monsters_as_before;
    }
    [[nodiscard]] bool more_monsters() const { return cfg_.options.space_monsters > 0 && number_first(); }

    // 1 for the stars a monster can guard: a planet or other body, no home, no colony, not Orion, no world with food
    // that an empire needs.
    std::vector<int> stars_to_guard() const {
        std::vector<int> free(uz(star_total_), 0);
        for (int s = 0; s < star_total_; ++s) {
            if (sget(s, S_SPECIAL) == SPECIAL_ORION || is_food_world(s)) {
                continue;
            }
            if (is_home(s) || colonized(s) || empty(s) || cls(s) == BLACK_HOLE) {
                continue;
            }
            free[uz(s)] = 1;
        }
        return free;
    }

    // A home would lose the last neighbour it is promised.
    bool needed_open(int s) const {
        return (open_promise() && last_neighbour(s)) || (rich_and_open() && last_strong_neighbour(s));
    }

    void set_guard(int s) {
        sset(s, S_SAVED_SPECIAL, sget(s, S_SPECIAL));
        sset(s, S_SPECIAL, SPECIAL_MONSTER);
        OPENMOO2_LOG_TRACE("sim", "galaxy: monster at star {}", s);
    }

    // Space monsters: as the original places them, or the number first.
    void place_monsters() {
        if (number_first()) {
            spread_monsters(monster_number());
        } else {
            place_as_original(std::min(monster_count_, static_cast<int>(R.monster_max)), true);
        }
    }

    // The original's way: up to n monsters, each at a star drawn until one is far enough from the others. The distance
    // is the map's diagonal over the root of twice the monsters that stand. Without `keep` it only counts how many find
    // a place, which is the number of monsters the original gives such a galaxy.
    int place_as_original(int n, bool keep) {
        if (n <= 0) {
            return 0;
        }
        // The map's diagonal in pixels is compared with distances in galaxy units, so on a larger map the monsters keep
        // a smaller part of it between them. In the maps of before the repair took units for both, which leaves room
        // for one or two of them (#1760). A count takes the scale of the size, so that a map with more stars, and the
        // dense cluster, have room for as many as the original's.
        const bool units = keep && cfg_.options.fix_generator_quirks;
        const std::int64_t scale = keep ? scale_ : R.size.at(cfg_.size)[5];
        const auto side = [&](int extent) {
            return units ? extent : static_cast<int>(c_div(static_cast<std::int64_t>(extent) * 10, scale));
        };
        const std::int64_t wide = side(dims_.even_x);
        const std::int64_t high = side(dims_.even_y);
        const std::int64_t far = wide * wide + high * high;
        std::vector<int> free = stars_to_guard();
        std::vector<int> placed;
        for (int k = 0; k < n; ++k) {
            const std::int64_t min_d =
                placed.empty() ? far : far / std::max<std::int64_t>(2 * static_cast<std::int64_t>(placed.size()), 1);
            int chosen = -1;
            int tries = 0;
            for (;;) {
                const int s = weighted(free);
                if (s < 0) {
                    break;  // no star left to pick (the model would fail)
                }
                // The only planet near a home that can be settled stays open, and so does the strong one.
                const bool ok = std::ranges::none_of(placed, [&](int q) { return dist2(s, q) < min_d; }) &&
                                !(keep && needed_open(s));
                if (ok) {
                    chosen = s;
                    break;
                }
                ++tries;
                if (tries > 250) {
                    break;
                }
            }
            if (chosen == -1) {
                OPENMOO2_LOG_TRACE("sim", "galaxy: {} of {} monsters placed, no star far enough", placed.size(), n);
                break;
            }
            if (keep) {
                set_guard(chosen);
            }
            free[uz(chosen)] = 0;
            placed.push_back(chosen);
        }
        return static_cast<int>(placed.size());
    }

    // How many monsters the galaxy gets: the original's number for its size and difficulty, times the step, times the
    // stars against the original's. Each hundred percent is a number of its own, rolled for as many stars as the
    // original has and counted as the original does it: so a small galaxy, which often has none, still gets some with
    // "abundant". Never more than half of the systems a monster could guard.
    int monster_number() {
        if (cfg_.options.no_space_monsters) {
            return 0;
        }
        const int usual = R.size.at(cfg_.size)[0];
        int with_bodies = 0;
        for (int s = 1; s < star_total_; ++s) {
            with_bodies += cls(s) != BLACK_HOLE && !empty(s) ? 1 : 0;
        }
        const auto roll = [&] {
            int rolled = 0;
            const int rolls = (with_bodies * usual + rnd(star_total_) - 1) / star_total_;
            for (int k = 0; k < rolls; ++k) {
                rolled += rnd(100) - 1 < R.monster_chance.at(cfg_.difficulty) ? 1 : 0;
            }
            return rolled;
        };
        int wanted = 0;
        int percent = at_step(kMonsterPercent, cfg_.options.space_monsters) * star_total_ / usual;
        for (bool first = true; percent > 0; percent -= 100, first = false) {
            const int rolled = first && star_total_ == usual ? monster_count_ : roll();
            const int found = place_as_original(std::min(rolled, static_cast<int>(R.monster_max)), false);
            for (int k = 0; k < found; ++k) {
                wanted += percent >= 100 || rnd(100) <= percent ? 1 : 0;
            }
        }
        const std::vector<int> free = stars_to_guard();
        return std::min(wanted, (static_cast<int>(std::ranges::count(free, 1)) + 1) / 2);
    }

    // Gives n monsters their places as far apart as the map allows: it begins with the distance two of them should
    // have, now in galaxy units, and lowers it until all have found a star. The stars are tried in three shuffled
    // orders.
    void spread_monsters(int n) {
        if (n <= 0) {
            return;
        }
        const std::vector<int> free = stars_to_guard();
        std::vector<int> stars;
        for (int s = 0; s < star_total_; ++s) {
            if (free[uz(s)] != 0) {
                stars.push_back(s);
            }
        }
        if (stars.empty()) {
            return;
        }
        std::array<std::vector<int>, 3> orders;
        for (std::vector<int>& order : orders) {
            order = stars;
            shuffle_list(order);
        }
        std::int64_t apart = (static_cast<std::int64_t>(dims_.even_x) * dims_.even_x +
                              static_cast<std::int64_t>(dims_.even_y) * dims_.even_y) /
                             2;
        for (;;) {
            for (const std::vector<int>& order : orders) {
                std::vector<int> placed;
                for (const int s : order) {
                    if (static_cast<int>(placed.size()) < n &&
                        std::ranges::none_of(placed, [&](int q) { return dist2(s, q) < apart; }) && !needed_open(s)) {
                        set_guard(s);
                        placed.push_back(s);
                    }
                }
                if (static_cast<int>(placed.size()) >= n || apart == 0) {
                    OPENMOO2_LOG_TRACE("sim", "galaxy: {} of {} monsters placed, {} squared units apart", placed.size(),
                                       n, apart);
                    return;
                }
                for (const int s : placed) {
                    sset(s, S_SPECIAL, sget(s, S_SAVED_SPECIAL));
                    sset(s, S_SAVED_SPECIAL, 0);
                }
            }
            apart = apart < 900 ? 0 : apart * 85 / 100;  // below a parsec the distance no longer counts
        }
    }

    // The owner code of a monster in this game; the kinds are drawn as the original's codes 10 to 14.
    [[nodiscard]] int monster_owner(int kind) const {
        return lay_.code(SpecialOwner::monster_1) + kLayout8.monster_kind(kind);  // not an empire
    }

    // Turns the marks into monster ships (and the Orion guardian) and enriches the guarded planet.
    void monsters_into_ships() {
        monster_ships_ = 0;
        monster_list_.clear();
        for (int s = star_total_ - 1; s >= 0; --s) {
            if (sget(s, S_SPECIAL) != SPECIAL_MONSTER) {
                continue;
            }
            const int kind = rnd(5) + 9;
            std::array<std::int32_t, 5> bodies{};
            for (int o = 0; o < 5; ++o) {
                const bool body = orbit(s, o) != -1 && pget(orbit(s, o), P_KIND) > 0 && pget(orbit(s, o), P_KIND) < 4;
                bodies[uz(o)] = body ? 1 : 0;
            }
            const int o = weighted(bodies);
            if (o < 0) {
                throw GenError("monster star " + std::to_string(s) + " has no body to guard");
            }
            const int p = orbit(s, o);
            rnd(5);  // placement of the monster ship
            ++monster_ships_;
            monster_list_.emplace_back(s, monster_owner(kind));
            sset(s, S_SPECIAL, sget(s, S_SAVED_SPECIAL));
            sset(s, S_SAVED_SPECIAL, 0);
            upgrade_guarded(p, kind);
            OPENMOO2_LOG_TRACE("sim", "galaxy: monster kind {} guards planet {} at star {}", kind, p, s);
        }
        for (int s = 0; s < star_total_; ++s) {
            if (sget(s, S_SPECIAL) == SPECIAL_ORION) {
                rnd(5);  // placement of the Orion guardian ship
                ++monster_ships_;
                monster_list_.emplace_back(s, lay_.code(SpecialOwner::guardian));
                break;
            }
        }
    }

    // Raises size, minerals and climate of a guarded planet and gives the system a special.
    void upgrade_guarded(int p, int kind) {
        std::array<std::int32_t, 5> sizes{};
        std::array<std::int32_t, 5> minerals{};
        std::array<std::int32_t, 10> climates{};
        bool change_climate = true;
        const int k = kind - 10;
        if (k == 0) {
            sizes[2] = sizes[3] = sizes[4] = 1;
            minerals[3] = minerals[4] = 1;
            if (pget(p, P_KIND) == KIND_PLANET) {
                change_climate = false;
            } else {
                climates.fill(1);
            }
        } else if (k == 1 || k == 4) {
            sizes[3] = sizes[4] = 1;
            minerals[3] = minerals[4] = 1;
            climates[8] = climates[9] = 1;
        } else if (k == 2) {
            sizes[2] = sizes[3] = sizes[4] = 1;
            minerals[3] = minerals[4] = 1;
            climates[8] = climates[9] = 1;
        } else if (k == 3) {
            sizes[3] = sizes[4] = 1;
            minerals[3] = minerals[4] = 1;
            if (pget(p, P_KIND) == KIND_PLANET) {
                change_climate = false;
            } else {
                climates.fill(1);
            }
        }
        pset(p, P_KIND, KIND_PLANET);
        int v = weighted(sizes);
        if (v > pget(p, P_SIZE)) {
            pset(p, P_SIZE, v);
        }
        v = weighted(minerals);
        if (v > pget(p, P_MINERALS)) {
            pset(p, P_MINERALS, v);
        }
        if (change_climate) {
            v = weighted(climates);
            if (v > pget(p, P_CLIMATE)) {
                pset(p, P_CLIMATE, v);
            }
        }
        const int s = pget(p, P_STAR);
        secondary(s, p);
        const unsigned excluded = kind == 12 ? 0xA96U : (kind == 13 ? 0xF4EU : 2U);
        bool has_special = false;
        for (int o = 0; o < 5; ++o) {
            if (orbit(s, o) > -1 && pget(orbit(s, o), P_SPECIAL) > 0) {
                has_special = true;
            }
        }
        bool redo = !has_special;
        const int cur = sget(s, S_SPECIAL);
        if (has_special && cur < 32 && ((excluded >> cur) & 1U) != 0U) {
            for (int o = 0; o < 5; ++o) {
                if (orbit(s, o) > -1) {
                    pset(orbit(s, o), P_SPECIAL, 0);
                }
            }
            redo = true;
        }
        if (redo) {
            TableLoop loop{"galaxy.guarded_special", 1000, "galaxy.special_weights"};
            for (;;) {
                loop.step();
                pick_special(s, true, excluded);
                if (sget_signed(s, S_SPECIAL) > 0) {
                    break;
                }
            }
        }
    }

    // Links one wormhole pair per counted special.
    void wormholes() {
        std::set<int> homes;
        for (const int p : home_planets_) {
            if (p > -1) {
                homes.insert(pget(p, P_STAR));
            }
        }
        for (int w = 0; w < wormhole_count_; ++w) {
            int a = -1;
            int tries = 0;
            for (;;) {
                const int r = rnd(star_total_ - 1);
                if (r != 0 && homes.count(r) == 0 && sget(r, S_SPECIAL) == 0 && !empty(r) && cls(r) != BLACK_HOLE &&
                    wormhole_of(r) == -1) {
                    a = r;
                }
                ++tries;
                if (tries > 200 || a != -1) {
                    break;
                }
            }
            OPENMOO2_LOG_TRACE("sim", "galaxy: wormhole end at star {} after {} tries (-1 none)", a, tries);
            if (a != -1) {
                link_wormhole(a, homes);
            }
        }
    }

    // fix.galaxy.lone_wormhole: a star that found no partner has none. Done after all wormholes are drawn, so that no
    // draw changes.
    void clear_lone_wormholes() {
        for (int s = 1; s < star_total_; ++s) {
            if (wormhole_of(s) == 0 && wormhole_of(0) != s) {
                sset(s, S_WORMHOLE, 0xFF);
                OPENMOO2_LOG_TRACE("sim", "galaxy: star {} loses its wormhole without a partner", s);
            }
        }
    }

    // Draws a partner star for `a` that is far enough away; without one the star keeps the mark 0.
    void link_wormhole(int a, const std::set<int>& homes) {
        std::array<int, 20> cand{};
        cand.fill(-1);
        int count = 0;
        for (int b = 0; b < star_total_; ++b) {
            if (parsecs(a, b) > cfg_.size + 3 && homes.count(b) == 0 && wormhole_of(b) == -1 && cls(b) != BLACK_HOLE &&
                sget(b, S_SPECIAL) == 0 && b != a) {
                cand[uz(count)] = b;
                ++count;
                if (count == 19) {
                    break;
                }
            }
        }
        int chosen = -1;
        if (count > 0) {
            int removed = 0;
            for (int k = 0; k < count; ++k) {
                const int b = cand[uz(k)];
                if (wormhole_of(b) > 0 || empty(b)) {
                    ++removed;
                    cand[uz(k)] = -1;
                }
            }
            if (removed < count) {
                for (int k = 0; k < count * 5 / 3; ++k) {
                    const int u = rnd(count);
                    const int v = rnd(count);
                    if (u == v || cand[uz(u)] == -1 || cand[uz(v)] == -1) {
                        continue;
                    }
                    std::swap(cand[uz(u)], cand[uz(v)]);
                }
                int k2 = 1;
                for (int k = 0; k < count; ++k) {
                    if (cand[uz(k)] != -1 && rnd(k2) == 1) {
                        chosen = cand[uz(k)];  // as for the home group: the divisor grows only on a take
                        ++k2;
                    }
                }
            }
        }
        if (chosen > -1) {
            sset(chosen, S_WORMHOLE, a);
            sset(a, S_WORMHOLE, chosen);
        } else {
            sset(a, S_WORMHOLE, 0);
        }
        OPENMOO2_LOG_TRACE("sim", "galaxy: wormhole from star {} to star {}", a, chosen);
    }

    // A leader for every star with the stranded-leader special: up to 100 picks among the first 38 leaders, a leader
    // whose state byte is -1 (free) takes the star; without one the special is removed.
    void maroon_heroes() {
        for (int s = 0; s < star_total_; ++s) {
            if (sget(s, S_SPECIAL) != SPECIAL_HERO) {
                continue;
            }
            int taken = -1;
            for (int k = 0; k < 100; ++k) {
                const int h = rnd(38) - 1;
                if (leader_state_.at(uz(h)) == -1) {
                    taken = h;
                    break;
                }
            }
            if (taken == -1) {
                sset(s, S_SPECIAL, 0);
            } else {
                leader_state_[uz(taken)] = 5;
                stranded_.emplace_back(taken, s);
            }
            OPENMOO2_LOG_TRACE("sim", "galaxy: star {}, stranded leader {} (-1 none, the special is removed)", s,
                               taken);
        }
    }

    // ---- output ----------------------------------------------------------------------------------------------
    // Copies the records into the result.
    GeneratedGalaxy result() const {
        GeneratedGalaxy g;
        g.width = static_cast<std::uint16_t>(ext_x_);
        g.height = static_cast<std::uint16_t>(ext_y_);
        g.dimensions = dims_;
        for (int s = 0; s < star_total_; ++s) {
            GeneratedStar st;
            st.name_index = name_index_[uz(s)];
            st.x = static_cast<std::int16_t>(x(s));
            st.y = static_cast<std::int16_t>(y(s));
            st.size = static_cast<std::uint8_t>(sget(s, S_SIZE));
            st.owner = static_cast<std::int8_t>(sget_signed(s, S_OWNER));
            st.picture = static_cast<std::uint8_t>(sget(s, S_PICTURE));
            st.spectral = static_cast<StarClass>(cls(s));
            st.special = static_cast<std::uint8_t>(sget(s, S_SPECIAL));
            st.wormhole = static_cast<std::int16_t>(wormhole_of(s));
            for (int o = 0; o < 5; ++o) {
                st.orbits[uz(o)] = static_cast<std::int16_t>(orbit(s, o));
            }
            for (int k = 0; k < 9; ++k) {
                st.blocked_lanes[uz(k)] = static_cast<std::uint8_t>(sget(s, S_BLOCKED + k));
            }
            st.visited = static_cast<std::uint8_t>(sget(s, S_VISITED));
            st.in_nebula = static_cast<std::uint8_t>(sget(s, S_IN_NEBULA));
            g.stars.push_back(st);
        }
        const auto planet_record = [this](int p) {
            GeneratedPlanet pl;
            pl.colony = static_cast<std::int16_t>(pget_word(p, P_COLONY));
            pl.star = static_cast<std::uint8_t>(pget(p, P_STAR));
            pl.orbit = static_cast<std::uint8_t>(pget(p, P_ORBIT));
            pl.kind = static_cast<std::uint8_t>(pget(p, P_KIND));
            pl.size = static_cast<std::uint8_t>(pget(p, P_SIZE));
            pl.gravity = static_cast<std::uint8_t>(pget(p, P_GRAVITY));
            pl.zone = static_cast<std::uint8_t>(pget(p, P_ZONE));
            pl.climate = static_cast<std::uint8_t>(pget(p, P_CLIMATE));
            pl.picture = static_cast<std::uint8_t>(pget(p, P_PICTURE));
            pl.minerals = static_cast<std::uint8_t>(pget(p, P_MINERALS));
            pl.food = static_cast<std::uint8_t>(pget(p, P_FOOD));
            pl.farms = static_cast<std::uint8_t>(pget(p, P_FARMS));
            pl.special = static_cast<std::uint8_t>(pget(p, P_SPECIAL));
            return pl;
        };
        for (int p = 0; p < bodies_used_; ++p) {
            g.planets.push_back(planet_record(p));
        }
        for (int p = bodies_used_; p < planet_slots_ && pget(p, P_KIND) != 0; ++p) {
            g.planet_leftovers.push_back(planet_record(p));
        }
        g.nebulae = nebulae_;
        g.nebula_slots = nebula_slots_;
        g.home_planets = home_planets_;
        for (const auto& [owner, planet] : colonies_) {
            g.colonies.emplace_back(owner, planet);
        }
        g.food_worlds.assign(food_worlds_.begin(), food_worlds_.begin() + cfg_.players);
        for (const int v : leader_state_) {
            g.leaders.push_back(static_cast<std::int8_t>(v));
        }
        for (const auto& [h, s] : stranded_) {
            g.stranded.emplace_back(h, s);
        }
        g.draws = rng_.calls();
        g.tries = tries_;
        g.star_maps = star_maps_;
        g.reach_rounds = reach_rounds_;
        g.offers = offers_;
        g.rng_after = rng_after_;
        g.monster_ships = static_cast<std::uint8_t>(monster_ships_);
        g.monster_list = monster_list_;
        return g;
    }
};

}  // namespace

// Checks the settings and runs the generator; any failure comes back as a text.
Expected<GeneratedGalaxy, std::string> generate_galaxy(const GalaxyRules& rules, const GalaxyInputs& inputs,
                                                       const GalaxySettings& settings) {
    if (settings.size >= kGalaxySizes || settings.age >= kGalaxyAges || settings.difficulty >= kDifficulties) {
        OPENMOO2_LOG_TRACE("sim", "galaxy generator: settings out of range: size {}, age {}, difficulty {}",
                           static_cast<int>(settings.size), static_cast<int>(settings.age),
                           static_cast<int>(settings.difficulty));
        return Unexpected{"galaxy settings out of range: size " + std::to_string(settings.size) + " (0..3), age " +
                          std::to_string(settings.age) + " (0..2), difficulty " + std::to_string(settings.difficulty) +
                          " (0..4)"};
    }
    if (settings.players < 1 || settings.players > kMostEmpires) {
        return Unexpected{"players must be 1.." + std::to_string(kMostEmpires) + ", is " +
                          std::to_string(settings.players)};
    }
    if (!settings.races.empty() && settings.races.size() != settings.players) {
        return Unexpected{"races: " + std::to_string(settings.races.size()) + " given for " +
                          std::to_string(settings.players) + " players"};
    }
    if (!settings.leaders.empty() && settings.leaders.size() != 67) {
        return Unexpected{"leaders: 67 states expected, " + std::to_string(settings.leaders.size()) + " given"};
    }
    const GalaxyDimensions dims = galaxy_dimensions(rules, settings.size, settings.options, settings.shape_as_high);
    const int stars = dims.stars;
    if (stars > kMostStars) {
        return Unexpected{"the galaxy would have " + std::to_string(stars) + " stars, at most " +
                          std::to_string(kMostStars) + " are possible"};
    }
    // What the reader of saves would refuse is never made. A map beyond the original's tables has got larger ones.
    if (!fits_larger_tables(dims.extent_x, dims.extent_y, dims.whole_scale)) {
        return Unexpected{"the map would have " + std::to_string(dims.extent_x) + " x " +
                          std::to_string(dims.extent_y) + " units at scale " + std::to_string(dims.whole_scale) +
                          ", at most " + std::to_string(kLargerWidth) + " x " + std::to_string(kLargerHeight) + " at " +
                          std::to_string(kLeastMapScale) + " to " + std::to_string(kLargerMapScale) +
                          " are possible (galaxy.size)"};
    }
    if (inputs.star_names.size() < static_cast<std::size_t>(stars) || inputs.star_names.size() > 4096) {
        return Unexpected{"the star name list has " + std::to_string(inputs.star_names.size()) + " names, at least " +
                          std::to_string(stars) + " are needed"};
    }
    if (inputs.nebula_width >= dims.map_width || inputs.nebula_height >= dims.map_height) {
        return Unexpected{"nebula picture " + std::to_string(inputs.nebula_width) + " x " +
                          std::to_string(inputs.nebula_height) + " does not fit the map"};
    }
    const std::string players = settings.secret_players ? "a secret number of" : std::to_string(settings.players);
    try {
        OPENMOO2_LOG_INFO(
            "sim", "galaxy generator: seed {}, size {}, age {}, {} players, difficulty {}, start tech {}, options {}",
            seed_told(settings), static_cast<int>(settings.size), static_cast<int>(settings.age), players,
            static_cast<int>(settings.difficulty), static_cast<int>(settings.tech),
            settings.options.any() ? "changed" : "original");
        return Generator(rules, inputs, settings).run();
    } catch (const NoPlaceError& e) {
        OPENMOO2_LOG_INFO("sim", "galaxy generator: seed {}: {} homes found no place on {} maps", seed_told(settings),
                          players, kMostTries);
        return Unexpected{std::string{e.what()}};
    } catch (const std::exception& e) {
        OPENMOO2_LOG_TRACE("sim", "galaxy generator failed (seed {}): {}", seed_told(settings), e.what());
        return Unexpected{std::string("galaxy generator failed (seed ") + seed_told(settings) + "): " + e.what()};
    }
}

bool lane_near_circle(std::int64_t cx, std::int64_t cy, std::int64_t r, std::int64_t x1, std::int64_t y1,
                      std::int64_t x2, std::int64_t y2) {
    return lane_near(cx, cy, r, x1, y1, x2, y2);
}

}  // namespace openmoo2::sim
