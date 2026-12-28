// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The colony's ground as the original builds it: which building stands in which cell, roads and plants.
#include "openmoo2/ui/colony_layout.hpp"

#include <algorithm>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/building_rules.hpp"
#include "openmoo2/sim/rng.hpp"

namespace openmoo2::ui {
namespace {

// The grid's cell count and a cell position.
constexpr int kMaxBuildings = kGridSide * kGridSide;

struct Pos {
    int a = -1;
    int b = -1;
};

// The 7 x 7 corner points (x, y) of the ground grid; cell (a, b) lies between corner (a, b) and (a + 1, b + 1).
constexpr std::array<std::array<std::array<int, 2>, 7>, 7> kCorners{{
    {{{316, 492}, {225, 461}, {153, 428}, {96, 401}, {50, 379}, {10, 361}, {-21, 348}}},
    {{{406, 461}, {316, 430}, {242, 404}, {182, 381}, {130, 363}, {88, 346}, {53, 333}}},
    {{{480, 430}, {391, 403}, {317, 381}, {255, 362}, {204, 348}, {158, 334}, {121, 322}}},
    {{{539, 403}, {454, 382}, {380, 363}, {319, 348}, {264, 335}, {219, 322}, {180, 312}}},
    {{{587, 382}, {505, 363}, {434, 348}, {372, 334}, {318, 323}, {271, 312}, {232, 303}}},
    {{{629, 364}, {549, 349}, {479, 335}, {419, 323}, {367, 314}, {318, 303}, {277, 295}}},
    {{{666, 351}, {586, 336}, {517, 324}, {459, 313}, {409, 304}, {360, 295}, {320, 288}}},
}};
// The original's draw order of the 49 road nodes (a, b): the anti-diagonals of a + b falling, a rising. The table has a
// slip: the third node of the sum-9 diagonal is (4, 3) instead of (4, 5), so node (4, 5) is never drawn (its segment
// of entry 75 stays invisible) and node (4, 3) is drawn twice (the second time with the sum-7 diagonal).
constexpr std::array<std::array<int, 2>, 49> kRoadDrawOrder{{
    {6, 6}, {5, 6}, {6, 5}, {4, 6}, {5, 5}, {6, 4}, {3, 6}, {4, 3}, {5, 4}, {6, 3}, {2, 6}, {3, 5}, {4, 4},
    {5, 3}, {6, 2}, {1, 6}, {2, 5}, {3, 4}, {4, 3}, {5, 2}, {6, 1}, {0, 6}, {1, 5}, {2, 4}, {3, 3}, {4, 2},
    {5, 1}, {6, 0}, {0, 5}, {1, 4}, {2, 3}, {3, 2}, {4, 1}, {5, 0}, {0, 4}, {1, 3}, {2, 2}, {3, 1}, {4, 0},
    {0, 3}, {1, 2}, {2, 1}, {3, 0}, {0, 2}, {1, 1}, {2, 0}, {0, 1}, {1, 0}, {0, 0},
}};

// A coordinate of a corner point.
constexpr int corner(int a, int b, int axis) {
    return kCorners[static_cast<std::size_t>(a)][static_cast<std::size_t>(b)][static_cast<std::size_t>(axis)];
}
constexpr int kNodeSide = kGridSide + 1;  // road nodes: the corners of the cells

// Builds one layout; the random draws must keep the original's order.
class Builder {
public:
    Builder(const sim::ColonyView& view, const PlantSizeFn& plant_size)
        : view_(view), rng_(view.colony), plant_size_(plant_size) {}

