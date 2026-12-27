// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Shared helpers of the typed rule structs (galaxy_rules.cpp, economy_rules.cpp): read a named table with a shape and
// a value range into typed storage. Errors name the table, file, line and value.
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"
#include "openmoo2/sim/galaxy_rules.hpp"

namespace openmoo2::sim::rule_read {

// Helpers that read one rule table with range checks and clear error messages.
using Check = std::function<bool(std::int32_t)>;

inline std::string at(const RuleTable& t, std::string_view name) {
    return t.source + ":" + std::to_string(t.line) + ": '" + std::string(name) + "'";
}

// One number of a table that is there, by the name a mod gives it: "'combat.weapons.2.3'". The tool for mods finds the
// line of the author by these names, so a message names every number that can be at fault, and no other.
inline std::string rule_number(const RuleFile& f, std::string_view name, std::size_t row, std::size_t col) {
    const RuleTable& t = *f.find(name);
    return "'" + rule_place(name, t.rows, t.cols, static_cast<std::uint32_t>(row), static_cast<std::uint32_t>(col)) +
           "'";
}
// The same as the beginning of a message: "combat.rules:29: 'combat.weapons.2.3'".
inline std::string rule_at(const RuleFile& f, std::string_view name, std::size_t row, std::size_t col) {
    const RuleTable& t = *f.find(name);
    return t.source + ":" + std::to_string(t.line) + ": " + rule_number(f, name, row, col);
}
inline Unexpected<std::string> rule_outside(const RuleFile& f, std::string_view name, std::size_t row, std::size_t col,
                                            std::int32_t value, std::int32_t lo, std::int32_t hi) {
    return Unexpected{rule_at(f, name, row, col) + ": " + std::to_string(value) + " is outside " + std::to_string(lo) +
                      ".." + std::to_string(hi)};
}

// Tells rule_limits.hpp what a table may hold, when somebody asks.
void note_limit(std::string_view name, std::uint32_t rows, std::uint32_t cols, std::int32_t lo, std::int32_t hi);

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
    note_limit(name, rows, cols, lo, hi);
    for (std::uint32_t r = 0; r < rows; ++r) {
        for (std::uint32_t c = 0; c < cols; ++c) {
            const std::int32_t v = t->at(r, c);
            if (v < lo || v > hi) {
                return rule_outside(f, name, r, c, v, lo, hi);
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

inline Expected<bool, std::string> scalar(const RuleFile& f, std::string_view name, std::int32_t& out, std::int32_t lo,
                                          std::int32_t hi) {
    return read_table(f, name, 1, 1, lo, hi, [&out](std::uint32_t, std::uint32_t, std::int32_t v) { out = v; });
}

// The date every game begins at. The program counts the turns from it in many places, so no table can move it.
inline constexpr std::int32_t kFirstStardate = 35000;

// A weighted pick needs a positive total in every column of `m`.
template <std::size_t R, std::size_t C>
Expected<bool, std::string> column_sums(const RuleFile& f, std::string_view name, const RuleMatrix<R, C>& m) {
    for (std::size_t c = 0; c < C; ++c) {
        std::int64_t sum = 0;
        for (std::size_t r = 0; r < R; ++r) {
            sum += m[r][c];
        }
        if (sum <= 0) {
            return Unexpected{rule_at(f, name, kAnyPlace, c) +
                              ": all these weights together are 0, so nothing could ever be drawn"};
        }
    }
    return true;
}

}  // namespace openmoo2::sim::rule_read

#define OPENMOO2_TRY(expr)                          \
    do {                                            \
        auto try_result_ = (expr);                  \
        if (!try_result_) {                         \
            return Unexpected{try_result_.error()}; \
        }                                           \
    } while (false)
