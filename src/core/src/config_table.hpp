// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Inside of the configuration file, shared by config_file.cpp (the table of keys, reading), config_lines.cpp (which
// line is whose) and config_write.cpp (the text): one key, one line, and the building blocks of the text.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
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
    // Filled in by table(), unless a key says it itself.
    std::string standard{};                      // the default as the file shows it
    Lines fresh{};                               // what `write` gives for it
    std::function<void(PlayerConfig&)> reset{};  // back to it
    bool optional = false;                       // the default is "nothing chosen": `write` gives no line for it
    bool several = false;                        // one line per entry
    bool own_text = false;                       // holds texts of the player: never in the log
    bool old = false;            // only read, from files of older versions; one with its default goes, none is added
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
    const Key* shown = nullptr;  // `#key = value` with a value the key may have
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

// What `value` means for a key; nullopt when it may not have it.
[[nodiscard]] std::optional<Lines> value_of(const Key& key, std::string_view value);
// Name and value of `name = value`, a '#' before it left out; the name in lower case.
[[nodiscard]] std::optional<std::pair<std::string, std::string_view>> parts_of(std::string_view line);
[[nodiscard]] bool is_comment(std::string_view text) noexcept;  // begins with # or ;

// The explanations of the program begin with this mark (#1060), so they are never taken for a setting that is switched
// off or for words of the player. Versions before had a single '#'.
inline constexpr std::string_view kMark = "## ";
inline constexpr std::string_view kOlderMark = "# ";

// `text` as comment lines of at most 108 characters behind the mark.
void add_comment(Lines& out, std::string_view text, std::string_view mark = kMark);
// "name = value".
[[nodiscard]] std::string assignment(const Key& key, std::string_view value);
// `#key = default`: the line of a setting nobody has changed.
[[nodiscard]] std::string untouched_line(const Key& key);
// The comment of a key, as one list of lines per sentence group: its meaning, then values, default and example.
[[nodiscard]] std::vector<Lines> key_comment(const Key& key);
// The same as versions before #1060 wrote it: with one '#', and without the default of an optional key.
[[nodiscard]] std::vector<Lines> older_key_comment(const Key& key);

// The parts that belong to no key, each as one or more groups of comment lines.
[[nodiscard]] std::vector<Lines> file_head();
[[nodiscard]] std::string heading_line(std::string_view heading, std::string_view mark = kMark);
[[nodiscard]] std::vector<Lines> heading_notes(std::string_view heading, std::string_view mark = kMark);
[[nodiscard]] std::vector<Lines> rule_list(RuleNames rules);  // below the heading "Rules"
[[nodiscard]] std::vector<Lines> older_rule_list_head();

// Comments that older versions wrote and this one does not, as they stood in the file (config_old_texts.cpp).
[[nodiscard]] std::span<const std::string_view> old_comments() noexcept;

// --- which line is whose (config_lines.cpp) -------------------------------------------------------------------------

// A default that was changed for new players only (S122): who has a file of before keeps the old one.
struct OldDefault {
    std::string_view key;
    std::string_view value;
};
[[nodiscard]] std::span<const OldDefault> for_new_players_only() noexcept;

// How a file was written: with the marks of today, or by a version that wrote every setting without '#'.
enum class FileForm : std::uint8_t { today, older, settings_ini };

enum class Whose : std::uint8_t {
    other,         // no line of a setting
    player,        // `key = value`, chosen by the player
    wrong,         // `key = value` with a value the setting cannot have
    untouched,     // `key = value` that only repeats the default of the version that wrote it
    standard,      // `#key = default`, written by the program
    switched_off,  // `#key = value` with a value of the player's
};

// A file, line by line, and what it says.
struct Reading {
    TextLines file{};
    FileForm form = FileForm::older;
    std::vector<Whose> whose{};  // one for each line
    // In a file of this form: a line and its explanation that a program of before has put in.
    std::vector<bool> added{};
    std::vector<bool> forgotten{};         // a switched-off line that differs from the default named above it
    PlayerConfig config{};                 // without what one setting sets for another (apply_colour_sight)
    std::vector<const Key*> by_windows{};  // got another value from a window switched off in a program of before
    // Lines a program of before has added with a value that does not count and is not today's default (for the log).
    std::vector<std::size_t> passed_over{};
};
[[nodiscard]] Reading read_lines(std::string_view text);
// The windows of a battle's panel before its tiles (#1015), as tiles: those that are off in `windows` are hidden.
void take_over_windows(PlayerConfig& config, const OldBattleWindows& windows);
// A size of the pointer from before #2981, when 100 percent was two thirds of today's. What was up to 100 keeps its
// number and grows; a larger one keeps its look as far as the list of the settings has it.
[[nodiscard]] int pointer_size_today(int before) noexcept;

// The default that the program's comment above line `at` names for the setting `name`.
struct NamedDefault {
    std::optional<std::string> value{};
    bool today = false;  // the comment has the mark of today
    bool older = false;  // it has one '#'
};
[[nodiscard]] NamedDefault named_default(const std::vector<Line>& lines, std::size_t at, std::string_view name);

}  // namespace openmoo2::config_detail