    // The ground battle's variant: buildings in the drawing order, no satellites, roads or plants.
    ColonyLayout run_battlefield() {
        ColonyLayout out;
        int placed = 0;
        const auto put = [&](int id) {
            if (placed < kBattlefieldBuildings) {
                const std::uint8_t picture =
                    id == kHouse ? house_picture(house_count() + view_.colony) : static_cast<std::uint8_t>(id);
                const auto& [a, b] = cell_draw_order()[static_cast<std::size_t>(placed++)];
                at(a, b) = picture;
            }
        };
        for (std::size_t id = 0; id < sim::kBuildingFlagCount; ++id) {
            if (view_.buildings[id] && sim::kBuildingRules[id].kind != sim::kSatelliteKind) {
                put(static_cast<int>(id));
            }
        }
        for (int h = 0; h < view_.population / 3 + 1; ++h) {
            put(kHouse);
        }
        sort();
        out.cell = cell_;
        return out;
    }

    // The colony screen's layout: buildings at random cells, houses, sorting, roads and plants.
    ColonyLayout run() {
        ColonyLayout out;
        int placed = 0;
        for (std::size_t id = 0; id < sim::kBuildingFlagCount; ++id) {
            if (!view_.buildings[id]) {
                continue;
            }
            if (sim::kBuildingRules[id].kind == sim::kSatelliteKind) {
                // A satellite is hidden by the better one next to it (ids 40 / 8 by 8 / 41).
                const bool hidden =
                    (id == 40 && (view_.buildings[8] || view_.buildings[41])) || (id == 8 && view_.buildings[41]);
                if (!hidden) {
                    out.satellites.push_back(static_cast<std::uint8_t>(id));
                }
            } else {
                insert(static_cast<int>(id), placed++);
            }
        }
        for (int h = 0; h < view_.population / 3 + 1; ++h) {
            if (placed < kMaxBuildings) {
                insert(kHouse, placed++);
            }
        }
        sort();
        jitter_houses();
        // Building 9 sits at the centre-ish cell (1,1) when it exists.
        const auto [found, pos] = find(9);
        if (found && at(1, 1) != 0) {
            std::swap(at(1, 1), at(pos.a, pos.b));
        }
        out.cell = cell_;
        build_roads();
        out.roads = road_pictures();
        if (plant_size_) {
            build_plants(out);
        }
        return out;
    }

private:
    static constexpr int kHouse = -3;

    // A building's kind from the rule table.
    [[nodiscard]] static int kind_of(int id) { return sim::kBuildingRules[static_cast<std::size_t>(id)].kind; }

    // The houses take the four pictures in turn, beginning with the colony's number.
    [[nodiscard]] static std::uint8_t house_picture(int number) {
        return kHouseIds[static_cast<std::size_t>(number % 4 + 1) % 4];
    }

    [[nodiscard]] int house_count() const {
        int n = 0;
        for (const auto& row : cell_) {
            for (const std::uint8_t v : row) {
                n += std::ranges::find(kHouseIds, v) != kHouseIds.end() ? 1 : 0;
            }
        }
        return n;
    }

    // The cell of the house picture, or of the cheapest building when the grid is full (first house wins).
    [[nodiscard]] Pos replacement(int id) const {
        if (id < 0) {
            return {};
        }
        std::uint32_t best = 1000;
        Pos pos{0, 0};
        for (int a = 0; a < kGridSide; ++a) {
            for (int b = 0; b < kGridSide; ++b) {
                const std::uint8_t v = at(a, b);
                if (std::ranges::find(kHouseIds, v) != kHouseIds.end()) {
                    pos = {a, b};
                    best = 0;
                } else if (sim::kBuildingRules[v].cost < best) {
                    pos = {a, b};
                    best = sim::kBuildingRules[v].cost;
                }
            }
        }
        return pos;
    }

