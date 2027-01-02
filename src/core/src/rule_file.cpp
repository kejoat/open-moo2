// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Our rule table files: parsing, merging a base set, applying overlays and the hash of a set.
#include "openmoo2/core/rule_file.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>

#include "openmoo2/core/battle_rule_defaults.hpp"
#include "openmoo2/core/colony_rule_defaults.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/sha256.hpp"

namespace openmoo2 {
namespace {

// Largest number of rows or columns a table may declare.
constexpr std::uint32_t kMaxDimension = 4096;

std::string where(std::string_view source, std::uint32_t line) {
    return std::string(source) + ":" + std::to_string(line) + ": ";
}

// The words of a line without its comment; a whole-word number; a table or set name.
std::vector<std::string_view> split_words(std::string_view line) {
    const std::size_t hash = line.find('#');
    if (hash != std::string_view::npos) {
        line = line.substr(0, hash);
    }
    std::vector<std::string_view> words;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t' || line[i] == '\r')) {
            ++i;
        }
        const std::size_t start = i;
        while (i < line.size() && line[i] != ' ' && line[i] != '\t' && line[i] != '\r') {
            ++i;
        }
        if (i > start) {
            words.push_back(line.substr(start, i - start));
        }
    }
    return words;
}

bool parse_int(std::string_view word, std::int64_t& out) {
    if (word.empty()) {
        return false;
    }
    const char* first = word.data();
    const char* last = word.data() + word.size();
    const auto [ptr, ec] = std::from_chars(first, last, out, 10);
    return ec == std::errc{} && ptr == last;
}

bool valid_name(std::string_view name) {
    if (name.empty()) {
        return false;
    }
    for (const char c : name) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

}  // namespace

Expected<RuleFile, std::string> RuleFile::parse(std::string_view text, std::string_view source) {
    RuleFile file;
    std::uint32_t line_no = 0;
    std::size_t pos = 0;
    bool header_seen = false;
    RuleTable* open = nullptr;  // table whose rows are still being read
    std::string open_name;
    std::uint32_t rows_read = 0;

    // Line by line: header, then `ruleset`, `extends`, `value`, or `table` followed by its rows.
    while (pos <= text.size()) {
        std::size_t end = text.find('\n', pos);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        const std::string_view line = text.substr(pos, end - pos);
        pos = end + 1;
        ++line_no;
        const auto words = split_words(line);
        if (words.empty()) {
            continue;
        }
        if (open != nullptr) {
            if (words.size() != open->cols) {
                return Unexpected{where(source, line_no) + "table '" + open_name + "' row " +
                                  std::to_string(rows_read + 1) + " has " + std::to_string(words.size()) +
                                  " values, expected " + std::to_string(open->cols)};
            }
            for (const auto w : words) {
                std::int64_t v = 0;
                if (!parse_int(w, v) || v < INT32_MIN || v > INT32_MAX) {
                    return Unexpected{where(source, line_no) + "table '" + open_name + "': '" + std::string(w) +
                                      "' is not a 32-bit integer"};
                }
                open->values.push_back(static_cast<std::int32_t>(v));
            }
            if (++rows_read == open->rows) {
                open = nullptr;
            }
            continue;
        }
        const std::string_view key = words[0];
        if (!header_seen) {
            if (key != "openmoo2-rules" || words.size() != 2) {
                return Unexpected{where(source, line_no) + "the first line must be 'openmoo2-rules <version>'"};
            }
            std::int64_t v = 0;
            if (!parse_int(words[1], v) || v < 1) {
                return Unexpected{where(source, line_no) + "bad format version '" + std::string(words[1]) + "'"};
            }
            if (v != 1) {
                return Unexpected{where(source, line_no) + "format version " + std::to_string(v) +
                                  " is newer than this program understands (1)"};
            }
            file.format_version = 1;
            header_seen = true;
            continue;
        }
        if (key == "ruleset" || key == "extends") {
            if (words.size() != 2 || !valid_name(words[1])) {
                return Unexpected{where(source, line_no) + "'" + std::string(key) + "' needs one id of a-z 0-9 _ . -"};
            }
            (key == "ruleset" ? file.ruleset : file.extends) = std::string(words[1]);
        } else if (key == "value" || key == "table") {
            const bool scalar = key == "value";
            if (words.size() != (scalar ? 3U : 4U) || !valid_name(words[1])) {
                return Unexpected{where(source, line_no) + "expected '" +
                                  (scalar ? "value <name> <number>" : "table <name> <rows> <cols>") + "'"};
            }
            const std::string name(words[1]);
            if (file.tables.contains(name)) {
                return Unexpected{where(source, line_no) + "'" + name + "' is defined twice (first at line " +
                                  std::to_string(file.tables.at(name).line) + ")"};
            }
            RuleTable t;
            t.line = line_no;
            t.source = std::string(source);
            if (scalar) {
                std::int64_t v = 0;
                if (!parse_int(words[2], v) || v < INT32_MIN || v > INT32_MAX) {
                    return Unexpected{where(source, line_no) + "value '" + name + "': '" + std::string(words[2]) +
                                      "' is not a 32-bit integer"};
                }
                t.rows = t.cols = 1;
                t.values.push_back(static_cast<std::int32_t>(v));
                file.tables.emplace(name, std::move(t));
            } else {
                std::int64_t r = 0;
                std::int64_t c = 0;
                if (!parse_int(words[2], r) || !parse_int(words[3], c) || r < 1 || c < 1 || r > kMaxDimension ||
                    c > kMaxDimension) {
                    return Unexpected{where(source, line_no) + "table '" + name + "': rows and columns must be 1.." +
                                      std::to_string(kMaxDimension)};
                }
                t.rows = static_cast<std::uint32_t>(r);
                t.cols = static_cast<std::uint32_t>(c);
                t.values.reserve(static_cast<std::size_t>(r) * static_cast<std::size_t>(c));
                const auto it = file.tables.emplace(name, std::move(t)).first;
                open = &it->second;
                open_name = name;
                rows_read = 0;
            }
        } else {
            return Unexpected{where(source, line_no) + "unknown keyword '" + std::string(key) + "'"};
        }
    }
    if (!header_seen) {
        return Unexpected{std::string(source) + ": empty file, expected 'openmoo2-rules 1'"};
    }
    if (open != nullptr) {
        return Unexpected{where(source, line_no) + "table '" + open_name + "' ends after " + std::to_string(rows_read) +
                          " of " + std::to_string(open->rows) + " rows"};
    }
    OPENMOO2_LOG_TRACE("core", "rule file {}: {} tables and values, {} lines", log::untrusted(source),
                       file.tables.size(), line_no);
    return file;
}

