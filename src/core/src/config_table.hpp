// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Inside of the configuration file, shared by config_file.cpp (the table of keys, reading, writing, changing) and
// config_rearrange.cpp (files of older versions): one key, one line, and the building blocks of the text.
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/config_file.hpp"

namespace openmoo2::config_detail {

using Lines = std::vector<std::string>;  // the values a key has in the file: none, one, or several (build_list)

// One key of the file.
struct Key {
    std::string name{};
    std::string meaning{};
    std::string values{};   // allowed values, as in the comment and in warnings
    std::string example{};  // a valid value other than the default
    // Takes a value into the configuration; false = not allowed (nothing changed).
    std::function<bool(PlayerConfig&, std::string_view)> read{};
    std::function<Lines(const PlayerConfig&)> write{};
    bool optional = false;       // may be absent: the file shows it switched off with '#'
    bool several = false;        // one line per entry
    bool own_text = false;       // holds texts of the player: never in the log
    bool old = false;            // only read, from files of older versions; kept where it is, never added
    bool replaced = false;       // `old`, and a file put in order drops a line with the value the program wrote
    bool short_comment = false;  // values and example stand at the heading, not at every key
    bool remake_only = false;    // means nothing in Classic; the table finds that out for the comfort settings
    std::string_view section{};  // section and heading: from setting_places.hpp
    std::string_view heading{};
};

struct Section {
    std::string_view name;
    std::string_view about;
};

// The sections in the order of the file, and every key in the order of the file.
[[nodiscard]] std::span<const Section> sections() noexcept;
[[nodiscard]] const std::vector<Key>& table();

// One line of an existing file and what it is.
struct Line {
    std::string text{};          // without the line end
    const Key* key = nullptr;    // a line `known key = value`
    const Key* shown = nullptr;  // `#key = value`: an optional key switched off
    std::string_view section{};  // of a line `[name]`, if it is one of ours
};

struct TextLines {
    std::vector<Line> lines;
    std::string end = "\n";  // the line end of the file
    bool byte_order_mark = false;
    bool last_ended = true;  // the last line had a line end
};
[[nodiscard]] TextLines split_lines(std::string_view text);
[[nodiscard]] std::string join_lines(const TextLines& file);

[[nodiscard]] std::string_view trim(std::string_view s);
[[nodiscard]] std::string lower(std::string_view s);

// `text` as comment lines of at most 110 characters.
void add_comment(Lines& out, std::string_view text);
// "name = value".
[[nodiscard]] std::string assignment(const Key& key, std::string_view value);
// The comment of a key, as one list of lines per sentence group: its meaning, then values, default and example.
[[nodiscard]] std::vector<Lines> key_comment(const Key& key);
// The lines of a key without its comment; `#key = example` when there is no value.
[[nodiscard]] Lines key_lines(const Key& key, const Lines& values);

// The parts that belong to no key, each as one or more groups of comment lines.
[[nodiscard]] std::vector<Lines> file_head();
[[nodiscard]] std::string heading_line(std::string_view heading);
[[nodiscard]] std::vector<Lines> heading_notes(std::string_view heading, RuleNames rules);

// Comments that older versions wrote and this one does not, as they stood in the file (config_old_texts.cpp).
[[nodiscard]] std::span<const std::string_view> old_comments() noexcept;

}  // namespace openmoo2::config_detail
