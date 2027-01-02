// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Shared helpers of the typed rule structs (galaxy_rules.cpp, economy_rules.cpp): read a named table with a shape and
// a value range into typed storage. Errors name the table, file, line and value.
#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

#include "openmoo2/core/battle_rule_defaults.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/rule_file.hpp"
#include "openmoo2/sim/galaxy_rules.hpp"
#include "openmoo2/sim/research_rules.hpp"
#include "openmoo2/sim/rule_limits.hpp"

// Passes a failed step on to the caller.
#define OPENMOO2_TRY(expr)                          \
    do {                                            \
        auto try_result_ = (expr);                  \
        if (!try_result_) {                         \
            return Unexpected{try_result_.error()}; \
        }                                           \
    } while (false)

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

// Without the row its values are those the program held before; with it, each has the same checks as in any other
// table. A whole rule folder of 0.173.0 or before does not load all the same: the tables of the colonies (#2943) are
// required.
template <std::size_t N>
Expected<bool, std::string> battle_row(const RuleFile& f, const battle_rule_defaults::Row<N>& defaults,
                                       std::array<std::int32_t, N>& out) {
    if (f.find(defaults.name) == nullptr) {
        out = defaults.values;
        return true;
    }
    return row(f, defaults.name, out, defaults.minimum, defaults.maximum);
}

// A limit that is narrower than the one the table was read with (#1983): a number outside it is refused, but a game
// that has it already goes on with `instead`.
inline Expected<bool, std::string> narrowed(const RuleFile& f, std::string_view name, std::size_t row, std::size_t col,
                                            std::int32_t& value, std::int32_t lo, std::int32_t hi,
                                            std::int32_t instead) {
    if (value >= lo && value <= hi) {
        return true;
    }
    if (!reading_kept_numbers()) {
        return rule_outside(f, name, row, col, value, lo, hi);
    }
    if (tell_kept(
            {.where = rule_at(f, name, row, col), .value = value, .lowest = lo, .highest = hi, .used = instead})) {
        OPENMOO2_LOG_WARN("sim", "{}: {} is outside {}..{}; this game goes on with {}", rule_at(f, name, row, col),
                          value, lo, hi, instead);
    }
    value = instead;
    return true;
}

// The same for every number of a whole table, limited to the nearest one allowed; a mod's check names these limits.
template <std::size_t R, std::size_t C>
Expected<bool, std::string> narrowed_table(const RuleFile& f, std::string_view name, RuleMatrix<R, C>& m,
                                           std::int32_t lo, std::int32_t hi) {
    note_limit(name, R, C, lo, hi);
    for (std::size_t r = 0; r < R; ++r) {
        for (std::size_t c = 0; c < C; ++c) {
            OPENMOO2_TRY(narrowed(f, name, r, c, m[r][c], lo, hi, std::clamp(m[r][c], lo, hi)));
        }
    }
    return true;
}

// The technology no research gives: a game that names one that does not exist goes on as if nobody had it.
inline constexpr std::int32_t kNoTechnology = 125;

// A number that names a technology (research.app): 0..211, or the program would read outside its tables.
inline Expected<bool, std::string> technology(const RuleFile& f, std::string_view name, std::size_t row,
                                              std::size_t col, std::int32_t& value) {
    return narrowed(f, name, row, col, value, 0, kResearchApps - 1, kNoTechnology);
}
// The same for one column of a table, and for a table of one row.
template <std::size_t R, std::size_t C>
Expected<bool, std::string> technologies(const RuleFile& f, std::string_view name, RuleMatrix<R, C>& m,
                                         std::size_t col = 0) {
    for (std::size_t r = 0; r < R; ++r) {
        OPENMOO2_TRY(technology(f, name, r, col, m[r][col]));
    }
    return true;
}
template <std::size_t N>
Expected<bool, std::string> technologies(const RuleFile& f, std::string_view name, std::array<std::int32_t, N>& row) {
    note_limit(name, 1, N, 0, kResearchApps - 1);  // the whole table: a mod's check names it
    for (std::size_t c = 0; c < N; ++c) {
        OPENMOO2_TRY(technology(f, name, 0, c, row[c]));
    }
    return true;
}

// For an array that holds the technology column (the first) of a table with more columns.
template <std::size_t N>
Expected<bool, std::string> technology_column(const RuleFile& f, std::string_view name,
                                              std::array<std::int32_t, N>& column) {
    for (std::size_t r = 0; r < N; ++r) {
        OPENMOO2_TRY(technology(f, name, r, 0, column[r]));
    }
    return true;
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
