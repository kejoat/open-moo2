// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The numbers of the rule tables a game has changed (docs/design/mods.md sections 5 and 7): what mods make of the base
// set, and what the save of such a game holds itself, so that it needs none of its mods. One line for each number that
// differs, in a fixed order: "economy.building_cost 0 7 45" = name of the table, row, column (from 0), value.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"

namespace openmoo2 {

// More than all numbers of the base set: a file cannot make the reader take memory without end.
inline constexpr std::size_t kMostRuleChanges = 20'000;

struct RuleChange {
    std::string table{};
    std::uint32_t row = 0, col = 0;
    std::int32_t value = 0;
    friend bool operator==(const RuleChange&, const RuleChange&) = default;
};

// The lines of the numbers in which `changed` differs from `base`, by name, row and column. Both have the same tables.
[[nodiscard]] std::vector<std::string> rule_change_lines(const RuleFile& base, const RuleFile& changed);
// One line; nothing but its one written form is taken.
[[nodiscard]] Expected<RuleChange, std::string> parse_rule_change(std::string_view line);
// What is wrong with the lines of a save, "" = nothing: each must be readable and stand behind the one before it, so a
// number has one line and the same rules have one text.
[[nodiscard]] std::string rule_changes_fault(std::span<const std::string> lines);
// The base set with these numbers. The error names the line whose place the base set does not have.
[[nodiscard]] Expected<RuleFile, std::string> with_rule_changes(const RuleFile& base,
                                                                std::span<const std::string> lines);

// The lines as a game keeps them: copies share them, and most comparisons are one of two pointers. Never changed.
class RuleChangeLines {
public:
    RuleChangeLines() = default;
    explicit RuleChangeLines(std::vector<std::string> lines)
        : lines_(lines.empty() ? nullptr : std::make_shared<const std::vector<std::string>>(std::move(lines))) {}
    [[nodiscard]] bool empty() const noexcept { return lines_ == nullptr; }
    [[nodiscard]] std::span<const std::string> lines() const noexcept {
        return lines_ ? std::span<const std::string>{*lines_} : std::span<const std::string>{};
    }
    [[nodiscard]] bool same_object(const RuleChangeLines& other) const noexcept { return lines_ == other.lines_; }
    friend bool operator==(const RuleChangeLines& a, const RuleChangeLines& b) {
        return a.lines_ == b.lines_ || (a.lines_ && b.lines_ && *a.lines_ == *b.lines_);
    }

private:
    std::shared_ptr<const std::vector<std::string>> lines_{};
};

}  // namespace openmoo2
