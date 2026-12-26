// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Changed numbers of the rule tables as lines (rule_changes.hpp).
#include "openmoo2/core/rule_changes.hpp"

#include <array>
#include <charconv>
#include <format>
#include <string_view>
#include <tuple>

#include "openmoo2/core/log.hpp"

namespace openmoo2 {
namespace {

constexpr std::size_t kLongestLine = 160;

std::string line_of(std::string_view table, std::uint32_t row, std::uint32_t col, std::int32_t value) {
    return std::format("{} {} {} {}", table, row, col, value);
}

template <class T>
bool number(std::string_view word, T& out) {
    const auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), out);
    return error == std::errc{} && end == word.data() + word.size() && !word.empty();
}

}  // namespace

std::vector<std::string> rule_change_lines(const RuleFile& base, const RuleFile& changed) {
    std::vector<std::string> out;
    for (const auto& [name, table] : base.tables) {
        const RuleTable* other = changed.find(name);
        if (other == nullptr || other->values.size() != table.values.size()) {
            continue;
        }
        for (std::uint32_t r = 0; r < table.rows; ++r) {
            for (std::uint32_t c = 0; c < table.cols; ++c) {
                if (other->at(r, c) != table.at(r, c)) {
                    out.push_back(line_of(name, r, c, other->at(r, c)));
                }
            }
        }
    }
    return out;
}

Expected<RuleChange, std::string> parse_rule_change(std::string_view line) {
    const auto bad = [line] {
        constexpr std::size_t kShown = 80;
        return Unexpected{
            std::format("\"{}\" is not a changed number (table row column value)", log::untrusted(line, kShown))};
    };
    if (line.size() > kLongestLine) {
        return bad();
    }
    std::array<std::string_view, 4> words{};
    std::string_view rest = line;
    for (std::size_t i = 0; i < words.size(); ++i) {
        const std::size_t end = i + 1 < words.size() ? rest.find(' ') : rest.size();
        if (end == std::string_view::npos) {
            return bad();
        }
        words[i] = rest.substr(0, end);
        rest.remove_prefix(end + (i + 1 < words.size() ? 1 : 0));
    }
    RuleChange out{.table = std::string{words[0]}};
    // Written back it must be the same line: no other name, no zeros in front, no plus.
    if (out.table.empty() || !number(words[1], out.row) || !number(words[2], out.col) || !number(words[3], out.value) ||
        out.table.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_.-") != std::string::npos ||
        line_of(out.table, out.row, out.col, out.value) != line) {
        return bad();
    }
    return out;
}

std::string rule_changes_fault(std::span<const std::string> lines) {
    if (lines.size() > kMostRuleChanges) {
        return std::format("{} changed numbers, at most {} are allowed", lines.size(), kMostRuleChanges);
    }
    RuleChange before;
    for (const std::string& line : lines) {
        auto now = parse_rule_change(line);
        if (!now) {
            return now.error();
        }
        if (!before.table.empty() &&
            std::tie(before.table, before.row, before.col) >= std::tie(now->table, now->row, now->col)) {
            return std::format("the changed number \"{}\" is not behind the one before it", line);
        }
        before = std::move(*now);
    }
    return {};
}

Expected<RuleFile, std::string> with_rule_changes(const RuleFile& base, std::span<const std::string> lines) {
    RuleFile out = base;
    for (const std::string& line : lines) {
        const auto change = parse_rule_change(line);
        if (!change) {
            return Unexpected{change.error()};
        }
        const auto table = out.tables.find(change->table);
        if (table == out.tables.end() || change->row >= table->second.rows || change->col >= table->second.cols) {
            return Unexpected{std::format("the rule tables have no number \"{}\"", line)};
        }
        table->second.values[(std::size_t{change->row} * table->second.cols) + change->col] = change->value;
    }
    return out;
}

}  // namespace openmoo2