    // Puts a building or house at a random free cell, else over a house or the cheapest one.
    void insert(int id, int placed) {
        const int number = house_count() + view_.colony;
        Pos pos;
        if (placed >= kMaxBuildings) {
            pos = replacement(id);
        } else {
            std::uint32_t n = 0;
            for (int a = 0; a < kGridSide; ++a) {
                for (int b = 0; b < kGridSide; ++b) {
                    if (at(a, b) == 0 && rng_.rnd(++n) == 1) {
                        pos = {a, b};
                    }
                }
            }
            if (pos.a < 0 || (pos.b < 0 && id != kHouse)) {
                pos = replacement(id);
            }
            if (pos.a < 0 || pos.b < 0) {
                return;
            }
        }
        if (id >= 0) {
            at(pos.a, pos.b) = static_cast<std::uint8_t>(id);
        } else if (id == kHouse) {
            at(pos.a, pos.b) = house_picture(number);
        } else {
            at(pos.a, pos.b) = kGridFiller;
        }
    }

    // Up to 6 passes: a cell whose kind is larger than its neighbour's (diagonal, a, b) swaps with it.
    void sort() {
        for (int pass = 0; pass < kGridSide; ++pass) {
            bool swapped = false;
            for (int a = 0; a < kGridSide; ++a) {
                for (int b = 0; b < kGridSide; ++b) {
                    if (a + 1 >= kGridSide || b + 1 >= kGridSide) {
                        continue;
                    }
                    const Pos others[] = {{a + 1, b + 1}, {a + 1, b}, {a, b + 1}};
                    for (const Pos& o : others) {
                        const std::uint8_t x = at(a, b);
                        const std::uint8_t y = at(o.a, o.b);
                        if (kind_of(x) > kind_of(y) && x != 0 && y != 0) {
                            at(a, b) = y;
                            at(o.a, o.b) = x;
                            swapped = true;
                        }
                    }
                }
            }
            if (!swapped) {
                break;
            }
        }
    }

    // Scan row-major: stops at the id; every empty cell passed draws rnd(n) (a candidate, only returned when `id` does
    // not exist: then "not found" for ids >= 0). The draws must happen exactly as in the original.
    [[nodiscard]] std::pair<bool, Pos> find(int id) {
        std::uint32_t n = 0;
        Pos candidate{0, 0};
        for (int a = 0; a < kGridSide; ++a) {
            for (int b = 0; b < kGridSide; ++b) {
                if (at(a, b) == id) {
                    return {true, {a, b}};
                }
                if (at(a, b) == 0 && rng_.rnd(++n) == 1) {
                    candidate = {a, b};
                }
            }
        }
        return {false, candidate};
    }

    // The original moves the houses a little: the target cell is (t, t) (it uses the row for both coordinates; the
    // column offset only counts iterations).
    void jitter_houses() {
        for (std::size_t c = 0; c < 8; ++c) {
            const auto [found, pos] = find(kHouseIds[c % 4]);
            if (!found) {
                continue;
            }
            bool moved = false;
            for (int ds = 1; ds >= -1 && !moved; --ds) {
                for (int dc = 1; dc >= -1 && !moved; --dc) {
                    const int t = std::clamp(pos.a - ds, 0, kGridSide - 1);
                    bool swap = false;
                    if (at(t, t) != 0 && rng_.rnd(3) == 1) {
                        swap = true;
                    }
                    if (!swap && rng_.rnd(3) == 1) {
                        swap = true;
                    }
                    if (swap) {
                        std::swap(at(t, t), at(pos.a, pos.b));
                        moved = true;
                    }
                }
            }
        }
    }

    // Road segments of the corner nodes: [a][b][d] with d 0 = one picture family, 1 = the other (the original has two
    // more directions that nothing ever sets in 1.31: its "link the buildings" step is empty).
    void build_roads() {
        for (int a = 0; a < kGridSide; ++a) {
            for (int b = 0; b < kGridSide; ++b) {
                if (at(a, b) == 0) {
                    continue;  // the empty cells' bridge handling never fires (no bridges are set)
                }
                road_[a][b][rng_.rnd(2) == 1 ? 0 : 1] = true;
                if (rng_.rnd(2) != 1) {
                    road_[a + 1][b][0] = true;
                }
                if (rng_.rnd(2) != 1) {
                    road_[a][b + 1][1] = true;
                }
            }
        }
    }

