#include "openmoo2/sim/galaxy_rules.hpp"

#include <functional>

namespace openmoo2::sim {
namespace {

using Check = std::function<bool(std::int32_t)>;

std::string at(const RuleTable& t, std::string_view name) {
    return t.source + ":" + std::to_string(t.line) + ": '" + std::string(name) + "'";
}

// Copies table `name` (rows x cols) into `out` row-major through `set`, every value checked.
template <class Set>
Expected<bool, std::string> read_table(const RuleFile& f, std::string_view name, std::uint32_t rows, std::uint32_t cols,
                                       std::int32_t lo, std::int32_t hi, Set set) {
    const RuleTable* t = f.find(name);
    if (t == nullptr) {
        return Unexpected{"rule table '" + std::string(name) + "' is missing (rule set '" + f.ruleset + "')"};
    }
    if (t->rows != rows || t->cols != cols) {
        return Unexpected{at(*t, name) + " must be " + std::to_string(rows) + " x " + std::to_string(cols) + ", is " +
                          std::to_string(t->rows) + " x " + std::to_string(t->cols)};
    }
    for (std::uint32_t r = 0; r < rows; ++r) {
        for (std::uint32_t c = 0; c < cols; ++c) {
            const std::int32_t v = t->at(r, c);
            if (v < lo || v > hi) {
                return Unexpected{at(*t, name) + " row " + std::to_string(r + 1) + " column " + std::to_string(c + 1) +
                                  ": " + std::to_string(v) + " is outside " + std::to_string(lo) + ".." +
                                  std::to_string(hi)};
            }
            set(r, c, v);
        }
    }
    return true;
}

template <std::size_t R, std::size_t C>
Expected<bool, std::string> matrix(const RuleFile& f, std::string_view name, RuleMatrix<R, C>& out, std::int32_t lo,
                                   std::int32_t hi) {
    return read_table(f, name, R, C, lo, hi,
                      [&out](std::uint32_t r, std::uint32_t c, std::int32_t v) { out[r][c] = v; });
}

template <std::size_t N>
Expected<bool, std::string> row(const RuleFile& f, std::string_view name, std::array<std::int32_t, N>& out,
                                std::int32_t lo, std::int32_t hi) {
    return read_table(f, name, 1, N, lo, hi, [&out](std::uint32_t, std::uint32_t c, std::int32_t v) { out[c] = v; });
}

Expected<bool, std::string> scalar(const RuleFile& f, std::string_view name, std::int32_t& out, std::int32_t lo,
                                   std::int32_t hi) {
    return read_table(f, name, 1, 1, lo, hi, [&out](std::uint32_t, std::uint32_t, std::int32_t v) { out = v; });
}

// A weighted pick needs a positive total in every column of `m`.
template <std::size_t R, std::size_t C>
Expected<bool, std::string> column_sums(const RuleFile& f, std::string_view name, const RuleMatrix<R, C>& m) {
    for (std::size_t c = 0; c < C; ++c) {
        std::int64_t sum = 0;
        for (std::size_t r = 0; r < R; ++r) {
            sum += m[r][c];
        }
        if (sum <= 0) {
            return Unexpected{at(*f.find(name), name) + ": column " + std::to_string(c + 1) +
                              " has total weight 0 (a weighted pick would find nothing)"};
        }
    }
    return true;
}

}  // namespace

#define OPENMOO2_TRY(expr)                          \
    do {                                            \
        auto try_result_ = (expr);                  \
        if (!try_result_) {                         \
            return Unexpected{try_result_.error()}; \
        }                                           \
    } while (false)

Expected<GalaxyRules, std::string> GalaxyRules::from_rule_file(const RuleFile& f) {
    GalaxyRules r;
    constexpr std::int32_t kMax = 100000;
    OPENMOO2_TRY(matrix(f, "galaxy.size", r.size, 1, kMax));
    for (const auto& s : r.size) {
        const std::string name = "galaxy.size";
        if (s[0] > 72 || s[1] < 1 || s[2] < 1 || s[3] / s[1] < 1 || s[4] / s[2] < 1 || s[5] > 1000) {
            return Unexpected{at(*f.find(name), name) +
                              ": star count must be 1..72, the grid must fit the extent and "
                              "the scale must be 1..1000"};
        }
    }
    OPENMOO2_TRY(matrix(f, "galaxy.nebula_count", r.nebula_count, -4, 4));
    for (const auto& n : r.nebula_count) {
        if (n[0] < 1 || n[0] + n[1] < 0 || n[0] + n[1] > 4) {
            return Unexpected{at(*f.find("galaxy.nebula_count"), "galaxy.nebula_count") +
                              ": the nebula count must stay within 0..4 (the original has 4 nebula slots)"};
        }
    }
    OPENMOO2_TRY(matrix(f, "galaxy.placement", r.placement, 0, 1000));
    for (const auto& p : r.placement) {
        if (p[2] > 5) {
            return Unexpected{at(*f.find("galaxy.placement"), "galaxy.placement") + ": label font must be 0..5"};
        }
    }
    OPENMOO2_TRY(matrix(f, "galaxy.star_class_weights", r.star_class_weights, 0, kMax));
    OPENMOO2_TRY(column_sums(f, "galaxy.star_class_weights", r.star_class_weights));
    OPENMOO2_TRY(matrix(f, "galaxy.orbit_weights", r.orbit_weights, 0, kMax));
    OPENMOO2_TRY(column_sums(f, "galaxy.orbit_weights", r.orbit_weights));
    OPENMOO2_TRY(matrix(f, "galaxy.body_count", r.body_count, 0, 5));
    OPENMOO2_TRY(matrix(f, "galaxy.body_kind", r.body_kind, 1, 4));
    OPENMOO2_TRY(matrix(f, "galaxy.minerals", r.minerals, 0, 4));
    OPENMOO2_TRY(matrix(f, "galaxy.gravity", r.gravity, 0, 2));
    OPENMOO2_TRY(matrix(f, "galaxy.zone", r.zone, 0, 3));
    OPENMOO2_TRY(row(f, "galaxy.size_limits", r.size_limits, 1, 10));
    for (std::size_t k = 1; k < r.size_limits.size(); ++k) {
        if (r.size_limits[k] < r.size_limits[k - 1]) {
            return Unexpected{at(*f.find("galaxy.size_limits"), "galaxy.size_limits") + ": limits must not decrease"};
        }
    }
    if (r.size_limits.back() != 10) {
        return Unexpected{at(*f.find("galaxy.size_limits"), "galaxy.size_limits") +
                          ": the last limit must be 10 so every roll gets a size"};
    }
    OPENMOO2_TRY(row(f, "galaxy.farms", r.farms, 0, 255));
    OPENMOO2_TRY(row(f, "galaxy.food", r.food, 0, 255));
    OPENMOO2_TRY(matrix(f, "galaxy.climate_weights", r.climate_weights, 0, kMax));
    OPENMOO2_TRY(column_sums(f, "galaxy.climate_weights", r.climate_weights));
    OPENMOO2_TRY(matrix(f, "galaxy.climate_weights_organic", r.climate_weights_organic, 0, kMax));
    OPENMOO2_TRY(column_sums(f, "galaxy.climate_weights_organic", r.climate_weights_organic));
    OPENMOO2_TRY(matrix(f, "galaxy.climate_weights_home", r.climate_weights_home, 0, kMax));
    OPENMOO2_TRY(scalar(f, "galaxy.special_none_limit", r.special_none_limit, 0, 99));
    OPENMOO2_TRY(row(f, "galaxy.special_weights", r.special_weights, 0, kMax));
    OPENMOO2_TRY(row(f, "galaxy.monster_chance", r.monster_chance, 0, 100));
    OPENMOO2_TRY(scalar(f, "galaxy.monster_max", r.monster_max, 0, 250));
    OPENMOO2_TRY(scalar(f, "galaxy.black_hole_square", r.black_hole_square, 1, 200));
    OPENMOO2_TRY(scalar(f, "galaxy.star_box", r.star_box, 1, 200));
    OPENMOO2_TRY(scalar(f, "galaxy.lane_block_radius", r.lane_block_radius, 1, 400));
    OPENMOO2_TRY(scalar(f, "galaxy.lane_join_parsecs", r.lane_join_parsecs, 1, 100));
    OPENMOO2_TRY(scalar(f, "galaxy.home_min_distance_sq", r.home_min_distance_sq, 0, 2'000'000'000));
    OPENMOO2_TRY(scalar(f, "galaxy.home_near_planet_parsecs", r.home_near_planet_parsecs, 1, 100));
    OPENMOO2_TRY(scalar(f, "galaxy.home_food_parsecs", r.home_food_parsecs, 1, 100));
    OPENMOO2_TRY(scalar(f, "galaxy.planet_limit", r.planet_limit, 1, 360));
    return r;
}

#undef OPENMOO2_TRY

}  // namespace openmoo2::sim
