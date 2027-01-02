// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Rule table files (docs/design/rule-tables.md, docs/tools/rule-tables.md): our own text format for the numeric rule
// values of the game. Pure parsing and merging of text; reading files is the job of the content layer.
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"

namespace openmoo2 {

// One named table of 32-bit signed integers; a single value is a 1 x 1 table.
struct RuleTable {
    std::uint32_t rows = 0;
    std::uint32_t cols = 0;
    std::vector<std::int32_t> values{};  // row-major, rows * cols entries
    std::uint32_t line = 0;              // line of the definition (for error messages)
    std::string source{};                // file name given to the parser (for error messages)

    [[nodiscard]] std::int32_t at(std::uint32_t row, std::uint32_t col) const { return values[row * cols + col]; }
};

struct RuleFile {
    std::uint32_t format_version = 0;
    std::string ruleset{};  // id from the "ruleset" line, e.g. "classic-1.31"
    std::string extends{};  // overlay files: id of the set they change, empty for a base file
    std::map<std::string, RuleTable, std::less<>> tables{};

    // Parses `text`; `source` names the file in error messages. Errors name source, line and value.
    [[nodiscard]] static Expected<RuleFile, std::string> parse(std::string_view text, std::string_view source);

    // Adds the tables of a base file (a name defined twice is an error).
    [[nodiscard]] Expected<bool, std::string> add_base(const RuleFile& other);
    // Replaces tables by those of an overlay: every name must exist here with the same shape.
    [[nodiscard]] Expected<bool, std::string> apply_overlay(const RuleFile& overlay);

    [[nodiscard]] const RuleTable* find(std::string_view name) const;
};

// The name of one number, as a mod writes it (docs/modding/rules.md): "council.interval", "economy.building_cost.7",
// "design.hull.2.0", counted from 0 like the comments above the tables. kAnyPlace is written as N.
inline constexpr std::uint32_t kAnyPlace = 0xFFFF'FFFF;
[[nodiscard]] std::string rule_place(std::string_view table, std::uint32_t rows, std::uint32_t cols, std::uint32_t row,
                                     std::uint32_t col);

// SHA-256 (hex) of the resolved values of a rule set: for every table in name order the text
// "name rows cols v0 v1 ...\n". A table whose values the program held itself until now is left out while it still has
// them (colony_rule_defaults.hpp, battle_rule_defaults.hpp). Independent of file order, comments and spacing
// (docs/design/save-sidecar.md).
[[nodiscard]] std::string rule_set_hash(const RuleFile& rules);

}  // namespace openmoo2