    // COLROADS.LBX entry of a segment: family 0 = 6 a + b (a 0..6, b 0..5), family 1 = 42 + 7 a + b (a 0..5, b 0..6).
    // Drawn node by node in the original's fixed order (kRoadDrawOrder), family 0 before 1.
    [[nodiscard]] std::vector<std::uint16_t> road_pictures() const {
        std::vector<std::uint16_t> out;
        for (const auto& [a, b] : kRoadDrawOrder) {
            if (road_[a][b][0]) {
                out.push_back(static_cast<std::uint16_t>(6 * a + b));
            }
            if (road_[a][b][1]) {
                out.push_back(static_cast<std::uint16_t>(42 + 7 * a + b));
            }
        }
        return out;
    }

    // Present segments around the cell's edge: (a,b) both families, (a,b+1) family 0, (a+1,b) family 1.
    [[nodiscard]] int roads_around(int a, int b) const {
        return (road_[a][b][0] ? 1 : 0) + (road_[a][b][1] ? 1 : 0) + (road_[a][b + 1][0] ? 1 : 0) +
               (road_[a + 1][b][1] ? 1 : 0);
    }

    // The plant family of the planet type; some types draw for it (the original's order of draws).
    [[nodiscard]] int plant_type() {
        switch (view_.planet_type) {
            case 0:
                return rng_.rnd(2) == 1 ? 5 : 9;
            case 1:
            case 2:
                return rng_.rnd(2) == 1 ? 6 : 4;
            case 3:
                return 8;
            case 5:
                switch (rng_.rnd(4)) {
                    case 1:
                        return 7;
                    case 2:
                        return 9;
                    case 3:
                        return 11;
                    default:
                        return 4;
                }
            case 6:
                return 10;
            case 7:
                return 1;
            case 8:
            case 9:
                switch (rng_.rnd(4)) {
                    case 1:
                        return 12;
                    case 2:
                        return 3;
                    case 3:
                        return 0;
                    default:
                        return 2;
                }
            default:
                return 4;
        }
    }

    // COLVEGGI.LBX entry of a plant: family * 8 + size, the size a random 0..7 minus half of a + b (not below 0).
    [[nodiscard]] int plant_entry(int a, int b) {
        const int roll = static_cast<int>(rng_.rnd(8));
        const int type = plant_type();
        return type * 8 + std::max(0, roll - 1 - (a + b) / 2);
    }

    // The plants of every empty cell, after the roads (the draws follow each other in this order). The chance grows
    // with the roads around the cell; a cell with a road segment on its first two edges stays bare (never, here).
    void build_plants(ColonyLayout& out) {
        int building_count = 0;
        for (std::size_t id = 1; id < sim::kBuildingFlagCount; ++id) {
            building_count += view_.buildings[id] ? 1 : 0;
        }
        for (int a = 0; a < kGridSide; ++a) {
            for (int b = 0; b < kGridSide; ++b) {
                if (at(a, b) != 0) {
                    continue;
                }
                const int roads = roads_around(a, b);
                const int roll = static_cast<int>(rng_.rnd(7));
                if (!(roll - 2 < roads)) {
                    if (roads != 0) {
                        continue;
                    }
                    static_cast<void>(rng_.rnd(static_cast<std::uint32_t>(building_count + 2)));
                }
                for (int k = 0; k < 2; ++k) {
                    if (rng_.rnd(3) != 1) {
                        continue;
                    }
                    const int entry = plant_entry(a, b);
                    const auto [w, h] = plant_size_(static_cast<std::size_t>(entry));
                    const int cx = (corner(a, b, 0) + corner(a + 1, b + 1, 0)) / 2;
                    const int cy = (corner(a, b, 1) + corner(a + 1, b + 1, 1)) / 2;
                    const int x = cx + static_cast<int>(rng_.rnd(static_cast<std::uint32_t>(w))) - w / 2;
                    const int y = cy + static_cast<int>(rng_.rnd(static_cast<std::uint32_t>(h))) - h / 4;
                    out.plants[static_cast<std::size_t>(a)][static_cast<std::size_t>(b)].push_back(
                        {static_cast<std::uint16_t>(entry), static_cast<std::int16_t>(x),
                         static_cast<std::int16_t>(y)});
                }
            }
        }
    }

