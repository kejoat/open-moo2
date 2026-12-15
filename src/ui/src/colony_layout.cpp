// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/colony_layout.hpp"

#include <algorithm>

#include "openmoo2/sim/building_rules.hpp"
#include "openmoo2/sim/rng.hpp"

namespace openmoo2::ui {
namespace {

constexpr int kMaxBuildings = kGridSide * kGridSide;

struct Pos {
    int a = -1;
    int b = -1;
};

class Builder {
public:
    explicit Builder(const sim::ColonyView& view) : view_(view), rng_(view.colony) {}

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
        return out;
    }

private:
    static constexpr int kHouse = -3;

    [[nodiscard]] static int kind_of(int id) { return sim::kBuildingRules[static_cast<std::size_t>(id)].kind; }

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

    void insert(int id, int placed) {
        int idx = (house_count() + view_.colony) % 4;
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
            at(pos.a, pos.b) = kHouseIds[static_cast<std::size_t>(++idx) % 4];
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

    [[nodiscard]] std::uint8_t& at(int a, int b) {
        return cell_[static_cast<std::size_t>(a)][static_cast<std::size_t>(b)];
    }
    [[nodiscard]] std::uint8_t at(int a, int b) const {
        return cell_[static_cast<std::size_t>(a)][static_cast<std::size_t>(b)];
    }

    const sim::ColonyView& view_;
    sim::Rng rng_;
    std::array<std::array<std::uint8_t, kGridSide>, kGridSide> cell_{};
};

}  // namespace

ColonyLayout build_colony_layout(const sim::ColonyView& view) {
    return Builder(view).run();
}

const std::array<std::array<std::uint8_t, 2>, 36>& cell_draw_order() noexcept {
    static constexpr std::array<std::array<std::uint8_t, 2>, 36> order{{
        {5, 5}, {5, 4}, {4, 5}, {5, 3}, {3, 5}, {4, 4}, {5, 2}, {2, 5}, {4, 3}, {3, 4}, {5, 1}, {1, 5},
        {4, 2}, {2, 4}, {3, 3}, {5, 0}, {0, 5}, {4, 1}, {1, 4}, {2, 3}, {3, 2}, {4, 0}, {0, 4}, {3, 1},
        {1, 3}, {2, 2}, {3, 0}, {0, 3}, {2, 1}, {1, 2}, {2, 0}, {0, 2}, {1, 1}, {1, 0}, {0, 1}, {0, 0},
    }};
    return order;
}

}  // namespace openmoo2::ui