Expected<bool, std::string> RuleFile::add_base(const RuleFile& other) {
    for (const auto& [name, table] : other.tables) {
        const auto it = tables.find(name);
        if (it != tables.end()) {
            return Unexpected{table.source + ":" + std::to_string(table.line) + ": '" + name +
                              "' is already defined in " + it->second.source + ":" + std::to_string(it->second.line)};
        }
        tables.emplace(name, table);
    }
    if (ruleset.empty()) {
        ruleset = other.ruleset;
    }
    format_version = other.format_version;
    return true;
}

Expected<bool, std::string> RuleFile::apply_overlay(const RuleFile& overlay) {
    if (!overlay.extends.empty() && !ruleset.empty() && overlay.extends != ruleset) {
        return Unexpected{"overlay '" + overlay.ruleset + "' extends '" + overlay.extends + "', not '" + ruleset + "'"};
    }
    for (const auto& [name, table] : overlay.tables) {
        const auto it = tables.find(name);
        if (it == tables.end()) {
            return Unexpected{table.source + ":" + std::to_string(table.line) + ": overlay changes '" + name +
                              "' which the base set does not define"};
        }
        if (it->second.rows != table.rows || it->second.cols != table.cols) {
            return Unexpected{table.source + ":" + std::to_string(table.line) + ": overlay table '" + name + "' is " +
                              std::to_string(table.rows) + " x " + std::to_string(table.cols) + ", the base has " +
                              std::to_string(it->second.rows) + " x " + std::to_string(it->second.cols)};
        }
        it->second = table;
    }
    OPENMOO2_LOG_DEBUG("core", "rule overlay '{}': {} tables changed", log::untrusted(overlay.ruleset),
                       overlay.tables.size());
    return true;
}

const RuleTable* RuleFile::find(std::string_view name) const {
    const auto it = tables.find(name);
    return it == tables.end() ? nullptr : &it->second;
}

std::string rule_place(std::string_view table, std::uint32_t rows, std::uint32_t cols, std::uint32_t row,
                       std::uint32_t col) {
    const auto word = [](std::uint32_t n) { return n == kAnyPlace ? std::string{"N"} : std::to_string(n); };
    std::string out{table};
    if (rows > 1) {
        out += "." + word(row);
    }
    if (rows > 1 || cols > 1) {
        out += "." + word(col);
    }
    return out;
}

std::string rule_set_hash(const RuleFile& rules) {
    Sha256 h;
    for (const auto& [name, table] : rules.tables) {
        // What a colony gets (#2943) and how battles go (#2948) stood in the program before: a table with the values of
        // then says nothing new.
        const bool battles_as_before =
            table.rows == 1 && std::ranges::any_of(battle_rule_defaults::rows, [&](const auto& row) {
                return name == row.name && table.cols == row.values.size() &&
                       std::ranges::equal(table.values, row.values);
            });
        if (battles_as_before || colony_rule_defaults::same_as_before(name, table)) {
            continue;
        }
        std::string line = name + " " + std::to_string(table.rows) + " " + std::to_string(table.cols);
        for (const std::int32_t v : table.values) {
            line += ' ';
            line += std::to_string(v);
        }
        line += '\n';
        h.update(line);
    }
    return to_hex(h.finish());
}

}  // namespace openmoo2