    [[nodiscard]] std::uint8_t& at(int a, int b) {
        return cell_[static_cast<std::size_t>(a)][static_cast<std::size_t>(b)];
    }
    [[nodiscard]] std::uint8_t at(int a, int b) const {
        return cell_[static_cast<std::size_t>(a)][static_cast<std::size_t>(b)];
    }

    const sim::ColonyView& view_;
    sim::Rng rng_;
    const PlantSizeFn& plant_size_;
    std::array<std::array<std::uint8_t, kGridSide>, kGridSide> cell_{};
    bool road_[kNodeSide][kNodeSide][2]{};
};

}  // namespace

// The layouts of the colony screen and of the ground battle.
ColonyLayout build_colony_layout(const sim::ColonyView& view, const PlantSizeFn& plant_size) {
    OPENMOO2_LOG_TRACE("ui", "colony layout: colony {}, population {}, planet type {}", view.colony, view.population,
                       view.planet_type);
    return Builder(view, plant_size).run();
}

ColonyLayout build_battlefield_layout(const sim::ColonyView& view) {
    static const PlantSizeFn no_plants;
    return Builder(view, no_plants).run_battlefield();
}

// The order the cells are drawn in: back to front.
const std::array<std::array<std::uint8_t, 2>, 36>& cell_draw_order() noexcept {
    static constexpr std::array<std::array<std::uint8_t, 2>, 36> order{{
        {5, 5}, {5, 4}, {4, 5}, {5, 3}, {3, 5}, {4, 4}, {5, 2}, {2, 5}, {4, 3}, {3, 4}, {5, 1}, {1, 5},
        {4, 2}, {2, 4}, {3, 3}, {5, 0}, {0, 5}, {4, 1}, {1, 4}, {2, 3}, {3, 2}, {4, 0}, {0, 4}, {3, 1},
        {1, 3}, {2, 2}, {3, 0}, {0, 3}, {2, 1}, {1, 2}, {2, 0}, {0, 2}, {1, 1}, {1, 0}, {0, 1}, {0, 0},
    }};
    return order;
}

// See the header.
std::int32_t ground_horizon(const ColonyLayout& shown) noexcept {
    const auto stands = [&](std::size_t a, std::size_t b) { return shown.cell.at(a).at(b) != 0; };
    if (stands(0, 0) || stands(1, 0) || stands(0, 1) || stands(1, 1)) {
        return 430;
    }
    return stands(2, 0) || stands(0, 2) || stands(2, 1) || stands(1, 2) || stands(2, 2) ? 404 : kGroundHorizon;
}

// See the header.
bool building_came_back(const sim::ColonyView& before, const sim::ColonyView& now) noexcept {
    for (std::size_t id = 0; id < now.buildings.size(); ++id) {
        if (now.buildings[id] && !before.buildings[id]) {
            return true;
        }
    }
    return false;
}

// The occupied cell at a point, the front one first: its box, else its ground quadrilateral.
std::optional<std::pair<std::uint8_t, std::uint8_t>> building_cell_at(const ColonyLayout& layout, int x,
                                                                      int y) noexcept {
    const auto& order = cell_draw_order();
    const auto front_first = [&](const auto& hit) -> std::optional<std::pair<std::uint8_t, std::uint8_t>> {
        for (std::size_t k = order.size(); k-- > 0;) {
            const auto [a, b] = order[k];
            if (layout.cell[a][b] != 0 && hit(a, b)) {
                return std::pair{a, b};
            }
        }
        return std::nullopt;
    };
    const auto box = front_first([&](int a, int b) {
        const int cx = (corner(a, b, 0) + corner(a + 1, b + 1, 0)) / 2;
        const int cy = (corner(a, b, 1) + corner(a + 1, b + 1, 1)) / 2;
        return x >= cx - 20 && x <= cx + 20 && y >= cy - 30 && y <= cy + 10;
    });
    if (box) {
        return box;
    }
    return front_first([&](int a, int b) {
        // Inside the convex quadrilateral of the cell's corners: on one side of all four edges.
        const std::array<std::array<int, 2>, 4> q{{{corner(a, b, 0), corner(a, b, 1)},
                                                   {corner(a + 1, b, 0), corner(a + 1, b, 1)},
                                                   {corner(a + 1, b + 1, 0), corner(a + 1, b + 1, 1)},
                                                   {corner(a, b + 1, 0), corner(a, b + 1, 1)}}};
        int left = 0;
        int right = 0;
        for (std::size_t k = 0; k < q.size(); ++k) {
            const auto& p = q[k];
            const auto& n = q[(k + 1) % q.size()];
            const int side = (n[0] - p[0]) * (y - p[1]) - (n[1] - p[1]) * (x - p[0]);
            left += side > 0 ? 1 : 0;
            right += side < 0 ? 1 : 0;
        }
        return left == 0 || right == 0;
    });
}

// Road pieces that lie beyond the original's 640 columns.
std::vector<EdgeRoad> colony_edge_roads(const ColonyLayout& layout) {
    // Two corners (a, b) of the ground lie next to an edge or beyond it: (0, 5) and (0, 6) at the left, (6, 0) at the
    // right. Every segment that ends there, and the parallel one that ends one corner further inside.
    struct End {
        std::uint16_t road, entry;
        std::array<int, 2> to, from;
        bool right;
    };
    static constexpr std::array<End, 6> kEnds{{{4, 3, {0, 5}, {0, 4}, false},
                                               {5, 4, {0, 6}, {0, 5}, false},
                                               {47, 46, {0, 5}, {0, 4}, false},
                                               {48, 47, {0, 6}, {0, 5}, false},
                                               {36, 30, {6, 0}, {5, 0}, true},
                                               {77, 70, {6, 0}, {5, 0}, true}}};
    std::vector<EdgeRoad> out;
    for (const std::uint16_t road : layout.roads) {
        for (const End& e : kEnds) {
            if (e.road == road) {
                out.push_back(
                    {.entry = e.entry,
                     .x = static_cast<std::int16_t>(corner(e.to[0], e.to[1], 0) - corner(e.from[0], e.from[1], 0)),
                     .y = static_cast<std::int16_t>(corner(e.to[0], e.to[1], 1) - corner(e.from[0], e.from[1], 1)),
                     .right = e.right});
            }
        }
    }
    return out;
}

// The two cells beyond the 640 columns.
std::array<EdgeCell, 2> colony_edge_cells() noexcept {
    const auto centre = [](int a, int b, int axis) { return (corner(a, b, axis) + corner(a + 1, b + 1, axis)) / 2; };
    const auto move = [&](int a, int b, int from_a, int from_b, int axis) {
        return static_cast<std::int16_t>(centre(a, b, axis) - centre(from_a, from_b, axis));
    };
    return {{{.a = 0, .b = 5, .from_a = 0, .from_b = 4, .x = move(0, 5, 0, 4, 0), .y = move(0, 5, 0, 4, 1)},
             {.a = 5, .b = 0, .from_a = 4, .from_b = 0, .x = move(5, 0, 4, 0, 0), .y = move(5, 0, 4, 0, 1)}}};
}

}  // namespace openmoo2::ui
